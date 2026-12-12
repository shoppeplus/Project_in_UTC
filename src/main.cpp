#include <Arduino.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>
#include "soc/rtc_cntl_reg.h"
#include "soc/soc.h"

#include "ai_inference.h"
#include "ai_model_data.h"
#include "config.h"
#include "data_types.h"
#include "dsp_pipeline.h"
#include "mpu6050.h"
#include "oled_display.h"
#include "web_server.h"
#include "wifi_manager.h"

namespace {
MPU6050Driver g_mpu;
DSPPipeline g_dsp;
AIInferenceEngine g_ai;
WifiManager g_wifi;
BridgeWebServer g_webServer;
OledDisplay g_oled;

TaskHandle_t g_dspTaskHandle = nullptr;
QueueHandle_t g_featureQueue = nullptr;
esp_timer_handle_t g_sampleTimer = nullptr;

#if USE_MPU_INT_PIN
void IRAM_ATTR onMpuDataReadyISR() {
    BaseType_t xHigherPriorityTaskWoken = pdFALSE;
    if (g_dspTaskHandle != nullptr) {
        vTaskNotifyGiveFromISR(g_dspTaskHandle, &xHigherPriorityTaskWoken);
        portYIELD_FROM_ISR(xHigherPriorityTaskWoken);
    }
}
#else
// Dung esp_timer (tuong thich ca Arduino-ESP32 v2.x va v3.x) de kich hoat dung chu ky 100 Hz
void onSampleTimerCallback(void* arg) {
    (void)arg;
    if (g_dspTaskHandle != nullptr) {
        xTaskNotifyGive(g_dspTaskHandle);
    }
}
#endif

// =====================================================================
// CORE 1: Real-time DSP & MPU6050 Sampling Task (uu tien cao, tach biet Wi-Fi)
// =====================================================================
void dspTask(void* pvParameters) {
    (void)pvParameters;
    AccelSample sample{};
    FeaturePacket packet{};

#if DATA_LOGGER_MODE
    Serial.println("timestamp_ms,accX,accY,accZ");
#endif

    for (;;) {
        // Cho tin hieu tu ngat DATA_RDY hoac esp_timer 100 Hz (khong goi I2C trong ISR)
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);

        if (!g_mpu.readAccel(sample)) {
            continue;
        }

#if DATA_LOGGER_MODE
        // Giai doan 1: Xuat CSV 100 Hz qua Serial
        Serial.printf("%lu,%.5f,%.5f,%.5f\n",
                      static_cast<unsigned long>(sample.timestamp_ms),
                      sample.ax, sample.ay, sample.az);
#else
        // Giai doan 3 & 4: Xu ly cua so truot 256 mau (50% overlap -> moi 1.28s)
        if (g_dsp.pushSample(sample.az, sample.timestamp_ms, packet)) {
            if (g_featureQueue != nullptr) {
                if (xQueueSend(g_featureQueue, &packet, 0) != pdPASS) {
                    // Neu hang doi day, ghi de goi moi nhat de khong bi tre thoi gian thuc
                    FeaturePacket dropped{};
                    xQueueReceive(g_featureQueue, &dropped, 0);
                    xQueueSend(g_featureQueue, &packet, 0);
                }
            }
        }
#endif
    }
}

#if !DATA_LOGGER_MODE
// =====================================================================
// CORE 0: Wi-Fi, WebSocket Server & Edge AI Inference Task
// =====================================================================
void aiWebTask(void* pvParameters) {
    (void)pvParameters;

    g_wifi.begin();
    g_webServer.begin();
    g_ai.begin();

    String readyIp = String(g_wifi.isAPMode() ? "AP:" : "IP:") + g_wifi.getIPAddress();
    g_oled.showBootStatus("System Ready!", readyIp.c_str());

    FeaturePacket packet{};
    HealthReport report{};

    for (;;) {
        g_webServer.loop();

        if (xQueueReceive(g_featureQueue, &packet, pdMS_TO_TICKS(10)) == pdPASS) {
            g_ai.evaluate(packet, report);
            g_webServer.broadcastReport(report);
            g_oled.updateReport(report, g_wifi.getIPAddress(), g_wifi.isAPMode());

            Serial.printf("[AI] State=%u | HI=%.1f%% | Score=%.5f (raw=%.5f) | RMS=%.4fg | Peak=%.2fHz | Lat=%luus\n",
                          static_cast<unsigned>(report.state),
                          report.health_index,
                          report.anomaly_score_ema,
                          report.anomaly_score_raw,
                          report.rms_g,
                          report.peak_freq_hz,
                          static_cast<unsigned long>(report.inference_us));
        }
    }
}
#endif
}  // namespace

