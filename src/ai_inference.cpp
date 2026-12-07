#include "ai_inference.h"
#include "ai_model_data.h"
#include "config.h"

#include <math.h>
#include <string.h>
#include <esp_timer.h>

#if !DATA_LOGGER_MODE && AI_MODEL_TRAINED
#include <Chirale_TensorFlowLite.h>
#include "tensorflow/lite/micro/micro_interpreter.h"
#include "tensorflow/lite/micro/micro_mutable_op_resolver.h"
#include "tensorflow/lite/schema/schema_generated.h"

namespace {
constexpr size_t kTensorArenaSize = 24 * 1024;
alignas(16) uint8_t g_tensorArena[kTensorArenaSize];

const tflite::Model* g_model = nullptr;
tflite::MicroInterpreter* g_interpreter = nullptr;
TfLiteTensor* g_inputTensor = nullptr;
TfLiteTensor* g_outputTensor = nullptr;
}  // namespace
#endif

bool AIInferenceEngine::begin() {
    _modelReady = false;
    _emaInitialized = false;
    _emaScore = 0.0f;

#if !DATA_LOGGER_MODE && AI_MODEL_TRAINED
    g_model = tflite::GetModel(g_ai_model_data);
    if (g_model == nullptr || g_model->version() != TFLITE_SCHEMA_VERSION) {
        Serial.println("[AI] Loi: Phien ban schema TFLite khong tuong thich!");
        return false;
    }

    // Chi dang ky cac phep toan can thiet cho Dense Autoencoder INT8 de tiet kiem Flash/RAM
    static tflite::MicroMutableOpResolver<4> resolver;
    resolver.AddFullyConnected();
    resolver.AddRelu();
    resolver.AddQuantize();
    resolver.AddDequantize();

    static tflite::MicroInterpreter staticInterpreter(
        g_model, resolver, g_tensorArena, kTensorArenaSize);
    g_interpreter = &staticInterpreter;

    if (g_interpreter->AllocateTensors() != kTfLiteOk) {
        Serial.println("[AI] Loi: AllocateTensors() that bai! Hay tang kTensorArenaSize.");
        return false;
    }

    g_inputTensor = g_interpreter->input(0);
    g_outputTensor = g_interpreter->output(0);

    Serial.printf("[AI] Nap mo hinh INT8 thanh cong! Arena da dung: %u / %u bytes\n",
                  static_cast<unsigned>(g_interpreter->arena_used_bytes()),
                  static_cast<unsigned>(kTensorArenaSize));
    Serial.printf("[AI] Input type=%d, scale=%.6f, zp=%d | Output type=%d, scale=%.6f, zp=%d\n",
                  g_inputTensor->type, g_inputTensor->params.scale, g_inputTensor->params.zero_point,
                  g_outputTensor->type, g_outputTensor->params.scale, g_outputTensor->params.zero_point);
    _modelReady = true;
    return true;
#else
    Serial.println("[AI] CANH BAO: Chua co mo hinh da huan luyen (AI_MODEL_TRAINED=0).");
    Serial.println("[AI] Dang chay che do Demo/Fallback. Hay chay ai_training/train_autoencoder.py de tao ai_model_data.h!");
    return true;
#endif
}

void AIInferenceEngine::evaluate(const FeaturePacket& packet, HealthReport& outReport) {
    outReport.timestamp_ms = packet.timestamp_ms;
    outReport.rms_g = packet.rms_g;
    outReport.peak_freq_hz = packet.peak_freq_hz;
    memcpy(outReport.spectrum_raw, packet.spectrum_raw, sizeof(outReport.spectrum_raw));

    // 1. Kiem tra RMS Gate: Neu cau dung yen (chi co nhieu nen), khong cap nhat hu hong
    if (!packet.is_excited) {
        outReport.state = STATE_IDLE;
        outReport.anomaly_score_raw = 0.0f;
        outReport.anomaly_score_ema = _emaInitialized ? _emaScore : 0.0f;
        outReport.health_index = _emaInitialized ? computeHealthIndex(_emaScore) : 100.0f;
        outReport.inference_us = 0;
        return;
    }

    // 2. Chay suy luan Autoencoder INT8 (hoac fallback neu chua train)
    uint32_t latencyUs = 0;
    float mse = _modelReady
        ? runTFLiteInference(packet.spectrum_norm, latencyUs)
        : computeFallbackScore(packet);

    // 3. Lam muot theo thoi gian bang Exponential Moving Average (EMA)
    if (!_emaInitialized) {
        _emaScore = mse;
        _emaInitialized = true;
    } else {
        _emaScore = ANOMALY_EMA_ALPHA * mse + (1.0f - ANOMALY_EMA_ALPHA) * _emaScore;
    }

    outReport.anomaly_score_raw = mse;
    outReport.anomaly_score_ema = _emaScore;
    outReport.health_index = computeHealthIndex(_emaScore);
    outReport.state = classifyState(_emaScore);
    outReport.inference_us = latencyUs;
}

