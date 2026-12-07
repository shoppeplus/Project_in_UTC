#include "dsp_pipeline.h"
#include <math.h>
#include <string.h>

#if defined(__has_include)
#if __has_include("esp_dsp.h")
#include "esp_dsp.h"
#define HAS_ESP_DSP 1
#else
#define HAS_ESP_DSP 0
#endif
#else
#define HAS_ESP_DSP 0
#endif

namespace {
constexpr float kTwoPi = 6.28318530717958647692f;
constexpr float kEps   = 1e-6f;
}  // namespace

bool DSPPipeline::begin(float rmsThreshold) {
    _rmsThreshold = rmsThreshold;
    _writeIdx = 0;
    _totalSamples = 0;
    _samplesSinceHop = 0;
    memset(_ringBuffer, 0, sizeof(_ringBuffer));

    // Cua so Hanning doi xung khop 100% voi numpy.hanning(FFT_SIZE)
    for (int i = 0; i < FFT_SIZE; ++i) {
        _hannWindow[i] = 0.5f * (1.0f - cosf(kTwoPi * static_cast<float>(i) / static_cast<float>(FFT_SIZE - 1)));
    }

#if HAS_ESP_DSP
    esp_err_t ret = dsps_fft2r_init_fc32(nullptr, FFT_SIZE);
    _espDspReady = (ret == ESP_OK);
    if (_espDspReady) {
        Serial.println("[DSP] Su dung ESP-DSP hardware-accelerated FFT.");
    } else {
        Serial.println("[DSP] ESP-DSP init that bai, chuyen sang Radix-2 FFT noi bo.");
    }
#else
    _espDspReady = false;
    Serial.println("[DSP] Su dung Radix-2 FFT noi bo (khop 100% voi numpy.fft.rfft).");
#endif
    return true;
}

void DSPPipeline::setRmsThreshold(float rmsThreshold) {
    _rmsThreshold = rmsThreshold;
}

bool DSPPipeline::pushSample(float az_g, uint32_t timestamp_ms, FeaturePacket& outPacket) {
    _ringBuffer[_writeIdx] = az_g;
    _writeIdx = (_writeIdx + 1) % FFT_SIZE;
    _totalSamples++;
    _samplesSinceHop++;

    // Cho du 256 mau dau tien, sau do xu ly moi 128 mau (chong lap 50%)
    if (_totalSamples < FFT_SIZE || _samplesSinceHop < FFT_HOP_SIZE) {
        return false;
    }
    _samplesSinceHop = 0;

    // Sap xep lai ring buffer theo dung thu tu thoi gian [cu nhat -> moi nhat]
    for (int i = 0; i < FFT_SIZE; ++i) {
        size_t idx = (_writeIdx + i) % FFT_SIZE;
        _orderedWindow[i] = _ringBuffer[idx];
    }

    processWindow(_orderedWindow, timestamp_ms, outPacket);
    return true;
}

