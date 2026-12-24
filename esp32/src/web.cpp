#include "web.h"

#include <ArduinoJson.h>
#include <WebServer.h>
#include <WiFi.h>
#include <WiFiManager.h>

#include "commands.h"
#include "settings.h"
#include "web_page.h"

namespace web {
namespace {

constexpr uint32_t kAckWaitMs = 3000;

WebServer server(80);
uint32_t restartAt = 0;

void sendJson(int code, const JsonDocument &doc) {
    String body;
    serializeJson(doc, body);
    server.sendHeader("Cache-Control", "no-store");
    server.send(code, "application/json", body);
}

void sendError(int code, const char *error) {
    JsonDocument doc;
    doc["error"] = error;
    sendJson(code, doc);
}

// Browsers send Origin on cross-site POSTs; curl and Moonraker don't. This
// stops a random web page from switching a heater on.
bool sameOrigin() {
    const String origin = server.header("Origin");
    if (origin.isEmpty() || origin == "http://" + server.hostHeader())
        return true;
    sendError(403, "cross-origin request refused");
    return false;
}

bool readBody(JsonDocument &doc) {
    if (!sameOrigin())
        return false;
    const String body = server.arg("plain");
    // A form-encoded body shows up as args instead of "plain".
    if (body.isEmpty() && server.args() > 0) {
        sendError(415, "send JSON with Content-Type: application/json");
        return false;
    }
    if (!body.isEmpty() && (deserializeJson(doc, body) || !doc.is<JsonObject>())) {
        sendError(400, "body must be a JSON object");
        return false;
    }
    return true;
}

int httpCode(Outcome o) {
    switch (o) {
        case Outcome::Ok: return 200;
        case Outcome::BadRange: return 400;
        case Outcome::BadState:
        case Outcome::Fault:
        case Outcome::Busy: return 409;
        case Outcome::Offline: return 503;
        case Outcome::Pending:
        case Outcome::Timeout: return 504;
        default: return 502;
    }
}

// Submits and waits for the ack. Pending = still unanswered after kAckWaitMs.
Outcome execute(const Command &c) {
    Outcome o = submit(c);
    if (o != Outcome::Pending)
        return o;
    const uint32_t start = millis();
    while (o == Outcome::Pending && millis() - start < kAckWaitMs) {
        delay(20);
        o = bridge::snapshot().last.outcome;
    }
    return o;
}

void sendResult(Outcome o) {
    JsonDocument doc;
    // Still pending: it may yet be acked; see last_command in /api/status.
    const bool pending = o == Outcome::Pending;
    doc["result"] = outcomeName(pending ? Outcome::Timeout : o);
    doc["pending"] = pending;
    sendJson(httpCode(o), doc);
}

void run(Outcome parsed, const Command &c) {
    if (parsed == Outcome::Ok)
        sendResult(execute(c));
    else if (parsed == Outcome::BadRange)
        sendResult(parsed);
    else
        sendError(400, "invalid value");
}

void getStatus() {
    const bridge::Snapshot s = bridge::snapshot();
    JsonDocument doc;
    doc["online"] = s.online;
    JsonObject link = doc["link"].to<JsonObject>();
    if (s.hasStatus)
        link["age_ms"] = s.ageMs;
    else
        link["age_ms"] = nullptr;
    link["frames_ok"] = s.framesOk;
    link["frames_bad"] = s.framesBad;
    link["uptime_s"] = millis() / 1000;
    link["rssi"] = WiFi.RSSI();
    if (s.hasStatus)
        fillDryer(doc["dryer"].to<JsonObject>(), s.status);
    else
        doc["dryer"] = nullptr;
    if (s.last.id) {
        JsonObject last = doc["last_command"].to<JsonObject>();
        last["id"] = s.last.id;
        last["op"] = opName(s.last.op);
        last["result"] = outcomeName(s.last.outcome);
        last["age_ms"] = millis() - s.last.sentMs;
    } else
        doc["last_command"] = nullptr;
    sendJson(200, doc);
}

void postStart() {
    JsonDocument body;
    if (!readBody(body))
        return;
    Command c{};
    const Outcome parsed = parseStart(body.as<JsonVariantConst>(), c);
    run(parsed, c);
}

void postStop() {
    if (sameOrigin())
        run(Outcome::Ok, {SH01R_OP_STOP});
}

void postSet() {
    JsonDocument body;
    if (!readBody(body))
        return;
    JsonObjectConst obj = body.as<JsonObjectConst>();
    if (obj.size() != 1) {
        sendError(400, "give exactly one of temp_c, fan_pct, remaining_min");
        return;
    }
    Command c{};
    const JsonPairConst field = *obj.begin();
    const Outcome parsed = parseSet(field.key().c_str(), field.value(), c);
    run(parsed, c);
}

void sendPower(bool on) {
    JsonDocument doc;
    doc["state"] = on ? "on" : "off";
    sendJson(200, doc);
}

void getPower() {
    const bridge::Snapshot s = bridge::snapshot();
    if (!s.online)
        sendError(503, "offline");
    else
        sendPower(s.status.state == SH01R_STATE_DRYING);
}

void postPowerOn() {
    if (!sameOrigin())
        return;
    const bridge::Snapshot s = bridge::snapshot();
    // Already drying: don't restart (and reset) the running cycle.
    if (s.online && s.status.state == SH01R_STATE_DRYING) {
        sendPower(true);
        return;
    }
    Command c{};
    parseStart(JsonVariantConst(), c);
    const Outcome o = execute(c);
    if (o == Outcome::Ok)
        sendPower(true);
    else
        sendResult(o);
}

void postPowerOff() {
    if (!sameOrigin())
        return;
    const Outcome o = execute({SH01R_OP_STOP});
    if (o == Outcome::Ok)
        sendPower(false);
    else
        sendResult(o);
}

void getSettings() {
    JsonDocument doc;
    doc["hostname"] = settings.hostname;
    doc["mqtt_host"] = settings.mqttHost;
    doc["mqtt_port"] = settings.mqttPort;
    doc["mqtt_user"] = settings.mqttUser;
    doc["mqtt_pass_set"] = !settings.mqttPass.isEmpty();
    doc["ota_pass_set"] = !settings.otaPass.isEmpty();
    doc["temp_c"] = settings.startTempC;
    doc["minutes"] = settings.startMinutes;
    doc["fan_pct"] = settings.startFanPct;
    sendJson(200, doc);
}

bool validHostname(const String &h) {
    if (h.isEmpty() || h.length() > 32 || h.startsWith("-") || h.endsWith("-"))
        return false;
    for (const char ch : h)
        if (!(isalnum(static_cast<unsigned char>(ch)) || ch == '-'))
            return false;
    return true;
}

// Partial update; absent fields keep their value.
void postSettings() {
    JsonDocument body;
    if (!readBody(body))
        return;
    Settings next = settings;
    next.hostname = body["hostname"] | next.hostname;
    next.mqttHost = body["mqtt_host"] | next.mqttHost;
    next.mqttPort = body["mqtt_port"] | next.mqttPort;
    next.mqttUser = body["mqtt_user"] | next.mqttUser;
    next.mqttPass = body["mqtt_pass"] | next.mqttPass;
    next.otaPass = body["ota_pass"] | next.otaPass;
    Command start{};
    if (!validHostname(next.hostname) || next.mqttPort == 0 ||
        parseStart(body.as<JsonVariantConst>(), start) != Outcome::Ok) {
        sendError(400, "invalid setting");
        return;
    }
    // parseStart fills absent fields from the current profile.
    next.startTempC = start.temp_c;
    next.startMinutes = start.minutes;
    next.startFanPct = start.fan_pct;
    const bool restart = next.hostname != settings.hostname || next.mqttHost != settings.mqttHost ||
                         next.mqttPort != settings.mqttPort ||
                         next.mqttUser != settings.mqttUser ||
                         next.mqttPass != settings.mqttPass || next.otaPass != settings.otaPass;
    settings = next;
    settings.save();
    JsonDocument doc;
    doc["saved"] = true;
    doc["restarting"] = restart;
    sendJson(200, doc);
    if (restart)
        restartAt = millis() + 500;
}

void postWifiReset() {
    if (!sameOrigin())
        return;
    JsonDocument doc;
    doc["restarting"] = true;
    sendJson(200, doc);
    delay(500);
    WiFiManager().resetSettings();
    ESP.restart();
}

}  // namespace

void begin() {
    static const char *headers[] = {"Origin"};
    server.collectHeaders(headers, 1);
    server.on("/", HTTP_GET, [] { server.send_P(200, "text/html", kPage); });
    server.on("/api/status", HTTP_GET, getStatus);
    server.on("/api/start", HTTP_POST, postStart);
    server.on("/api/stop", HTTP_POST, postStop);
    server.on("/api/set", HTTP_POST, postSet);
    server.on("/api/power", HTTP_GET, getPower);
    server.on("/api/power/on", HTTP_POST, postPowerOn);
    server.on("/api/power/off", HTTP_POST, postPowerOff);
    server.on("/api/settings", HTTP_GET, getSettings);
    server.on("/api/settings", HTTP_POST, postSettings);
    server.on("/api/wifi/reset", HTTP_POST, postWifiReset);
    server.onNotFound([] { sendError(404, "not found"); });
    server.begin();
}

void loop() {
    server.handleClient();
    if (restartAt && static_cast<int32_t>(millis() - restartAt) >= 0)
        ESP.restart();
}

}  // namespace web
