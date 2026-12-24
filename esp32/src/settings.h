// Runtime settings, persisted in NVS.
#pragma once

#include <Arduino.h>

struct Settings {
    String hostname = "smartsovol";  // mDNS name and MQTT base topic
    String mqttHost;                 // empty = MQTT off
    uint16_t mqttPort = 1883;
    String mqttUser;
    String mqttPass;
    String otaPass;  // empty = no password
    uint8_t startTempC = 50;
    uint16_t startMinutes = 360;
    uint8_t startFanPct = 100;

    void load();
    // False if NVS refused any write; what is stored may then be partial.
    bool save() const;
};

extern Settings settings;
