// SmartSovol bridge: Sovol SH01 dryer <-> Wi-Fi.
#include <Arduino.h>
#include <ArduinoOTA.h>
#include <ESPmDNS.h>
#include <WiFi.h>
#include <WiFiManager.h>
#include <Preferences.h>
#include <bootloader_random.h>
#include <esp_random.h>

#include "bridge.h"
#include "mqtt.h"
#include "settings.h"
#include "web.h"

namespace {

constexpr uint32_t kButtonWindowMs = 2000;  // after power-up, to start pressing
constexpr uint32_t kButtonHoldMs = 3000;
constexpr uint32_t kRetryMinMs = 10000, kRetryMaxMs = 60000;

// The button can't be held through reset (that enters the ROM bootloader), so
// wait a moment for it to be pressed, then require an unbroken hold.
bool buttonHeld() {
    pinMode(PIN_BOOT, INPUT_PULLUP);
    const uint32_t start = millis();
    while (digitalRead(PIN_BOOT) != LOW) {
        if (millis() - start >= kButtonWindowMs)
            return false;
        delay(10);
    }
    const uint32_t pressed = millis();
    while (millis() - pressed < kButtonHoldMs) {
        if (digitalRead(PIN_BOOT) != LOW)
            return false;
        delay(10);
    }
    return true;
}

String setupPassword() {
#ifdef SETUP_AP_PASSWORD
    static_assert(sizeof(SETUP_AP_PASSWORD) >= 9 && sizeof(SETUP_AP_PASSWORD) <= 64,
                  "SETUP_AP_PASSWORD: WPA2 needs 8 to 63 characters");
    return SETUP_AP_PASSWORD;
#else
    // Random per board, made once by the hardware RNG and kept in NVS, so it
    // survives "Forget Wi-Fi" and reflashing. 12 chars of 31 = ~59 bits.
    Preferences p;
    p.begin("setup", false);
    String password = p.getString("ap_pw", "");
    if (password.length() != 12) {
        static const char alphabet[] = "23456789abcdefghjkmnpqrstuvwxyz";
        bootloader_random_enable();  // true entropy before the radio is on
        char buf[13] = {};
        for (int i = 0; i < 12; ++i)
            buf[i] = alphabet[esp_random() % (sizeof alphabet - 1)];
        bootloader_random_disable();
        password = buf;
        p.putString("ap_pw", password);
    }
    p.end();
    return password;
#endif
}

// Blocks until Wi-Fi is set up; restarts after 3 minutes without.
void runPortal(const String &password) {
    WiFiManager wm;
    wm.setConfigPortalTimeout(180);
    // No firmware upload on the setup network. The menu only hides the button:
    // WiFiManager 2.0.17 registers /update and /u regardless, but after this
    // callback, and the first handler for a URI wins.
    std::vector<const char *> menu = {"wifi", "info", "exit"};
    wm.setMenu(menu);
    wm.setShowInfoUpdate(false);
    wm.setWebServerCallback([&wm] {
        for (const char *uri : {"/update", "/u"})
            wm.server->on(uri, [&wm] { wm.server->send(404, "text/plain", "disabled"); });
    });
    Serial.printf("Setup network SmartSovol-Setup, password %s\n", password.c_str());
    if (!wm.startConfigPortal("SmartSovol-Setup", password.c_str()))
        ESP.restart();
}

void startServices() {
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

// Keeps trying the saved network, however long it is away. Never opens the
// portal.
void reconnect() {
    static uint32_t lastTry = 0, wait = kRetryMinMs;
    if (WiFi.isConnected()) {
        wait = kRetryMinMs;
        lastTry = millis();
    } else if (millis() - lastTry >= wait) {
        lastTry = millis();
        wait = min(wait * 2, kRetryMaxMs);
        WiFi.disconnect();
        WiFi.begin();
    }
}

}  // namespace

void setup() {
    Serial.begin(115200);
    settings.load();
    bridge::begin();  // first: the portal below can block for minutes

    const String password = setupPassword();
    Serial.printf("Setup network password: %s\n", password.c_str());

    WiFi.setHostname(settings.hostname.c_str());
    WiFi.mode(WIFI_STA);
    if (buttonHeld() || !WiFiManager().getWiFiIsSaved())
        runPortal(password);
    else
        WiFi.begin();  // the saved network
    WiFi.setAutoReconnect(false);  // reconnect() does it, with backoff
}

void loop() {
    static bool started = false;
    reconnect();
    if (!started && WiFi.isConnected()) {
        started = true;
        startServices();
    }
    if (started) {
        ArduinoOTA.handle();
        web::loop();
        mqtt::loop();
    }
    delay(2);
}
