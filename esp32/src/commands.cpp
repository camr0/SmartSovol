#include "commands.h"

#include "settings.h"

namespace {

Outcome readInt(JsonVariantConst v, long max, long &out) {
    if (v.is<long>())
        out = v.as<long>();
    else if (v.is<float>() && v.as<float>() == static_cast<long>(v.as<float>()))
        out = static_cast<long>(v.as<float>());
    else
        return Outcome::BadOp;
    return out >= 0 && out <= max ? Outcome::Ok : Outcome::BadRange;
}

}  // namespace

Outcome parseStart(JsonVariantConst body, Command &out) {
    long temp = settings.startTempC, minutes = settings.startMinutes, fan = settings.startFanPct;
    const struct {
        const char *key;
        long max;
        long &value;
    } fields[] = {{"temp_c", 255, temp}, {"minutes", 65535, minutes}, {"fan_pct", 255, fan}};
    for (const auto &f : fields) {
        JsonVariantConst v = body[f.key];
        if (v.isNull())
            continue;
        const Outcome o = readInt(v, f.max, f.value);
        if (o != Outcome::Ok)
            return o;
    }
    if (!validStart(temp, minutes, fan))
        return Outcome::BadRange;
    out = {SH01R_OP_START, static_cast<uint8_t>(temp), static_cast<uint16_t>(minutes),
           static_cast<uint8_t>(fan)};
    return Outcome::Ok;
}

Outcome parseSet(const char *field, JsonVariantConst value, Command &out) {
    long v = 0;
    Outcome o = Outcome::BadOp;
    if (!strcmp(field, "temp_c")) {
        o = readInt(value, 255, v);
        out = {SH01R_OP_SET_TEMP, static_cast<uint8_t>(v)};
    } else if (!strcmp(field, "fan_pct")) {
        o = readInt(value, 255, v);
        out = {SH01R_OP_SET_FAN};
        out.fan_pct = static_cast<uint8_t>(v);
    } else if (!strcmp(field, "remaining_min")) {
        o = readInt(value, 65535, v);
        out = {SH01R_OP_SET_REMAINING};
        out.minutes = static_cast<uint16_t>(v);
    }
    return o;
}

Outcome submit(const Command &c) { return bridge::submit(c.op, c.temp_c, c.minutes, c.fan_pct); }

const char *opName(uint8_t op) {
    static const char *const names[] = {"nop",      "start",   "stop",
                                        "set_temp", "set_fan", "set_remaining"};
    return op < 6 ? names[op] : "unknown";
}

const char *stateName(uint8_t state) {
    static const char *const names[] = {"off", "standby", "drying", "finished", "fault"};
    return state < 5 ? names[state] : "unknown";
}

void fillDryer(JsonObject out, const sh01r_status_t &s) {
    out["state"] = stateName(s.state);
    if (s.chamber_c_x10 == SH01R_TEMP_UNKNOWN)
        out["chamber_c"] = nullptr;
    else
        out["chamber_c"] = serialized(String(s.chamber_c_x10 / 10.0f, 1));
    if (s.humidity_x10 == SH01R_U16_UNKNOWN)
        out["humidity_pct"] = nullptr;
    else
        out["humidity_pct"] = serialized(String(s.humidity_x10 / 10.0f, 1));
    if (s.ntc_adc_x10 == SH01R_U16_UNKNOWN)
        out["ntc_adc"] = nullptr;
    else
        out["ntc_adc"] = serialized(String(s.ntc_adc_x10 / 10.0f, 1));
    out["target_c"] = s.target_c;
    out["fan_pct"] = s.fan_pct;
    out["remaining_min"] = s.remaining_min;
    out["total_min"] = s.total_min;
    out["heater_on"] = (s.flags & SH01R_FLAG_HEATER_ON) != 0;
    out["fan_on"] = (s.flags & SH01R_FLAG_FAN_ON) != 0;
    if (s.flags & SH01R_FLAG_SENSOR_SHT4X)
        out["sensor"] = "sht4x";
    else if (s.flags & SH01R_FLAG_SENSOR_AHT20)
        out["sensor"] = "aht20";
    else
        out["sensor"] = nullptr;
    out["resumed"] = (s.flags & SH01R_FLAG_RESUMED) != 0;
    out["error_code"] = s.error_code;
    if (s.profile == 0xFF)
        out["profile"] = nullptr;
    else
        out["profile"] = s.profile;
    out["fw"] = String(s.fw_major) + "." + String(s.fw_minor);
}
