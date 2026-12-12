#pragma once

#include <Arduino.h>

// =====================================================================
// Che do hoat dong (duoc set tu platformio.ini)
// 1 = Data Logger (Giai doan 1), 0 = Edge AI + Web Dashboard (Giai doan 3-4)
// =====================================================================
#ifndef DATA_LOGGER_MODE
#define DATA_LOGGER_MODE 0
#endif

// =====================================================================
// Cau hinh phan cung ESP32-S3 <-> MPU6050 (Bus I2C0 - Wire)
// =====================================================================
#define I2C_SDA_PIN 8
#define I2C_SCL_PIN 9
#define I2C_CLOCK_HZ 400000UL
#define MPU6050_ADDR 0x68

// =====================================================================
// Cau hinh man hinh OLED 0.96" SSD1306 (Bus I2C1 rieng - Wire1)
// Tach rieng bus I2C de khong anh huong lay mau MPU6050 100 Hz tren Core 1
// =====================================================================
#define OLED_ENABLED 1
#define OLED_I2C_SDA_PIN 10
#define OLED_I2C_SCL_PIN 11
#define OLED_I2C_CLOCK_HZ 400000UL
#define OLED_I2C_ADDR 0x3C
#define OLED_SCREEN_WIDTH 128
#define OLED_SCREEN_HEIGHT 64

// Dat = 1 neu noi chan INT cua MPU6050 vao GPIO ben duoi (khuyen dung).
// Dat = 0 de dung Hardware Timer 100Hz cua ESP32-S3 lam fallback.
#define USE_MPU_INT_PIN 0
#define MPU6050_INT_PIN 4

// =====================================================================
// Cau hinh lay mau & DSP (phai khop 100% voi Python)
// =====================================================================
#define SAMPLE_RATE_HZ 100
#define SAMPLE_PERIOD_US (1000000UL / SAMPLE_RATE_HZ) // 10000 us = 10 ms
#define FFT_SIZE 256                                  // 2.56 giay / cua so
#define FFT_HOP_SIZE 128 // Chong lap 50% (1.28 giay)

// Dai tan so giu lai: bin 1..64 tuong ung 0.39 Hz .. 25.0 Hz (bo bin 0 = DC)
#define FFT_BIN_START 1
#define FFT_BIN_END 64
#define AI_FEATURE_DIM (FFT_BIN_END - FFT_BIN_START + 1) // 64 features

// Bo loc lam muot EMA cho Anomaly Score (chong nhap nhay canh bao)
#define ANOMALY_EMA_ALPHA 0.30f

// =====================================================================
// Cau hinh FreeRTOS Tasks (Core 1: Real-time DSP, Core 0: Wi-Fi & AI)
// =====================================================================
#define DSP_TASK_CORE 1
#define DSP_TASK_PRIORITY 5
#define DSP_TASK_STACK 8192

#define AI_WEB_TASK_CORE 0
#define AI_WEB_TASK_PRIORITY 2
#define AI_WEB_TASK_STACK 16384

#define FEATURE_QUEUE_LEN 4

// =====================================================================
// Cau hinh Wi-Fi & Web Server (AP fallback de hoat dong khong can Internet)
// =====================================================================
#define WIFI_STA_SSID "T4" // Dien SSID neu muon ket noi router
#define WIFI_STA_PASSWORD "12341234"
#define WIFI_STA_TIMEOUT_MS 8000

#define WIFI_AP_SSID "BridgeSHM-AI"
#define WIFI_AP_PASSWORD "12345678"
#define HTTP_SERVER_PORT 80
#define WS_SERVER_PORT 81
