#pragma once

#include <Arduino.h>
#include "data_types.h"

class AIInferenceEngine {
public:
    bool begin();
    void evaluate(const FeaturePacket& packet, HealthReport& outReport);
    bool isModelLoaded() const { return _modelReady; }

private:
    bool _modelReady = false;
    bool _emaInitialized = false;
    float _emaScore = 0.0f;

    float computeFallbackScore(const FeaturePacket& packet);
    float runTFLiteInference(const float* features, uint32_t& outLatencyUs);
    BridgeHealthState classifyState(float scoreEma) const;
    float computeHealthIndex(float scoreEma) const;
};
