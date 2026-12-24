#include "settings.h"

#include <Preferences.h>

#include "dryer_link.h"

Settings settings;

void Settings::load() {
    Preferences p;
    if (!p.begin("smartsovol", true))
        return;  // first boot: keep the defaults
    hostname = p.getString("host", hostname);
    mqttHost = p.getString("mqtt_host", mqttHost);
    mqttPort = p.getUShort("mqtt_port", mqttPort);
    mqttUser = p.getString("mqtt_user", mqttUser);
    mqttPass = p.getString("mqtt_pass", mqttPass);
    otaPass = p.getString("ota_pass", otaPass);
    startTempC = p.getUChar("temp_c", startTempC);
    startMinutes = p.getUShort("minutes", startMinutes);
    startFanPct = p.getUChar("fan_pct", startFanPct);
    // An older build stored any profile; an unsupported one would block every
    // later save and default start.
    if (!validStart(startTempC, startMinutes, startFanPct)) {
        const Settings defaults;
        startTempC = defaults.startTempC;
        startMinutes = defaults.startMinutes;
        startFanPct = defaults.startFanPct;
    }
}

bool Settings::save() const {
    Preferences p;
    if (!p.begin("smartsovol", false))
        return false;
    // putString returns 0 both on failure and for "", so read the value back.
    const auto str = [&p](const char *key, const String &value) {
        return p.putString(key, value) == value.length() && p.getString(key, "\x01") == value;
    };
    // Stops at the first failure. Credentials go before the broker address, so
    // a new address is never stored next to credentials that failed to clear.
    return str("mqtt_user", mqttUser) && str("mqtt_pass", mqttPass) && str("host", hostname) &&
           str("mqtt_host", mqttHost) && p.putUShort("mqtt_port", mqttPort) == sizeof mqttPort &&
           str("ota_pass", otaPass) && p.putUChar("temp_c", startTempC) == sizeof startTempC &&
           p.putUShort("minutes", startMinutes) == sizeof startMinutes &&
           p.putUChar("fan_pct", startFanPct) == sizeof startFanPct;
}
