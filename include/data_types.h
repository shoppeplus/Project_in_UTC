#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "config.h"

// Mau gia toc tho (don vi: g)
struct AccelSample {
    uint32_t timestamp_ms;
    float ax;
    float ay;
    float az;
};

// Goi du lieu dac trung gui tu Core 1 (DSP) -> Core 0 (AI & Web)
struct FeaturePacket {
    uint32_t timestamp_ms;
    float rms_g;                          // Nang luong rung (g) sau khi khu DC
    float peak_freq_hz;                   // Tan so co bien do cuc dai trong 1..25 Hz
    bool is_excited;                      // true neu vuot nguong RMS Gate
    float spectrum_norm[AI_FEATURE_DIM];  // Pho FFT 1..25 Hz da chuan hoa L2 (dau vao AI)
    float spectrum_raw[AI_FEATURE_DIM];   // Pho FFT chua chuan hoa (de hien thi tren Dashboard)
};

enum BridgeHealthState : uint8_t {
    STATE_IDLE = 0,     // Cho kich thich (Xam)
    STATE_NORMAL = 1,   // Binh thuong (Xanh)
    STATE_WARNING = 2,  // Canh bao som (Vang)
    STATE_DANGER = 3    // Nguy hiem / Hu hong ket cau (Do)
};

// Ket qua suy luan Edge AI day len Web Dashboard
struct HealthReport {
    uint32_t timestamp_ms;
    BridgeHealthState state;
    float health_index;      // 0.0 - 100.0 %
    float anomaly_score_raw; // MSE tho cua cua so hien tai
    float anomaly_score_ema; // MSE da lam muot theo thoi gian (EMA)
    float rms_g;
    float peak_freq_hz;
    uint32_t inference_us;   // Thoi gian suy luan AI (microseconds)
    float spectrum_raw[AI_FEATURE_DIM];
};