void setup() {
    // Tat Brownout Detector (da gan tu loc 3V3-GND de tranh treo CPU khi bat RF Wi-Fi)
    WRITE_PERI_REG(RTC_CNTL_BROWN_OUT_REG, 0);

    Serial.begin(115200);
    delay(500);

#if DATA_LOGGER_MODE
    Serial.println("\n=== Bridge SHM ESP32-S3: DATA LOGGER MODE (100 Hz) ===");
#else
    Serial.println("\n=== Bridge SHM ESP32-S3: EDGE AI + WEB DASHBOARD ===");
#endif

#if !DATA_LOGGER_MODE
    // 0. Khoi tao man hinh OLED tren bus Wire1 (khong treo neu chua cam man hinh)
    g_oled.begin();
    g_oled.showBootStatus("Init MPU6050...", "I2C0 SDA=8 SCL=9");
#endif

    // 1. Khoi tao va hieu chuan tinh MPU6050
    while (!g_mpu.begin(I2C_SDA_PIN, I2C_SCL_PIN, I2C_CLOCK_HZ, MPU6050_ADDR)) {
        Serial.println("[System] Thu ket noi lai MPU6050 sau 2 giay...");
#if !DATA_LOGGER_MODE
        g_oled.showBootStatus("MPU6050 ERROR!", "Retry in 2s...");
#endif
        delay(2000);
    }

    Serial.println("[System] Giu yen mo hinh cau 2 giay de hieu chuan offset tinh...");
#if !DATA_LOGGER_MODE
    g_oled.showBootStatus("MPU6050 OK", "Calibrating 2s...");
#endif
    g_mpu.calibrateStaticOffset(200);

#if !DATA_LOGGER_MODE
    g_oled.showBootStatus("Starting WiFi...", "Loading AI...");
    g_dsp.begin(RMS_NOISE_THRESHOLD);
    g_featureQueue = xQueueCreate(FEATURE_QUEUE_LEN, sizeof(FeaturePacket));

    // Tao AI & Web Task tren Core 0 (cung core voi Wi-Fi/LWIP)
    xTaskCreatePinnedToCore(
        aiWebTask,
        "AI_Web_Task",
        AI_WEB_TASK_STACK,
        nullptr,
        AI_WEB_TASK_PRIORITY,
        nullptr,
        AI_WEB_TASK_CORE);
#endif

    // Tao Real-time DSP Task tren Core 1 (uu tien cao, tach khoi Wi-Fi)
    xTaskCreatePinnedToCore(
        dspTask,
        "DSP_Task",
        DSP_TASK_STACK,
        nullptr,
        DSP_TASK_PRIORITY,
        &g_dspTaskHandle,
        DSP_TASK_CORE);

    // Khoi dong nguon xung lay mau 100 Hz
#if USE_MPU_INT_PIN
    pinMode(MPU6050_INT_PIN, INPUT);
    attachInterrupt(digitalPinToInterrupt(MPU6050_INT_PIN), onMpuDataReadyISR, RISING);
    Serial.printf("[System] Kich hoat lay mau 100 Hz qua chan INT (GPIO %d).\n", MPU6050_INT_PIN);
#else
    esp_timer_create_args_t timerArgs{};
    timerArgs.callback = &onSampleTimerCallback;
    timerArgs.name = "mpu_100hz";
    ESP_ERROR_CHECK(esp_timer_create(&timerArgs, &g_sampleTimer));
    ESP_ERROR_CHECK(esp_timer_start_periodic(g_sampleTimer, SAMPLE_PERIOD_US));
    Serial.println("[System] Kich hoat lay mau 100 Hz qua esp_timer.");
#endif
}

void loop() {
    // Moi tac vu da chay tren FreeRTOS Tasks (Core 0 & Core 1)
    vTaskDelay(pdMS_TO_TICKS(1000));
}