float AIInferenceEngine::runTFLiteInference(const float* features, uint32_t& outLatencyUs) {
#if !DATA_LOGGER_MODE && AI_MODEL_TRAINED
    int64_t tStart = esp_timer_get_time();

    // Luong tu hoa dau vao (float32 -> int8) theo scale & zero_point
    if (g_inputTensor->type == kTfLiteInt8) {
        const float invScale = 1.0f / g_inputTensor->params.scale;
        const int32_t zp = g_inputTensor->params.zero_point;
        for (int i = 0; i < AI_FEATURE_DIM; ++i) {
            int32_t q = static_cast<int32_t>(lroundf(features[i] * invScale)) + zp;
            if (q < -128) q = -128;
            if (q > 127) q = 127;
            g_inputTensor->data.int8[i] = static_cast<int8_t>(q);
        }
    } else {
        memcpy(g_inputTensor->data.f, features, AI_FEATURE_DIM * sizeof(float));
    }

    if (g_interpreter->Invoke() != kTfLiteOk) {
        Serial.println("[AI] Loi Invoke()!");
        outLatencyUs = static_cast<uint32_t>(esp_timer_get_time() - tStart);
        return ANOMALY_THRESHOLD_DANGER;
    }

    // Giai luong tu hoa dau ra (int8 -> float32) va tinh MSE (Reconstruction Error)
    float mse = 0.0f;
    if (g_outputTensor->type == kTfLiteInt8) {
        const float outScale = g_outputTensor->params.scale;
        const int32_t outZp = g_outputTensor->params.zero_point;
        for (int i = 0; i < AI_FEATURE_DIM; ++i) {
            float recon = (static_cast<int32_t>(g_outputTensor->data.int8[i]) - outZp) * outScale;
            float diff = features[i] - recon;
            mse += diff * diff;
        }
    } else {
        for (int i = 0; i < AI_FEATURE_DIM; ++i) {
            float diff = features[i] - g_outputTensor->data.f[i];
            mse += diff * diff;
        }
    }
    mse /= static_cast<float>(AI_FEATURE_DIM);

    outLatencyUs = static_cast<uint32_t>(esp_timer_get_time() - tStart);
    return mse;
#else
    (void)features;
    outLatencyUs = 0;
    return 0.0f;
#endif
}

float AIInferenceEngine::computeFallbackScore(const FeaturePacket& packet) {
    // Chi dung de demo khi chua co model that
    return fminf(ANOMALY_THRESHOLD_WARNING * 0.5f, packet.rms_g * 0.1f);
}

BridgeHealthState AIInferenceEngine::classifyState(float scoreEma) const {
    if (scoreEma >= ANOMALY_THRESHOLD_DANGER) {
        return STATE_DANGER;
    }
    if (scoreEma >= ANOMALY_THRESHOLD_WARNING) {
        return STATE_WARNING;
    }
    return STATE_NORMAL;
}

float AIInferenceEngine::computeHealthIndex(float scoreEma) const {
    float excess = fmaxf(0.0f, scoreEma - ANOMALY_THRESHOLD_WARNING);
    float hi = 100.0f * expf(-HEALTH_DECAY_K * excess);
    if (hi < 0.0f) hi = 0.0f;
    if (hi > 100.0f) hi = 100.0f;
    return hi;
}
