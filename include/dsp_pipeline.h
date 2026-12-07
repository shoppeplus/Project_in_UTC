#pragma once

#include <Arduino.h>
#include "config.h"
#include "data_types.h"

class DSPPipeline {
public:
    bool begin(float rmsThreshold);
    void setRmsThreshold(float rmsThreshold);

    // Nap 1 mau truc Z; tra ve true khi du cua so 256 mau (moi 128 mau / 1.28s)
    bool pushSample(float az_g, uint32_t timestamp_ms, FeaturePacket& outPacket);

    // Ham xu ly truc tiep 1 cua so 256 mau (dung cho ca runtime va kiem chuan golden vectors)
    void processWindow(const float* windowSamples, uint32_t timestamp_ms, FeaturePacket& outPacket);

private:
    float _ringBuffer[FFT_SIZE] = {0};
    float _orderedWindow[FFT_SIZE] = {0};
    float _hannWindow[FFT_SIZE] = {0};
    float _fftComplex[FFT_SIZE * 2] = {0};  // [re0, im0, re1, im1, ...]

    size_t _writeIdx = 0;
    size_t _totalSamples = 0;
    size_t _samplesSinceHop = 0;
    float _rmsThreshold = 0.005f;
    bool _espDspReady = false;

    void computeRadix2FFT(float* complexBuf, int n);
};
