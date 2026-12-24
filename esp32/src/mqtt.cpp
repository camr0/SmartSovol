#include "mqtt.h"

#include <ArduinoJson.h>
#include <WiFi.h>
#include <mqtt_client.h>

#include <atomic>

#include "commands.h"
#include "settings.h"

namespace mqtt {
namespace {

constexpr uint32_t kRetryMs = 30000;
constexpr uint32_t kRepublishMs = 30000;

// A command message, passed from the MQTT task to loop().
struct Message {
    char suffix[24];  // topic below <base>/
    char payload[192];
    size_t len;
};

esp_mqtt_client_handle_t client;
QueueHandle_t inbox;
std::atomic<bool> connected{false};
std::atomic<uint32_t> session{0};  // counts connections
uint32_t announced = 0;            // the last session set up by loop()
String base, deviceId;
uint32_t lastState = 0, seenId = 0;
Outcome seenOutcome = Outcome::None;
bool available = false;
String sentState;

String topic(const char *suffix) { return base + "/" + suffix; }

bool publish(const String &t, const char *payload, bool retain) {
    return esp_mqtt_client_publish(client, t.c_str(), payload, 0, 0, retain) >= 0;
}

bool publishJson(const String &t, const JsonDocument &doc, bool retain) {
    String body;
    serializeJson(doc, body);
    return publish(t, body.c_str(), retain);
}

void publishResult(uint8_t op, Outcome o) {
    JsonDocument doc;
    doc["op"] = opName(op);
    doc["result"] = outcomeName(o);
    publishJson(topic("result"), doc, false);
    sentState = "";  // republish, so Home Assistant sliders snap back
}

void onMessage(const Message &m) {
    const String suffix = m.suffix;
    const char *payload = m.payload;
    const size_t len = m.len;
    JsonDocument body;
    // Buttons send "PRESS", which doesn't parse: same as an empty body.
    const bool parsedJson = !deserializeJson(body, payload, len);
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

// Runs in the MQTT task: only filters, then queues for loop().
void onEvent(void *, esp_event_base_t, int32_t id, void *data) {
    const auto *event = static_cast<esp_mqtt_event_handle_t>(data);
    if (id == MQTT_EVENT_CONNECTED) {
        ++session;
        connected = true;
    } else if (id == MQTT_EVENT_DISCONNECTED) {
        connected = false;
    } else if (id == MQTT_EVENT_DATA) {
        // A retained message is an old one replayed on subscribe: it must never
        // switch the heater on.
        if (event->retain) {
            log_w("ignored a retained command");
            return;
        }
        Message m{};
        const size_t skip = base.length() + 1;
        // Commands are tiny, so anything split over several events is not one.
        if (event->current_data_offset || event->data_len != event->total_data_len ||
            static_cast<size_t>(event->data_len) >= sizeof m.payload ||
            static_cast<size_t>(event->topic_len) <= skip ||
            static_cast<size_t>(event->topic_len) - skip >= sizeof m.suffix)
            return;
        memcpy(m.suffix, event->topic + skip, event->topic_len - skip);
        memcpy(m.payload, event->data, event->data_len);
        m.len = event->data_len;
        if (xQueueSend(inbox, &m, 0) != pdTRUE)
            log_w("command dropped, queue full");
    }
}

// Once per connection.
void setupSession() {
    esp_mqtt_client_subscribe(client, topic("cmd/+").c_str(), 0);
    esp_mqtt_client_subscribe(client, topic("set/+").c_str(), 0);
    announce();
    publish(topic("availability"), "offline", true);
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
    const String will = topic("availability");

    // The client copies every string here, so later settings changes can't
    // pull the broker address from under it.
    esp_mqtt_client_config_t config = {};
    config.host = settings.mqttHost.c_str();
    config.port = settings.mqttPort;
    config.transport = MQTT_TRANSPORT_OVER_TCP;
    config.client_id = deviceId.c_str();
    if (!settings.mqttUser.isEmpty()) {
        config.username = settings.mqttUser.c_str();
        config.password = settings.mqttPass.c_str();
    }
    config.lwt_topic = will.c_str();
    config.lwt_msg = "offline";
    config.lwt_retain = 1;
    config.keepalive = 15;  // broker sends the "offline" will ~23 s after the bridge drops (default 120 s)
    config.buffer_size = 1024;
    config.reconnect_timeout_ms = kRetryMs;
    config.network_timeout_ms = 5000;

    inbox = xQueueCreate(8, sizeof(Message));
    client = esp_mqtt_client_init(&config);
    if (!inbox || !client) {
        log_e("MQTT init failed");
        return;
    }
    esp_mqtt_client_register_event(client, static_cast<esp_mqtt_event_id_t>(ESP_EVENT_ANY_ID),
                                   onEvent, nullptr);
    if (esp_mqtt_client_start(client) != ESP_OK)
        log_e("MQTT start failed");
}

void loop() {
    if (!client || !inbox)
        return;
    Message m;
    while (xQueueReceive(inbox, &m, 0) == pdTRUE)
        onMessage(m);
    if (!connected)
        return;
    const uint32_t current = session;
    if (current != announced) {
        announced = current;
        setupSession();
    }

    const bridge::Snapshot s = bridge::snapshot();
    if (s.online != available) {
        available = s.online;
        publish(topic("availability"), available ? "online" : "offline", true);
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
    if (publish(topic("state"), body.c_str(), true)) {
        sentState = body;
        lastState = millis();
    }
}

}  // namespace mqtt
