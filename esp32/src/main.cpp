// SmartSovol bridge: Sovol SH01 dryer <-> Wi-Fi.
#include <Arduino.h>
#include <ArduinoOTA.h>
#include <ESPmDNS.h>
#include <WiFi.h>
#include <WiFiManager.h>

#include "bridge.h"
#include "mqtt.h"
#include "settings.h"
#include "web.h"

void setup() {
    Serial.begin(115200);
    settings.load();
    bridge::begin();  // first: the portal below can block for minutes

    WiFi.setHostname(settings.hostname.c_str());
    WiFiManager wm;
    wm.setConfigPortalTimeout(180);
    // Restarting retries the saved network, e.g. after a power cut where the
    // router comes back later than we do.
    if (!wm.autoConnect("SmartSovol-Setup"))
        ESP.restart();

    ArduinoOTA.setHostname(settings.hostname.c_str());
    if (!settings.otaPass.isEmpty())
        ArduinoOTA.setPassword(settings.otaPass.c_str());
    ArduinoOTA.begin();  // also starts mDNS as <hostname>.local
    MDNS.addService("http", "tcp", 80);

    web::begin();
    mqtt::begin();
    Serial.printf("http://%s.local/ (%s)\n", settings.hostname.c_str(),
                  WiFi.localIP().toString().c_str());
}

void loop() {
    ArduinoOTA.handle();
    web::loop();
    mqtt::loop();
    delay(2);
}