void DSPPipeline::processWindow(const float* windowSamples, uint32_t timestamp_ms, FeaturePacket& outPacket) {
    outPacket.timestamp_ms = timestamp_ms;

    // 1. Khu DC (loai bo trong luc ~1g bang cach tru trung binh cua so)
    float mean = 0.0f;
    for (int i = 0; i < FFT_SIZE; ++i) {
        mean += windowSamples[i];
    }
    mean /= static_cast<float>(FFT_SIZE);

    // 2. Tinh RMS nang luong rung & ap dung cua so Hanning
    float sumSq = 0.0f;
    for (int i = 0; i < FFT_SIZE; ++i) {
        float centered = windowSamples[i] - mean;
        sumSq += centered * centered;
        _fftComplex[2 * i]     = centered * _hannWindow[i];  // Phan thuc
        _fftComplex[2 * i + 1] = 0.0f;                       // Phan ao
    }
    outPacket.rms_g = sqrtf(sumSq / static_cast<float>(FFT_SIZE));
    outPacket.is_excited = (outPacket.rms_g >= _rmsThreshold);

    // 3. Bien doi FFT 256 diem
#if HAS_ESP_DSP
    if (_espDspReady) {
        dsps_fft2r_fc32(_fftComplex, FFT_SIZE);
        dsps_bit_rev_fc32(_fftComplex, FFT_SIZE);
    } else {
        computeRadix2FFT(_fftComplex, FFT_SIZE);
    }
#else
    computeRadix2FFT(_fftComplex, FFT_SIZE);
#endif

    // 4. Trich xuat bien do pho dai 1..25 Hz (bin 1..64, bo bin 0 = DC)
    float l2Sum = 0.0f;
    float maxMag = -1.0f;
    int maxBin = FFT_BIN_START;

    for (int k = FFT_BIN_START; k <= FFT_BIN_END; ++k) {
        float re = _fftComplex[2 * k];
        float im = _fftComplex[2 * k + 1];
        float mag = sqrtf(re * re + im * im);

        int idx = k - FFT_BIN_START;
        outPacket.spectrum_raw[idx] = mag;
        l2Sum += mag * mag;

        if (mag > maxMag) {
            maxMag = mag;
            maxBin = k;
        }
    }

    // Tan so dinh (do phan giai df = 100 / 256 = 0.390625 Hz)
    outPacket.peak_freq_hz = static_cast<float>(maxBin) * (static_cast<float>(SAMPLE_RATE_HZ) / static_cast<float>(FFT_SIZE));

    // 5. Chuan hoa L2 theo tung cua so -> tap trung vao hinh dang pho thay vi do lon luc tac dong
    float l2Norm = sqrtf(l2Sum) + kEps;
    for (int i = 0; i < AI_FEATURE_DIM; ++i) {
        outPacket.spectrum_norm[i] = outPacket.spectrum_raw[i] / l2Norm;
    }
}

void DSPPipeline::computeRadix2FFT(float* complexBuf, int n) {
    // Hoan vi dao bit (Bit-reversal permutation)
    int j = 0;
    for (int i = 0; i < n; ++i) {
        if (i < j) {
            float tr = complexBuf[2 * i];
            float ti = complexBuf[2 * i + 1];
            complexBuf[2 * i]     = complexBuf[2 * j];
            complexBuf[2 * i + 1] = complexBuf[2 * j + 1];
            complexBuf[2 * j]     = tr;
            complexBuf[2 * j + 1] = ti;
        }
        int m = n >> 1;
        while (m >= 1 && j >= m) {
            j -= m;
            m >>= 1;
        }
        j += m;
    }

    // Cooley-Tukey Radix-2 DIT FFT
    for (int len = 2; len <= n; len <<= 1) {
        float angle = -kTwoPi / static_cast<float>(len);
        float wlenRe = cosf(angle);
        float wlenIm = sinf(angle);
        int halfLen = len >> 1;

        for (int i = 0; i < n; i += len) {
            float wRe = 1.0f;
            float wIm = 0.0f;
            for (int k = 0; k < halfLen; ++k) {
                int idxU = 2 * (i + k);
                int idxV = 2 * (i + k + halfLen);

                float uRe = complexBuf[idxU];
                float uIm = complexBuf[idxU + 1];
                float vRe = complexBuf[idxV] * wRe - complexBuf[idxV + 1] * wIm;
                float vIm = complexBuf[idxV] * wIm + complexBuf[idxV + 1] * wRe;

                complexBuf[idxU]     = uRe + vRe;
                complexBuf[idxU + 1] = uIm + vIm;
                complexBuf[idxV]     = uRe - vRe;
                complexBuf[idxV + 1] = uIm - vIm;

                float nextWRe = wRe * wlenRe - wIm * wlenIm;
                float nextWIm = wRe * wlenIm + wIm * wlenRe;
                wRe = nextWRe;
                wIm = nextWIm;
            }
        }
    }
}
