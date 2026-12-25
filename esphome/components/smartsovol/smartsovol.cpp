#include "smartsovol.h"

#include <cmath>
#include <cstdlib>
#include <cstring>

#include "freertos/task.h"

#include "esphome/core/hal.h"
#include "esphome/core/log.h"

namespace esphome::smartsovol {

static const char *const TAG = "smartsovol";

static constexpr uint32_t SETTLE_MS = 20;  // after a status frame: the read is over
// Online, the next exchange is at least SH01R_POLL_MS after the last one (backoff
// only delays it), so stop loading this long before it could start.
static constexpr uint32_t GUARD_MS = 200;
static constexpr TickType_t TASK_PERIOD = pdMS_TO_TICKS(10);

// Publish only on change: these are called every loop.
static void publish(sensor::Sensor *s, float value) {
    if (!s->has_state() || (s->state != value && !(std::isnan(s->state) && std::isnan(value))))
        s->publish_state(value);
}
static void publish(number::Number *n, float value) {
    if (!n->has_state() || (n->state != value && !(std::isnan(n->state) && std::isnan(value))))
        n->publish_state(value);
}
static void publish(text_sensor::TextSensor *t, const char *value) {
    if (!t->has_state() || t->state != value)
        t->publish_state(value);
}

void DryingSwitch::write_state(bool state) { this->parent_->set_drying(state); }

void LiveNumber::control(float value) { this->parent_->set_live(this->op_, value); }

void ProfileNumber::restore(float fallback) {
    this->pref_ = this->make_entity_preference<float>();
    float value;
    // Written so that NaN is rejected too.
    if (!this->pref_.load(&value) ||
        !(value >= this->traits.get_min_value() && value <= this->traits.get_max_value()))
        value = fallback;
    this->publish_state(value);
}

void ProfileNumber::control(float value) {
    this->publish_state(value);
    this->pref_.save(&value);
}

void ProfileSelect::restore(const char *fallback) {
    this->pref_ = this->make_entity_preference<uint8_t>();
    uint8_t hours;
    optional<size_t> index;
    if (this->pref_.load(&hours)) {
        char option[8];
        snprintf(option, sizeof option, "%u h", hours);
        index = this->index_of(option);
    }
    this->publish_state(index.value_or(this->index_of(fallback).value_or(0)));
}

uint8_t ProfileSelect::hours_() const { return static_cast<uint8_t>(atoi(this->current_option().c_str())); }

void ProfileSelect::control(size_t index) {
    this->publish_state(index);
    const uint8_t hours = this->hours_();
    this->pref_.save(&hours);
}

void SmartSovol::setup() {
    this->start_temperature_->restore(50);
    this->start_duration_->restore("6 h");
    this->start_fan_->restore(100);
    // Its own task, so the dryer keeps being answered while the main loop is
    // busy with Wi-Fi, OTA or HTTP.
    if (xTaskCreate(linkTask, "smartsovol", 4096, this, 5, nullptr) != pdPASS)
        this->mark_failed();
}

void SmartSovol::linkTask(void *arg) {
    auto *self = static_cast<SmartSovol *>(arg);
    // An unpowered or unconnected dryer holds the lines low: warn once, keep trying.
    for (bool warned = false; !self->bus_.begin(self->sda_, self->scl_); warned = true) {
        if (!warned)
            ESP_LOGW(TAG, "I2C bus not idle or slave init failed, retrying every second");
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
    uint8_t loaded[SH01R_CMD_LEN] = {};
    bool reload = true;
    for (;;) {
        RxFrame rx;
        if (self->bus_.receive(rx, TASK_PERIOD)) {
            LockGuard lock(self->mutex_);
            // Read the clock under the lock: a time older than a command's
            // sentMs would wrap around and expire it at once.
            self->link_.receive(rx.data, rx.len, millis());
            reload = true;
        }
        uint8_t frame[SH01R_CMD_LEN];
        bool online;
        {
            LockGuard lock(self->mutex_);
            const uint32_t now = millis();
            self->link_.tick(now);
            online = self->link_.online(now);
            self->link_.commandFrame(frame);
        }
        if (!reload && !self->bus_.txEmpty() && memcmp(frame, loaded, sizeof frame) == 0)
            continue;
        // Don't touch the FIFO while a transfer may be using it. Offline there is
        // no schedule to go by.
        const uint32_t last_rx = self->bus_.lastRxMs();  // read before the clock
        const uint32_t since_rx = millis() - last_rx;
        if (since_rx < SETTLE_MS || (online && since_rx > SH01R_POLL_MS - GUARD_MS))
            continue;
        if (self->bus_.preload(frame)) {
            reload = false;
            memcpy(loaded, frame, sizeof frame);
        }
    }
}

void SmartSovol::set_drying(bool on) {
    if (!on) {
        this->send_(SH01R_OP_STOP, 0, 0, 0);
        return;
    }
    const float temp = this->start_temperature_->state;
    const float fan = this->start_fan_->state;
    const uint16_t minutes = this->start_duration_->minutes();
    if (temp != std::floor(temp) || fan != std::floor(fan) ||
        !validStart(static_cast<long>(temp), minutes, static_cast<long>(fan))) {
        ESP_LOGW(TAG, "Unsupported start profile: %.1f C, %u min, %.1f %%", temp, minutes, fan);
        this->log_.record(SH01R_OP_START, Outcome::BadRange);
        return;
    }
    this->send_(SH01R_OP_START, static_cast<uint8_t>(temp), minutes, static_cast<uint8_t>(fan));
}

void SmartSovol::set_live(uint8_t op, float value) {
    // The number's min and max are already enforced; the frame holds integers.
    if (value != std::floor(value)) {
        this->log_.record(op, Outcome::BadRange);
        return;
    }
    const auto v = static_cast<uint16_t>(value);
    this->send_(op, op == SH01R_OP_SET_TEMP ? v : 0, op == SH01R_OP_SET_REMAINING ? v : 0,
                op == SH01R_OP_SET_FAN ? v : 0);
}

void SmartSovol::send_(uint8_t op, uint8_t temp_c, uint16_t minutes, uint8_t fan_pct) {
    LockGuard lock(this->mutex_);
    const Outcome outcome = this->link_.submit(op, temp_c, minutes, fan_pct, millis());
    this->log_.record(op, outcome, outcome == Outcome::Pending ? this->link_.last().id : 0);
}

void SmartSovol::loop() {
    bool online, has_status;
    sh01r_status_t s;
    {
        LockGuard lock(this->mutex_);
        const uint32_t now = millis();
        this->link_.tick(now);
        online = this->link_.online(now);
        has_status = this->link_.hasStatus();
        s = this->link_.status();
        this->log_.follow(this->link_.last());
    }

    char text[40];
    this->log_.format(text, sizeof text);
    if (text[0] != '\0')
        publish(this->last_command_text_sensor_, text);
    this->dryer_online_binary_sensor_->publish_state(online);
    publish(this->state_text_sensor_, stateName(online, s.state));
    if (!has_status)
        return;

    // Offline: the values are unknown. The switch keeps its last state, because
    // losing the link doesn't stop a running cycle.
    const auto known = [online](bool valid, float value) { return online && valid ? value : NAN; };
    publish(this->target_temperature_number_, known(true, s.target_c));
    publish(this->fan_speed_number_, known(true, s.fan_pct));
    publish(this->remaining_time_number_, known(true, s.remaining_min));
    publish(this->chamber_temperature_sensor_,
            known(s.chamber_c_x10 != SH01R_TEMP_UNKNOWN, s.chamber_c_x10 / 10.0f));
    publish(this->humidity_sensor_, known(s.humidity_x10 != SH01R_U16_UNKNOWN, s.humidity_x10 / 10.0f));
    publish(this->plate_ntc_sensor_, known(s.ntc_adc_x10 != SH01R_U16_UNKNOWN, s.ntc_adc_x10 / 10.0f));
    publish(this->total_time_sensor_, known(true, s.total_min));
    publish(this->error_code_sensor_, known(true, s.error_code));
    if (!online) {
        this->heater_binary_sensor_->invalidate_state();
        this->fan_running_binary_sensor_->invalidate_state();
        return;
    }
    this->drying_switch_->publish_state(s.state == SH01R_STATE_DRYING);
    this->heater_binary_sensor_->publish_state((s.flags & SH01R_FLAG_HEATER_ON) != 0);
    this->fan_running_binary_sensor_->publish_state((s.flags & SH01R_FLAG_FAN_ON) != 0);
    snprintf(text, sizeof text, "%u.%u", s.fw_major, s.fw_minor);
    publish(this->dryer_firmware_text_sensor_, text);
}

void SmartSovol::dump_config() {
    ESP_LOGCONFIG(TAG, "SmartSovol: I2C slave 0x%02X, SDA GPIO%d, SCL GPIO%d", SH01R_I2C_ADDR, this->sda_,
                  this->scl_);
}

}  // namespace esphome::smartsovol
