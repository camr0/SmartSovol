// What HTTP and MQTT share: command parsing and the status JSON.
#pragma once

#include <ArduinoJson.h>

#include "bridge.h"

struct Command {
    uint8_t op;
    uint8_t temp_c;
    uint16_t minutes;
    uint8_t fan_pct;

    Command(uint8_t o = SH01R_OP_NOP, uint8_t t = 0, uint16_t m = 0, uint8_t f = 0)
        : op(o), temp_c(t), minutes(m), fan_pct(f) {}
};

// Ok, BadRange or BadOp (malformed request). A start profile is checked against
// the supported sets; for `set` only the frame's limits, the dryer decides.
Outcome parseStart(JsonVariantConst body, Command &out);  // missing fields: defaults
Outcome parseSet(const char *field, JsonVariantConst value, Command &out);
Outcome submit(const Command &c);

const char *opName(uint8_t op);
const char *stateName(uint8_t state);
// The decoded status frame.
void fillDryer(JsonObject out, const sh01r_status_t &s);
