#include "settings.h"

#include <Preferences.h>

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
}

void Settings::save() const {
    Preferences p;
    p.begin("smartsovol", false);
    p.putString("host", hostname);
    p.putString("mqtt_host", mqttHost);
    p.putUShort("mqtt_port", mqttPort);
    p.putString("mqtt_user", mqttUser);
    p.putString("mqtt_pass", mqttPass);
    p.putString("ota_pass", otaPass);
    p.putUChar("temp_c", startTempC);
    p.putUShort("minutes", startMinutes);
    p.putUChar("fan_pct", startFanPct);
}
