// The I2C slave side and the shared, mutex-protected DryerLink.
#pragma once

#include "dryer_link.h"

namespace bridge {

struct Snapshot {
    bool online;
    bool hasStatus;
    sh01r_status_t status;
    CommandRecord last;
    uint32_t ageMs;  // since the last valid status frame
    uint32_t framesOk, framesBad;
    uint32_t dryerReboots;
};

// Starts the link task. Independent of loop(), so it keeps running while Wi-Fi
// setup, HTTP handlers or MQTT connects block.
void begin();
Outcome submit(uint8_t op, uint8_t temp_c, uint16_t minutes, uint8_t fan_pct);
Snapshot snapshot();

}  // namespace bridge
