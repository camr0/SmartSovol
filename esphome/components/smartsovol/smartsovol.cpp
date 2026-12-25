#include "smartsovol.h"

#include <cmath>
#include <cstdlib>
#include <cstring>

#include "freertos/task.h"

#include "esphome/core/hal.h"
#include "esphome/core/log.h"

namespace esphome::smartsovol {

static const char *const TAG = "smartsovol";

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

void CancelUpdateButton::press_action() { this->parent_->cancel_update(); }

// Short: Home Assistant keeps 255 characters, and the status is appended.
static const char *const UPDATE_SUMMARY = "Stop drying first. The dryer restarts and shows a 4-digit code: "
                                          "type it into \"Dryer update code\", under Configuration on the device page.";

void DryerFirmwareUpdate::set_latest(uint8_t major, uint8_t minor) {
    char version[8];
    snprintf(version, sizeof version, "%u.%u", major, minor);
    this->latest_ = major << 8 | minor;
    this->update_info_.latest_version = version;
    this->update_info_.title = "SmartSovol dryer firmware";
    this->update_info_.summary = UPDATE_SUMMARY;
}

void DryerFirmwareUpdate::follow(const char *installed, bool active, int progress, const char *status) {
    // Until the dryer is heard, Home Assistant shows the entity as unknown. An
    // empty installed version would read as "update available".
    if (installed[0] == '\0')
        return;
    // Offered only if newer, compared as numbers like Home Assistant does (1.10
    // is after 1.9): a dryer with a newer USB-flashed build isn't offered this.
    unsigned major = 0, minor = 0;
    sscanf(installed, "%u.%u", &major, &minor);
    update::UpdateState state;
    if (active)
        state = update::UPDATE_STATE_INSTALLING;
    else if (this->latest_ > (major << 8 | minor))
        state = update::UPDATE_STATE_AVAILABLE;
    else
        state = update::UPDATE_STATE_NO_UPDATE;
    std::string summary = UPDATE_SUMMARY;
    if (status[0] != '\0')
        summary.append("\n\nDryer update: ").append(status);
    const bool has_progress = progress >= 0;
    if (state == this->state_ && this->update_info_.current_version == installed &&
        this->update_info_.has_progress == has_progress && (!has_progress || this->update_info_.progress == progress) &&
        this->update_info_.summary == summary)
        return;
    this->state_ = state;
    this->update_info_.current_version = installed;
    this->update_info_.has_progress = has_progress;
    this->update_info_.progress = has_progress ? progress : 0;
    this->update_info_.summary = std::move(summary);
    this->publish_state();
}

// Always asks: a refusal (dryer offline, drying, ...) shows in the summary.
void DryerFirmwareUpdate::perform(bool force) { this->parent_->start_update(); }

void UpdateCodeText::control(const std::string &value) {
    this->parent_->submit_update_code(value);
    // Empty again: a code is good for one try.
    this->publish_state("");
}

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
    if (this->dryer_firmware_update_ != nullptr)
        this->dryer_firmware_update_->set_latest(this->update_.image().major, this->update_.image().minor);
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
    for (;;) {
        RxFrame rx;
        if (self->bus_.receive(rx, TASK_PERIOD)) {
            LockGuard lock(self->mutex_);
            // Read the clock under the lock: a time older than a command's
            // sentMs would wrap around and expire it at once.
            const uint32_t now = millis();
            if (rx.len > 0 && rx.data[0] == SH01B_STATUS_MAGIC)
                self->update_.receive(rx.data, rx.len, now);
            else if (self->link_.receive(rx.data, rx.len, now))
                self->update_.appRunning(self->link_.status());
        }
        // The dryer reads right after it writes, so this frame answers the
        // frame just received at its next exchange.
        TxFrame frame;
        {
            LockGuard lock(self->mutex_);
            const uint32_t now = millis();
            self->link_.tick(now);
            self->update_.tick(self->link_, now);
            if (self->update_.present(now)) {
                frame.len = SH01B_REPLY_LEN;
                self->update_.replyFrame(frame.data);
            } else {
                frame.len = SH01R_CMD_LEN;
                self->link_.commandFrame(frame.data);
            }
        }
        self->bus_.setFrame(frame);
        self->bus_.releaseStuckClock();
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
    const uint32_t now = millis();
    if (this->update_.busy(now)) {
        this->log_.record(op, Outcome::Updating);
        return;
    }
    const Outcome outcome = this->link_.submit(op, temp_c, minutes, fan_pct, now);
    this->log_.record(op, outcome, outcome == Outcome::Pending ? this->link_.last().id : 0);
}

void SmartSovol::start_update() {
    LockGuard lock(this->mutex_);
    this->update_.start(this->link_, millis());
}

void SmartSovol::cancel_update() {
    LockGuard lock(this->mutex_);
    this->update_.cancel(millis());
}

void SmartSovol::submit_update_code(const std::string &code) {
    LockGuard lock(this->mutex_);
    if (!this->update_.submitCode(code.c_str(), millis()))
        ESP_LOGW(TAG, "Update code ignored: the dryer isn't asking for one, or it isn't 4 digits");
}

void SmartSovol::loop() {
    bool online, updating, has_status, update_active, update_idle;
    int update_progress;
    sh01r_status_t s;
    char update_text[80];
    char installed[8] = "";  // dryer firmware, "" if unknown
    {
        LockGuard lock(this->mutex_);
        const uint32_t now = millis();
        this->link_.tick(now);
        this->update_.tick(this->link_, now);
        updating = this->update_.present(now);
        // In the bootloader the app's last values are stale.
        online = this->link_.online(now) && !updating;
        has_status = this->link_.hasStatus();
        s = this->link_.status();
        this->log_.follow(this->link_.last());
        this->update_.describe(update_text, sizeof update_text);
        update_active = this->update_.active();
        update_idle = this->update_.phase() == UpdatePhase::Idle;
        update_progress = this->update_.progress();
        // Between DONE and the new app's first status, the last status is the old app's.
        const FirmwareImage &image = this->update_.image();
        if (!online && this->update_.phase() == UpdatePhase::Done)
            snprintf(installed, sizeof installed, "%u.%u", image.major, image.minor);
        else if (has_status)
            snprintf(installed, sizeof installed, "%u.%u", s.fw_major, s.fw_minor);
    }

    char text[40];
    this->log_.format(text, sizeof text);
    if (text[0] != '\0')
        publish(this->last_command_text_sensor_, text);
    if (this->dryer_update_text_sensor_ != nullptr)
        publish(this->dryer_update_text_sensor_, update_text);
    if (this->dryer_firmware_update_ != nullptr)
        this->dryer_firmware_update_->follow(installed, update_active, update_progress, update_idle ? "" : update_text);
    this->dryer_online_binary_sensor_->publish_state(online || updating);
    publish(this->state_text_sensor_, updating ? "updating" : stateName(online, s.state));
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
