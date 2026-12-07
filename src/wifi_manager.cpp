#include "wifi_manager.h"
#include "config.h"

#if !DATA_LOGGER_MODE
#include <WiFi.h>

bool WifiManager::begin() {
    WiFi.mode(WIFI_OFF);
    delay(100);

    // Thu ket noi STA neu nguoi dung co dien SSID
    if (strlen(WIFI_STA_SSID) > 0) {
        Serial.printf("[WiFi] Dang ket noi STA toi '%s'...\n", WIFI_STA_SSID);
        WiFi.mode(WIFI_STA);
        WiFi.begin(WIFI_STA_SSID, WIFI_STA_PASSWORD);
        WiFi.setTxPower(WIFI_POWER_8_5dBm);

        uint32_t t0 = millis();
        while (WiFi.status() != WL_CONNECTED && (millis() - t0) < WIFI_STA_TIMEOUT_MS) {
            delay(250);
            Serial.print(".");
        }
        Serial.println();

        if (WiFi.status() == WL_CONNECTED) {
            _apMode = false;
            Serial.printf("[WiFi] Ket noi STA thanh cong! IP: %s\n", WiFi.localIP().toString().c_str());
            return true;
        }
        Serial.println("[WiFi] STA timeout -> chuyen sang che do Access Point doc lap.");
    }

    // Che do AP doc lap cho giam sat tai hien truong khong can Internet
    WiFi.mode(WIFI_AP);
    bool ok = WiFi.softAP(WIFI_AP_SSID, WIFI_AP_PASSWORD);
    WiFi.setTxPower(WIFI_POWER_8_5dBm);
    _apMode = true;
    if (ok) {
        Serial.printf("[WiFi] AP '%s' da san sang! Mat khau: %s | IP: http://%s\n",
                      WIFI_AP_SSID, WIFI_AP_PASSWORD, WiFi.softAPIP().toString().c_str());
    } else {
        Serial.println("[WiFi] Loi khoi tao Access Point!");
    }
    return ok;
}

String WifiManager::getIPAddress() const {
    return _apMode ? WiFi.softAPIP().toString() : WiFi.localIP().toString();
}
#else
bool WifiManager::begin() { return true; }
String WifiManager::getIPAddress() const { return "0.0.0.0"; }
#endif
