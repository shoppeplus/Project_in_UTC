#include "oled_display.h"

#if !DATA_LOGGER_MODE && OLED_ENABLED
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Wire.h>

namespace {
Adafruit_SSD1306 g_display(OLED_SCREEN_WIDTH, OLED_SCREEN_HEIGHT, &Wire1, -1);

const char* stateToLabel(BridgeHealthState state) {
    switch (state) {
        case STATE_IDLE:
            return "ST: IDLE";
        case STATE_NORMAL:
            return "ST: NORMAL";
        case STATE_WARNING:
            return "! WARNING !";
        case STATE_DANGER:
            return "!! DANGER !!";
        default:
            return "ST: UNKNOWN";
    }
}
}  // namespace

bool OledDisplay::begin() {
    Wire1.begin(OLED_I2C_SDA_PIN, OLED_I2C_SCL_PIN, OLED_I2C_CLOCK_HZ);
    delay(20);

    if (!g_display.begin(SSD1306_SWITCHCAPVCC, OLED_I2C_ADDR, true, false)) {
        Serial.printf("[OLED] Khong tim thay SSD1306 tai 0x%02X (SDA=%d, SCL=%d)\n",
                      OLED_I2C_ADDR, OLED_I2C_SDA_PIN, OLED_I2C_SCL_PIN);
        _ready = false;
        return false;
    }

    _ready = true;
    g_display.setTextWrap(false);
    g_display.clearDisplay();
    g_display.display();
    Serial.printf("[OLED] SSD1306 %dx%d san sang tai 0x%02X (Wire1: SDA=%d, SCL=%d)\n",
                  OLED_SCREEN_WIDTH, OLED_SCREEN_HEIGHT, OLED_I2C_ADDR,
                  OLED_I2C_SDA_PIN, OLED_I2C_SCL_PIN);
    return true;
}

void OledDisplay::showBootStatus(const char* title, const char* subtitle) {
    if (!_ready) {
        return;
    }

    g_display.clearDisplay();
    g_display.setTextColor(SSD1306_WHITE);

    // Header bar (y = 0..15)
    g_display.setTextSize(1);
    g_display.setCursor(16, 4);
    g_display.print("BRIDGE SHM AI");
    g_display.drawFastHLine(0, 15, OLED_SCREEN_WIDTH, SSD1306_WHITE);

    // Noi dung trang thai khoi dong
    g_display.setCursor(0, 26);
    if (title != nullptr) {
        g_display.print(title);
    }

    if (subtitle != nullptr) {
        g_display.setCursor(0, 42);
        g_display.print(subtitle);
    }

    g_display.display();
}

void OledDisplay::updateReport(const HealthReport& report, const String& ipAddress, bool isApMode) {
    if (!_ready) {
        return;
    }

    g_display.clearDisplay();

    // -----------------------------------------------------------------
    // Row 1 (y = 0..15): Trang thai ket cau (dao mau khi WARNING/DANGER)
    // -----------------------------------------------------------------
    const bool isAlert = (report.state == STATE_WARNING || report.state == STATE_DANGER);
    if (isAlert) {
        g_display.fillRect(0, 0, OLED_SCREEN_WIDTH, 15, SSD1306_WHITE);
        g_display.setTextColor(SSD1306_BLACK);
    } else {
        g_display.setTextColor(SSD1306_WHITE);
        g_display.drawFastHLine(0, 15, OLED_SCREEN_WIDTH, SSD1306_WHITE);
    }

    g_display.setTextSize(1);
    g_display.setCursor(2, 4);
    g_display.print(stateToLabel(report.state));

    g_display.setCursor(104, 4);
    g_display.print(isApMode ? "AP" : "STA");

    // -----------------------------------------------------------------
    // Row 2 (y = 18..33): Health Index (%) co lon + thanh muc
    // -----------------------------------------------------------------
    g_display.setTextColor(SSD1306_WHITE);
    g_display.setTextSize(1);
    g_display.setCursor(0, 22);
    g_display.print("HI:");

    float hiClamped = constrain(report.health_index, 0.0f, 100.0f);
    char hiBuf[12];
    snprintf(hiBuf, sizeof(hiBuf), "%.1f%%", hiClamped);
    g_display.setTextSize(2);
    g_display.setCursor(20, 18);
    g_display.print(hiBuf);

    // Thanh Health Bar ben phai (x = 96..127, y = 20..31)
    constexpr int barX = 96;
    constexpr int barY = 20;
    constexpr int barW = 32;
    constexpr int barH = 12;
    g_display.drawRect(barX, barY, barW, barH, SSD1306_WHITE);
    int fillW = static_cast<int>((hiClamped / 100.0f) * (barW - 4) + 0.5f);
    if (fillW > 0) {
        g_display.fillRect(barX + 2, barY + 2, fillW, barH - 4, SSD1306_WHITE);
    }

    // -----------------------------------------------------------------
    // Row 3 (y = 36..43): RMS (g) va Peak Frequency (Hz)
    // -----------------------------------------------------------------
    char lineBuf[32];
    g_display.setTextSize(1);
    snprintf(lineBuf, sizeof(lineBuf), "RMS:%.3fg Pk:%.1fHz", report.rms_g, report.peak_freq_hz);
    g_display.setCursor(0, 36);
    g_display.print(lineBuf);

    // -----------------------------------------------------------------
    // Row 4 (y = 45..52): Anomaly Score (EMA) va do tre suy luan AI
    // -----------------------------------------------------------------
    float latencyMs = static_cast<float>(report.inference_us) / 1000.0f;
    snprintf(lineBuf, sizeof(lineBuf), "Scr:%.5f  %.1fms", report.anomaly_score_ema, latencyMs);
    g_display.setCursor(0, 45);
    g_display.print(lineBuf);

    // -----------------------------------------------------------------
    // Row 5 (y = 54..63): Dia chi IP Wi-Fi
    // -----------------------------------------------------------------
    g_display.drawFastHLine(0, 54, OLED_SCREEN_WIDTH, SSD1306_WHITE);
    snprintf(lineBuf, sizeof(lineBuf), "%s:%s", isApMode ? "AP" : "IP", ipAddress.c_str());
    g_display.setCursor(0, 56);
    g_display.print(lineBuf);

    g_display.display();
}

#else
bool OledDisplay::begin() {
    _ready = false;
    return false;
}

void OledDisplay::showBootStatus(const char* title, const char* subtitle) {
    (void)title;
    (void)subtitle;
}

void OledDisplay::updateReport(const HealthReport& report, const String& ipAddress, bool isApMode) {
    (void)report;
    (void)ipAddress;
    (void)isApMode;
}
#endif
