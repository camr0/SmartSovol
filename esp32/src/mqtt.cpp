#include "mqtt.h"

#include <ArduinoJson.h>
#include <PubSubClient.h>
#include <WiFi.h>

#include "commands.h"
#include "settings.h"

namespace mqtt {
namespace {

constexpr uint32_t kRetryMs = 30000;
constexpr uint32_t kRepublishMs = 30000;
// A retained "start" must not switch the heater on, and PubSubClient hides the
// retain flag. connect() deletes retained commands before subscribing; messages
// in the first moments of a session are dropped too, in case the broker
// refused that.
constexpr uint32_t kIgnoreAfterConnectMs = 2000;
const char *const kCommandTopics[] = {"cmd/start", "cmd/stop", "set/temp_c", "set/fan_pct",
                                      "set/remaining_min"};

WiFiClient net;
PubSubClient client(net);
String base, deviceId;
char brokerHost[254];  // PubSubClient keeps the pointer; settings can change
uint32_t lastAttempt = 0, listeningSince = 0, lastState = 0, seenId = 0;
bool listening = false;  // the session's first loop() has run
Outcome seenOutcome = Outcome::None;
bool available = false;
String sentState;

String topic(const char *suffix) { return base + "/" + suffix; }

bool publishJson(const String &t, const JsonDocument &doc, bool retain) {
    String body;
    serializeJson(doc, body);
    return client.publish(t.c_str(), body.c_str(), retain);
}

void publishResult(uint8_t op, Outcome o) {
    JsonDocument doc;
    doc["op"] = opName(op);
    doc["result"] = outcomeName(o);
    publishJson(topic("result"), doc, false);
    sentState = "";  // republish, so Home Assistant sliders snap back
}

void onMessage(char *t, uint8_t *payload, unsigned len) {
    if (millis() - listeningSince < kIgnoreAfterConnectMs)
        return;
    const String suffix = String(t).substring(base.length() + 1);
    JsonDocument body;
    // Buttons send "PRESS", which doesn't parse: same as an empty body.
    const bool parsedJson = !deserializeJson(body, reinterpret_cast<const char *>(payload), len);
    Command c{};
    Outcome o = Outcome::BadOp;
    if (suffix == "cmd/start") {
        // Empty payloads are ignored: clearing a retained topic must never start the heater.
        const bool press = len == 5 && !memcmp(payload, "PRESS", 5);
        if (press)
            body.clear();
        if (press || (parsedJson && body.is<JsonObject>()))
            o = parseStart(body.as<JsonVariantConst>(), c);
        c.op = SH01R_OP_START;
    } else if (suffix == "cmd/stop") {
        c = {SH01R_OP_STOP};
        o = Outcome::Ok;
    } else if (suffix.startsWith("set/") && parsedJson) {
        o = parseSet(suffix.c_str() + 4, body.as<JsonVariantConst>(), c);
    }
    if (o == Outcome::Ok)
        o = submit(c);
    if (o != Outcome::Pending)  // accepted commands are reported from loop()
        publishResult(c.op, o);
}

void discover(const char *component, const char *object, const char *name,
              JsonDocument &doc) {
    doc["name"] = name;
    doc["unique_id"] = deviceId + "_" + object;
    doc["availability_topic"] = topic("availability");
    JsonObject dev = doc["device"].to<JsonObject>();
    dev["identifiers"][0] = deviceId;
    dev["name"] = "Sovol SH01 dryer";
    dev["manufacturer"] = "Sovol";
    dev["model"] = "SH01";
    dev["configuration_url"] = "http://" + WiFi.localIP().toString() + "/";
    publishJson("homeassistant/" + String(component) + "/" + deviceId + "/" + object + "/config",
                doc, true);
}

void sensor(const char *object, const char *name, const char *unit, const char *deviceClass) {
    JsonDocument doc;
    doc["state_topic"] = topic("state");
    doc["value_template"] = "{{ value_json." + String(object) + " }}";
    if (unit) {
        doc["unit_of_measurement"] = unit;
        doc["state_class"] = "measurement";
    }
    if (deviceClass)
        doc["device_class"] = deviceClass;
    discover("sensor", object, name, doc);
}

void number(const char *object, const char *field, const char *name, const char *unit, int min,
            int max, int step) {
    JsonDocument doc;
    doc["state_topic"] = topic("state");
    doc["value_template"] = "{{ value_json." + String(object) + " }}";
    doc["command_topic"] = topic("set/") + field;
    doc["unit_of_measurement"] = unit;
    doc["min"] = min;
    doc["max"] = max;
    doc["step"] = step;
    doc["mode"] = "box";
    discover("number", object, name, doc);
}

void button(const char *object, const char *name) {
    JsonDocument doc;
    doc["command_topic"] = topic("cmd/") + object;
    discover("button", object, name, doc);
}

void announce() {
    sensor("chamber_c", "Chamber temperature", "°C", "temperature");
    sensor("humidity_pct", "Humidity", "%", "humidity");
    sensor("remaining_min", "Remaining time", "min", "duration");
    sensor("state", "State", nullptr, nullptr);
    // Limits of the SmartSovol dryer firmware (firmware/hc32/src/config.h).
    number("target_c", "temp_c", "Target temperature", "°C", 40, 70, 5);
    number("fan_pct", "fan_pct", "Fan speed", "%", 10, 100, 10);
    number("remaining_min", "remaining_min", "Set remaining time", "min", 1, 5760, 1);
    button("start", "Start");
    button("stop", "Stop");
}

void connect() {
    const String will = topic("availability");
    const char *user = settings.mqttUser.isEmpty() ? nullptr : settings.mqttUser.c_str();
    const char *pass = user ? settings.mqttPass.c_str() : nullptr;
    if (!client.connect(deviceId.c_str(), user, pass, will.c_str(), 0, true, "offline")) {
        log_w("MQTT connect failed, state %d", client.state());
        return;
    }
    // Before subscribing, so our own empty messages don't come back as commands.
    for (const char *suffix : kCommandTopics)
        client.publish(topic(suffix).c_str(), "", true);
    client.subscribe(topic("cmd/+").c_str());
    client.subscribe(topic("set/+").c_str());
    listening = false;
    announce();
    client.publish(will.c_str(), "offline", true);
    available = false;
    sentState = "";
}

}  // namespace

void begin() {
    if (settings.mqttHost.isEmpty())
        return;
    base = settings.hostname;
    char id[32];
    snprintf(id, sizeof id, "smartsovol_%06x",
             static_cast<unsigned>((ESP.getEfuseMac() >> 24) & 0xFFFFFF));
    deviceId = id;
    strlcpy(brokerHost, settings.mqttHost.c_str(), sizeof brokerHost);
    client.setServer(brokerHost, settings.mqttPort);
    client.setBufferSize(1024);
    client.setSocketTimeout(5);
    client.setCallback(onMessage);
    lastAttempt = millis() - kRetryMs;
}

void loop() {
    if (settings.mqttHost.isEmpty() || base.isEmpty() || !WiFi.isConnected())
        return;
    if (!client.connected()) {
        if (millis() - lastAttempt >= kRetryMs) {
            lastAttempt = millis();
            connect();
        }
        return;
    }
    if (!listening) {
        listening = true;
        listeningSince = millis();
    }
    client.loop();

    const bridge::Snapshot s = bridge::snapshot();
    if (s.online != available) {
        available = s.online;
        client.publish(topic("availability").c_str(), available ? "online" : "offline", true);
        sentState = "";
    }
    // Again if a late ack replaces "unknown" with the real result.
    if ((s.last.id != seenId || s.last.outcome != seenOutcome) &&
        s.last.outcome != Outcome::Pending) {
        seenId = s.last.id;
        seenOutcome = s.last.outcome;
        publishResult(s.last.op, s.last.outcome);
    }
    if (!s.online || millis() - lastState < 1000)
        return;
    JsonDocument doc;
    fillDryer(doc.to<JsonObject>(), s.status);
    String body;
    serializeJson(doc, body);
    if (body == sentState && millis() - lastState < kRepublishMs)
        return;
    if (client.publish(topic("state").c_str(), body.c_str(), true)) {
        sentState = body;
        lastState = millis();
    }
}

}  // namespace mqtt
