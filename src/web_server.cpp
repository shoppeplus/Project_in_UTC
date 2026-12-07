#include "web_server.h"
#include "ai_model_data.h"
#include "config.h"
#include "dashboard.h"

#if !DATA_LOGGER_MODE
#include <WebServer.h>
#include <WebSocketsServer.h>

namespace {
WebServer g_httpServer(HTTP_SERVER_PORT);
WebSocketsServer g_wsServer(WS_SERVER_PORT);

const char* stateToString(BridgeHealthState s) {
    switch (s) {
        case STATE_IDLE:    return "IDLE";
        case STATE_NORMAL:  return "NORMAL";
        case STATE_WARNING: return "WARNING";
        case STATE_DANGER:  return "DANGER";
        default:            return "IDLE";
    }
}

void onWebSocketEvent(uint8_t clientNum, WStype_t type, uint8_t* payload, size_t length) {
    (void)payload;
    (void)length;
    if (type == WStype_CONNECTED) {
        Serial.printf("[WS] Client #%u da ket noi.\n", clientNum);
    } else if (type == WStype_DISCONNECTED) {
        Serial.printf("[WS] Client #%u da ngat ket noi.\n", clientNum);
    }
}
}  // namespace

bool BridgeWebServer::begin() {
    g_httpServer.on("/", HTTP_GET, []() {
        g_httpServer.send_P(200, "text/html; charset=utf-8", DASHBOARD_HTML);
    });

    g_httpServer.on("/health", HTTP_GET, []() {
        g_httpServer.send(200, "application/json", "{\"status\":\"ok\"}");
    });

    g_httpServer.begin();
    g_wsServer.begin();
    g_wsServer.onEvent(onWebSocketEvent);

    Serial.printf("[Web] HTTP Server: port %d | WebSocket: port %d\n",
                  HTTP_SERVER_PORT, WS_SERVER_PORT);
    return true;
}

void BridgeWebServer::loop() {
    g_httpServer.handleClient();
    g_wsServer.loop();
}

void BridgeWebServer::broadcastReport(const HealthReport& report) {
    if (g_wsServer.connectedClients() == 0) {
        return;
    }

    // Tao chuoi JSON gon nhe (khong can ArduinoJson de giam phan manh Heap)
    String json;
    json.reserve(1024);
    json += "{\"ts\":";
    json += report.timestamp_ms;
    json += ",\"state\":\"";
    json += stateToString(report.state);
    json += "\",\"hi\":";
    json += String(report.health_index, 1);
    json += ",\"score\":";
    json += String(report.anomaly_score_ema, 5);
    json += ",\"raw_score\":";
    json += String(report.anomaly_score_raw, 5);
    json += ",\"t_warn\":";
    json += String(ANOMALY_THRESHOLD_WARNING, 5);
    json += ",\"t_danger\":";
    json += String(ANOMALY_THRESHOLD_DANGER, 5);
    json += ",\"rms\":";
    json += String(report.rms_g, 4);
    json += ",\"peak_hz\":";
    json += String(report.peak_freq_hz, 2);
    json += ",\"infer_us\":";
    json += report.inference_us;
    json += ",\"trained\":";
    json += (AI_MODEL_TRAINED ? "true" : "false");
    json += ",\"fft\":[";
    for (int i = 0; i < AI_FEATURE_DIM; ++i) {
        if (i > 0) json += ',';
        json += String(report.spectrum_raw[i], 3);
    }
    json += "]}";

    g_wsServer.broadcastTXT(json);
}
#else
bool BridgeWebServer::begin() { return true; }
void BridgeWebServer::loop() {}
void BridgeWebServer::broadcastReport(const HealthReport&) {}
#endif
