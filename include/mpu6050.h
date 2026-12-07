#pragma once

#include <Arduino.h>
#include "data_types.h"

class MPU6050Driver {
public:
    bool begin(int sdaPin, int sclPin, uint32_t clockHz = 400000UL, uint8_t addr = 0x68);
    bool calibrateStaticOffset(uint16_t numSamples = 200);
    bool readAccel(AccelSample& outSample);

private:
    uint8_t _addr = 0x68;
    float _offsetX = 0.0f;
    float _offsetY = 0.0f;
    float _offsetZ = 0.0f;

    bool writeRegister(uint8_t reg, uint8_t value);
    bool readRegisters(uint8_t startReg, uint8_t* buffer, size_t len);
};
