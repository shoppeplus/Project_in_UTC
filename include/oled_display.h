#pragma once

#include <Arduino.h>
#include "config.h"
#include "data_types.h"

class OledDisplay {
public:
    bool begin();
    bool isReady() const { return _ready; }

    void showBootStatus(const char* title, const char* subtitle = nullptr);
    void updateReport(const HealthReport& report, const String& ipAddress, bool isApMode);

private:
    bool _ready = false;
};
