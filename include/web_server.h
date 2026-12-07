#pragma once

#include <Arduino.h>
#include "data_types.h"

class BridgeWebServer {
public:
    bool begin();
    void loop();
    void broadcastReport(const HealthReport& report);
};
