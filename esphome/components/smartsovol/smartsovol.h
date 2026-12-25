// Hub: owns the link to the dryer and publishes its entities. DryerLink is
// shared by the link task (I2C) and the main loop, under mutex_. Entities are
// only touched from the main loop.
#pragma once

#include "esphome/components/binary_sensor/binary_sensor.h"
#include "esphome/components/button/button.h"
#include "esphome/components/number/number.h"
#include "esphome/components/select/select.h"
#include "esphome/components/sensor/sensor.h"
#include "esphome/components/switch/switch.h"
#include "esphome/components/text/text.h"
#include "esphome/components/text_sensor/text_sensor.h"
#include "esphome/components/update/update_entity.h"
#include "esphome/core/component.h"
#include "esphome/core/helpers.h"
#include "esphome/core/preferences.h"

#include "command_log.h"
#include "dryer_bus.h"
#include "dryer_link.h"
#include "dryer_update.h"

namespace esphome::smartsovol {

class SmartSovol;

// "Drying": on starts the profile, off stops.
class DryingSwitch : public switch_::Switch, public Parented<SmartSovol> {
protected:
    void write_state(bool state) override;
};

// A setting of the running cycle. Its state comes from the dryer.
class LiveNumber : public number::Number, public Parented<SmartSovol> {
public:
    void set_op(uint8_t op) { op_ = op; }

protected:
    void control(float value) override;
    uint8_t op_{SH01R_OP_NOP};
};

// Part of the start profile. Stored on the ESP32, sends nothing.
class ProfileNumber : public number::Number {
public:
    void restore(float fallback);

protected:
    void control(float value) override;
    ESPPreferenceObject pref_;
};

class ProfileSelect : public select::Select {
public:
    void restore(const char *fallback);
    // Options read "<hours> h". The hours are what is stored, not the option index.
    uint16_t minutes() const { return hours_() * 60; }

protected:
    void control(size_t index) override;
    uint8_t hours_() const;
    ESPPreferenceObject pref_;
};

// "Cancel dryer update".
class CancelUpdateButton : public button::Button, public Parented<SmartSovol> {
protected:
    void press_action() override;
};

// "Dryer firmware": installed = the dryer's running firmware, latest = the
// bundled image. Install starts the update; DryerUpdate stays the state.
class DryerFirmwareUpdate : public update::UpdateEntity, public Parented<SmartSovol> {
public:
    void set_latest(uint8_t major, uint8_t minor);
    // installed: "" if unknown, then nothing is published. status: the "Dryer
    // update" text, "" before any update.
    void follow(const char *installed, bool active, int progress, const char *status);
    void perform(bool force) override;
    void check() override {}

protected:
    uint16_t latest_ = 0; // major << 8 | minor
};

// "Dryer update code": the code the dryer shows.
class UpdateCodeText : public text::Text, public Parented<SmartSovol> {
protected:
    void control(const std::string &value) override;
};

class SmartSovol : public Component {
public:
    void setup() override;
    void loop() override;
    void dump_config() override;
    float get_setup_priority() const override { return setup_priority::HARDWARE; }

    void set_pins(int sda, int scl) {
        sda_ = sda;
        scl_ = scl;
    }

    void set_drying(bool on);
    void set_live(uint8_t op, float value);
    void start_update();
    void cancel_update();
    void submit_update_code(const std::string &code);

    // Without an image (no dryer_firmware_file) the update entities don't exist.
    void set_dryer_image(const uint8_t *data, uint16_t len, uint32_t crc, uint8_t major, uint8_t minor) {
        this->update_.setImage({data, len, crc, major, minor});
    }

    SUB_SWITCH(drying)
    SUB_NUMBER(target_temperature)
    SUB_NUMBER(fan_speed)
    SUB_NUMBER(remaining_time)
    SUB_TEXT_SENSOR(state)
    SUB_TEXT_SENSOR(last_command)
    SUB_TEXT_SENSOR(dryer_firmware)
    SUB_TEXT_SENSOR(dryer_update)
    SUB_SENSOR(chamber_temperature)
    SUB_SENSOR(humidity)
    SUB_SENSOR(total_time)
    SUB_SENSOR(error_code)
    SUB_SENSOR(plate_ntc)
    SUB_BINARY_SENSOR(dryer_online)
    SUB_BINARY_SENSOR(heater)
    SUB_BINARY_SENSOR(fan_running)

    void set_start_temperature_number(ProfileNumber *number) { start_temperature_ = number; }
    void set_start_fan_number(ProfileNumber *number) { start_fan_ = number; }
    void set_start_duration_select(ProfileSelect *select) { start_duration_ = select; }
    void set_dryer_firmware_update(DryerFirmwareUpdate *update) { dryer_firmware_update_ = update; }

protected:
    static void linkTask(void *arg);
    void send_(uint8_t op, uint8_t temp_c, uint16_t minutes, uint8_t fan_pct);

    ProfileNumber *start_temperature_{nullptr};
    ProfileNumber *start_fan_{nullptr};
    ProfileSelect *start_duration_{nullptr};
    DryerFirmwareUpdate *dryer_firmware_update_{nullptr};
    int sda_{-1};
    int scl_{-1};
    DryerBus bus_;  // link task only
    Mutex mutex_;
    DryerLink link_;  // under mutex_
    DryerUpdate update_;  // under mutex_
    CommandLog log_;  // main loop only
};

}  // namespace esphome::smartsovol
