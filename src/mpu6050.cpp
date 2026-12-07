#include "mpu6050.h"
#include <Wire.h>

namespace {
constexpr uint8_t REG_SMPLRT_DIV   = 0x19;
constexpr uint8_t REG_CONFIG       = 0x1A;
constexpr uint8_t REG_ACCEL_CONFIG = 0x1C;
constexpr uint8_t REG_INT_PIN_CFG  = 0x37;
constexpr uint8_t REG_INT_ENABLE   = 0x38;
constexpr uint8_t REG_ACCEL_XOUT_H = 0x3B;
constexpr uint8_t REG_PWR_MGMT_1   = 0x6B;
constexpr uint8_t REG_WHO_AM_I     = 0x75;

constexpr float ACCEL_LSB_PER_G    = 16384.0f;  // Dai do +/-2g
}  // namespace

bool MPU6050Driver::begin(int sdaPin, int sclPin, uint32_t clockHz, uint8_t addr) {
    _addr = addr;
    Wire.begin(sdaPin, sclPin, clockHz);
    delay(50);

    // Kiem tra WHO_AM_I (MPU6050 = 0x68 hoac 0x72 tren mot so clone)
    uint8_t whoAmI = 0;
    if (!readRegisters(REG_WHO_AM_I, &whoAmI, 1)) {
        Serial.println("[MPU6050] Khong tim thay cam bien tren bus I2C!");
        return false;
    }
    Serial.printf("[MPU6050] WHO_AM_I = 0x%02X\n", whoAmI);

    // Danh thuc cam bien, dung PLL voi X-gyro lam xung clock on dinh
    if (!writeRegister(REG_PWR_MGMT_1, 0x01)) return false;
    delay(20);

    // Cau hinh DLPF = 21 Hz (DLPF_CFG = 4) -> tan so noi bo 1 kHz, chong aliasing cho fs = 100 Hz
    if (!writeRegister(REG_CONFIG, 0x04)) return false;

    // SMPLRT_DIV = 9 -> 1000 Hz / (1 + 9) = 100 Hz chinh xac
    if (!writeRegister(REG_SMPLRT_DIV, 0x09)) return false;

    // Dai do gia toc +/-2g (do nhay cao nhat: 16384 LSB/g)
    if (!writeRegister(REG_ACCEL_CONFIG, 0x00)) return false;

    // Cau hinh chan ngat DATA_RDY: tu dong xoa co ngat khi doc du lieu
    if (!writeRegister(REG_INT_PIN_CFG, 0x10)) return false;
    if (!writeRegister(REG_INT_ENABLE, 0x01)) return false;

    return true;
}

bool MPU6050Driver::calibrateStaticOffset(uint16_t numSamples) {
    double sumX = 0.0, sumY = 0.0, sumZ = 0.0;
    uint16_t valid = 0;

    _offsetX = 0.0f;
    _offsetY = 0.0f;
    _offsetZ = 0.0f;

    AccelSample s{};
    for (uint16_t i = 0; i < numSamples; ++i) {
        if (readAccel(s)) {
            sumX += s.ax;
            sumY += s.ay;
            sumZ += s.az;
            valid++;
        }
        delay(10);  // 100 Hz
    }

    if (valid == 0) return false;

    _offsetX = static_cast<float>(sumX / valid);
    _offsetY = static_cast<float>(sumY / valid);
    // Giu lai thanh phan trong luc 1g tren truc Z (khong triet tieu 1g o buoc nay, DC removal trong DSP se xu ly)
    _offsetZ = static_cast<float>(sumZ / valid) - 1.0f;

    Serial.printf("[MPU6050] Hieu chuan xong (%u mau): offX=%.4fg, offY=%.4fg, offZ=%.4fg\n",
                  valid, _offsetX, _offsetY, _offsetZ);
    return true;
}

bool MPU6050Driver::readAccel(AccelSample& outSample) {
    uint8_t raw[6] = {0};
    if (!readRegisters(REG_ACCEL_XOUT_H, raw, sizeof(raw))) {
        return false;
    }

    int16_t rx = static_cast<int16_t>((raw[0] << 8) | raw[1]);
    int16_t ry = static_cast<int16_t>((raw[2] << 8) | raw[3]);
    int16_t rz = static_cast<int16_t>((raw[4] << 8) | raw[5]);

    outSample.timestamp_ms = millis();
    outSample.ax = (static_cast<float>(rx) / ACCEL_LSB_PER_G) - _offsetX;
    outSample.ay = (static_cast<float>(ry) / ACCEL_LSB_PER_G) - _offsetY;
    outSample.az = (static_cast<float>(rz) / ACCEL_LSB_PER_G) - _offsetZ;
    return true;
}

bool MPU6050Driver::writeRegister(uint8_t reg, uint8_t value) {
    Wire.beginTransmission(_addr);
    Wire.write(reg);
    Wire.write(value);
    return (Wire.endTransmission(true) == 0);
}

bool MPU6050Driver::readRegisters(uint8_t startReg, uint8_t* buffer, size_t len) {
    Wire.beginTransmission(_addr);
    Wire.write(startReg);
    if (Wire.endTransmission(false) != 0) {
        return false;
    }
    size_t readCount = Wire.requestFrom(_addr, len, true);
    if (readCount != len) {
        return false;
    }
    for (size_t i = 0; i < len; ++i) {
        buffer[i] = Wire.read();
    }
    return true;
}
