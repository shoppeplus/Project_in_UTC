#pragma once

#include <Arduino.h>

class WifiManager {
public:
    bool begin();
    String getIPAddress() const;
    bool isAPMode() const { return _apMode; }

private:
    bool _apMode = true;
};
