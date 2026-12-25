/* Command validation and dispatch: real remote.c + controller.c + storage.c,
 * driven only through packed frames on a fake I2C slave. */
#include "config.h"
#include "controller.h"
#include "flash_hal.h"
#include "hal.h"
#include "lcd.h"
#include "remote.h"
#include "sensor.h"
#include "storage.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned checks, row;
#define CHECK(x)                                                                                   \
    do {                                                                                           \
        ++checks;                                                                                  \
        if (!(x)) {                                                                                \
            fprintf(stderr, "FAIL remote:%u row %u %s\n", __LINE__, row, #x);                      \
            exit(1);                                                                               \
        }                                                                                          \
    } while (0)

static uint8_t journal[4096];
static uint32_t now, flash_writes, boots;
static bool heater, light, healthy;
static uint8_t fan_percent;
static uint16_t adc_value;
static sensor_sample_t sample;
static uint8_t command_frame[SH01R_CMD_LEN];
static sh01r_status_t seen;
static uint8_t sent_seq;
static unsigned reboots;
static bool locked; /* the bootloader's lockout in the mailbox */

uint32_t hal_millis(void) { return now; }
uint32_t hal_boot_entropy(void) { return ++boots; }
uint32_t flash_hal_read(uint32_t address) {
    uint32_t value;
    memcpy(&value, journal + address - 0x7000u, 4u);
    return value;
}
bool flash_hal_write(uint32_t address, uint32_t value) {
    ++flash_writes;
    memcpy(journal + address - 0x7000u, &value, 4u);
    return true;
}
bool flash_hal_erase(uint32_t address) {
    memset(journal + address - 0x7000u, 255, 512u);
    return true;
}
void hal_heater(bool on) { heater = on; }
void hal_enter_bootloader(void) {
    /* Only once the ESP32 has been sent the OK for this very command. */
    CHECK(seen.ack_seq == sent_seq && seen.ack_result == SH01R_RES_OK);
    ++reboots;
}
bool hal_update_locked(void) { return locked; }
void hal_fan_percent(uint8_t percent) { fan_percent = percent; }
void hal_click(void) {}
void hal_error_signal(void) {}
void hal_sound_stop(void) {}
void hal_led(unsigned key, bool on) { (void)key, (void)on; }
bool hal_key(unsigned key) { (void)key; return false; }
bool hal_adc(uint16_t *out) {
    *out = adc_value;
    return true;
}
bool sensor_ok(uint32_t t) { (void)t; return healthy; }
const sensor_sample_t *sensor_get(void) { return &sample; }
sensor_source_t sensor_source(void) { return SENSOR_SHT4X; }
bool sensor_overheated(uint32_t t) {
    (void)t;
    return sample.temperature_x10 >= SH01_CHAMBER_FAULT_X10;
}
bool sensor_primary_fault(uint32_t t) { (void)t; return false; }
bool sensor_bus_idle(void) { return true; }
void lcd_enable(bool on) { light = on; }
void lcd_temperature_humidity(int16_t t, uint16_t h, bool w) { (void)t, (void)h, (void)w; }
void lcd_missing(void) {}
void lcd_set_temperature(uint8_t t) { (void)t; }
void lcd_time(uint32_t s, bool set, bool w) { (void)s, (void)set, (void)w; }
void lcd_error(uint8_t e) { (void)e; }
void lcd_fan_percent(uint8_t p) { (void)p; }
void lcd_text(const char *name) { (void)name; }
void bus_stretch_budget(unsigned polls) { (void)polls; }
void bus_recover(void) {}
bus_error_t bus_last_error(void) { return BUS_OK; }
bool bus_write(uint8_t address, const uint8_t *data, size_t length) {
    CHECK(address == SH01R_I2C_ADDR && length == SH01R_STATUS_LEN);
    CHECK(sh01r_status_unpack(data, &seen));
    return true;
}
bool bus_read(uint8_t address, uint8_t *data, size_t length) {
    CHECK(address == SH01R_I2C_ADDR && length == SH01R_CMD_LEN);
    memcpy(data, command_frame, length);
    return true;
}

static void tick(uint32_t ms) {
    now += ms;
    controller_task(now);
    CHECK(!heater || (healthy && sample.temperature_x10 < SH01_CHAMBER_FAULT_X10));
}
static void exchange(void) {
    now += SH01R_POLL_MS;
    remote_task(now);
    controller_task(now);
}
static sh01r_result_t send(uint8_t seq, uint8_t op, uint8_t temp, uint16_t minutes, uint8_t fan) {
    const sh01r_cmd_t cmd = {seq, op, temp, minutes, fan, seen.boot_id};
    sh01r_cmd_pack(&cmd, command_frame);
    sent_seq = seq;
    exchange(); /* executes */
    exchange(); /* reports; the same seq must not run again */
    CHECK(seen.ack_seq == seq);
    return (sh01r_result_t)seen.ack_result;
}
static void boot(void) {
    now += 100u;
    controller_init(now);
    remote_init(now);
    tick(1u);
}
static void reboot(void) {
    boot();
    memset(command_frame, 0xFF, sizeof command_frame);
    exchange(); /* learns the new boot id */
}
typedef enum { OFF, STANDBY, DRYING, FAULTED, HOT, HOT_PLATE, NO_SENSOR, LOCKED } setup_t;
static void prepare(setup_t setup) {
    memset(journal, 255, sizeof journal);
    healthy = true;
    locked = setup == LOCKED;
    adc_value = 20480u;
    sample = (sensor_sample_t){.temperature_x10 = 270, .humidity_x10 = 450u};
    reboot();
    if (setup == OFF)
        CHECK(send(200u, SH01R_OP_STOP, 0u, 0u, 0u) == SH01R_RES_OK);
    if (setup == DRYING || setup == FAULTED)
        CHECK(send(201u, SH01R_OP_START, 50u, 360u, 60u) == SH01R_RES_OK);
    if (setup == FAULTED) {
        sample.temperature_x10 = 730;
        tick(250u);
        CHECK(controller_get()->mode == MODE_FAULT);
        sample.temperature_x10 = 270; /* Condition gone, latch remains. */
    }
    if (setup == HOT)
        sample.temperature_x10 = 730;
    if (setup == HOT_PLATE)
        adc_value = 50u; /* NTC out of range */
    if (setup == NO_SENSOR)
        healthy = false;
    tick(300u);
}

/* A command runs only if it echoes this boot's id. */
static void handshake(void) {
    prepare(STANDBY);
    const uint16_t before = seen.boot_id;
    boot();
    /* Still offered from before the reboot, for as long as the ESP32 misses the
     * new status frames (e.g. the first is corrupted on the wire). */
    sh01r_cmd_t cmd = {3u, SH01R_OP_START, 50u, 60u, 50u, before};
    sh01r_cmd_pack(&cmd, command_frame);
    for (unsigned i = 0u; i < 3u; ++i) {
        exchange();
        CHECK(seen.ack_result == SH01R_RES_NONE && controller_get()->mode != MODE_DRY && !heater);
    }
    CHECK(seen.boot_id != 0u && seen.boot_id != before);
    const uint16_t wrong[] = {0u, (uint16_t)(seen.boot_id ^ 1u)};
    for (row = 0u; row < sizeof wrong / sizeof wrong[0]; ++row) {
        cmd.boot_echo = wrong[row];
        sh01r_cmd_pack(&cmd, command_frame);
        exchange();
        exchange();
        CHECK(seen.ack_result == SH01R_RES_NONE && !heater);
    }
    cmd.boot_echo = seen.boot_id;
    sh01r_cmd_pack(&cmd, command_frame);
    exchange();
    CHECK(controller_get()->mode == MODE_DRY);
}

int main(void) {
    handshake();
    static const struct {
        setup_t setup;
        uint8_t op, temp;
        uint16_t minutes;
        uint8_t fan;
        sh01r_result_t result;
        sh01r_state_t state;
        uint8_t target, fan_after;
        uint16_t remaining, total;
    } rows[] = {
#define IDLE(s) s, 40u, 100u, 360u, 360u /* panel defaults */
#define RUN 50u, 60u, 360u, 360u         /* untouched running cycle */
        {STANDBY, SH01R_OP_START, 70u, 60u, 10u, SH01R_RES_OK, SH01R_STATE_DRYING, 70u, 10u, 60u, 60u},
        {OFF, SH01R_OP_START, 40u, 5760u, 100u, SH01R_RES_OK, SH01R_STATE_DRYING, 40u, 100u, 5760u, 5760u},
        {DRYING, SH01R_OP_START, 45u, 120u, 30u, SH01R_RES_OK, SH01R_STATE_DRYING, 45u, 30u, 120u, 120u},
        {STANDBY, SH01R_OP_START, 39u, 60u, 50u, SH01R_RES_BAD_RANGE, IDLE(SH01R_STATE_STANDBY)},
        {STANDBY, SH01R_OP_START, 75u, 60u, 50u, SH01R_RES_BAD_RANGE, IDLE(SH01R_STATE_STANDBY)},
        {STANDBY, SH01R_OP_START, 52u, 60u, 50u, SH01R_RES_BAD_RANGE, IDLE(SH01R_STATE_STANDBY)},
        {STANDBY, SH01R_OP_START, 50u, 90u, 50u, SH01R_RES_BAD_RANGE, IDLE(SH01R_STATE_STANDBY)},
        {STANDBY, SH01R_OP_START, 50u, 420u, 50u, SH01R_RES_BAD_RANGE, IDLE(SH01R_STATE_STANDBY)},
        {STANDBY, SH01R_OP_START, 50u, 0u, 50u, SH01R_RES_BAD_RANGE, IDLE(SH01R_STATE_STANDBY)},
        {STANDBY, SH01R_OP_START, 50u, 60u, 0u, SH01R_RES_BAD_RANGE, IDLE(SH01R_STATE_STANDBY)},
        {STANDBY, SH01R_OP_START, 50u, 60u, 55u, SH01R_RES_BAD_RANGE, IDLE(SH01R_STATE_STANDBY)},
        {OFF, SH01R_OP_START, 50u, 60u, 110u, SH01R_RES_BAD_RANGE, IDLE(SH01R_STATE_OFF)},
        {HOT, SH01R_OP_START, 50u, 60u, 50u, SH01R_RES_FAULT, IDLE(SH01R_STATE_STANDBY)},
        {HOT_PLATE, SH01R_OP_START, 50u, 60u, 50u, SH01R_RES_FAULT, IDLE(SH01R_STATE_STANDBY)},
        {NO_SENSOR, SH01R_OP_START, 50u, 60u, 50u, SH01R_RES_FAULT, IDLE(SH01R_STATE_STANDBY)},
        {FAULTED, SH01R_OP_START, 50u, 60u, 50u, SH01R_RES_FAULT, SH01R_STATE_FAULT, RUN},
        {FAULTED, SH01R_OP_STOP, 0u, 0u, 0u, SH01R_RES_FAULT, SH01R_STATE_FAULT, RUN},
        {FAULTED, SH01R_OP_SET_TEMP, 50u, 0u, 0u, SH01R_RES_FAULT, SH01R_STATE_FAULT, RUN},
        {DRYING, SH01R_OP_STOP, 0u, 0u, 0u, SH01R_RES_OK, SH01R_STATE_OFF, 40u, 60u, 360u, 360u},
        {OFF, SH01R_OP_STOP, 0u, 0u, 0u, SH01R_RES_OK, IDLE(SH01R_STATE_OFF)},
        {STANDBY, SH01R_OP_SET_TEMP, 50u, 0u, 0u, SH01R_RES_BAD_STATE, IDLE(SH01R_STATE_STANDBY)},
        {OFF, SH01R_OP_SET_FAN, 0u, 0u, 50u, SH01R_RES_BAD_STATE, IDLE(SH01R_STATE_OFF)},
        {STANDBY, SH01R_OP_SET_REMAINING, 0u, 30u, 0u, SH01R_RES_BAD_STATE, IDLE(SH01R_STATE_STANDBY)},
        {DRYING, SH01R_OP_SET_TEMP, 65u, 0u, 0u, SH01R_RES_OK, SH01R_STATE_DRYING, 65u, 60u, 360u, 360u},
        {DRYING, SH01R_OP_SET_TEMP, 66u, 0u, 0u, SH01R_RES_BAD_RANGE, SH01R_STATE_DRYING, RUN},
        {DRYING, SH01R_OP_SET_FAN, 0u, 0u, 90u, SH01R_RES_OK, SH01R_STATE_DRYING, 50u, 90u, 360u, 360u},
        {DRYING, SH01R_OP_SET_FAN, 0u, 0u, 5u, SH01R_RES_BAD_RANGE, SH01R_STATE_DRYING, RUN},
        {DRYING, SH01R_OP_SET_REMAINING, 0u, 37u, 0u, SH01R_RES_OK, SH01R_STATE_DRYING, 50u, 60u, 37u, 360u},
        {DRYING, SH01R_OP_SET_REMAINING, 0u, 421u, 0u, SH01R_RES_OK, SH01R_STATE_DRYING, 50u, 60u, 421u, 480u},
        {DRYING, SH01R_OP_SET_REMAINING, 0u, 5760u, 0u, SH01R_RES_OK, SH01R_STATE_DRYING, 50u, 60u, 5760u, 5760u},
        {DRYING, SH01R_OP_SET_REMAINING, 0u, 0u, 0u, SH01R_RES_BAD_RANGE, SH01R_STATE_DRYING, RUN},
        {DRYING, SH01R_OP_SET_REMAINING, 0u, 5761u, 0u, SH01R_RES_BAD_RANGE, SH01R_STATE_DRYING, RUN},
        {DRYING, 7u, 50u, 60u, 50u, SH01R_RES_BAD_OP, SH01R_STATE_DRYING, RUN},
        {DRYING, SH01R_OP_ENTER_UPDATE, 0u, 0u, 0u, SH01R_RES_BAD_STATE, SH01R_STATE_DRYING, RUN},
        {STANDBY, SH01R_OP_ENTER_UPDATE, 0u, 0u, 0u, SH01R_RES_OK, IDLE(SH01R_STATE_STANDBY)},
        {OFF, SH01R_OP_ENTER_UPDATE, 0u, 0u, 0u, SH01R_RES_OK, IDLE(SH01R_STATE_OFF)},
        {FAULTED, SH01R_OP_ENTER_UPDATE, 0u, 0u, 0u, SH01R_RES_FAULT, SH01R_STATE_FAULT, RUN},
        {LOCKED, SH01R_OP_ENTER_UPDATE, 0u, 0u, 0u, SH01R_RES_LOCKED, IDLE(SH01R_STATE_STANDBY)},
    };
    for (row = 0u; row < sizeof rows / sizeof rows[0]; ++row) {
        prepare(rows[row].setup);
        uint32_t writes = flash_writes;
        reboots = 0u;
        CHECK(send(1u, rows[row].op, rows[row].temp, rows[row].minutes, rows[row].fan) ==
              rows[row].result);
        /* Edits leave persistence to the periodic checkpoint. */
        if (rows[row].op >= SH01R_OP_SET_TEMP)
            CHECK(flash_writes == writes);
        CHECK(seen.state == rows[row].state);
        CHECK(seen.target_c == rows[row].target && seen.fan_pct == rows[row].fan_after);
        CHECK(seen.remaining_min == rows[row].remaining && seen.total_min == rows[row].total);
        CHECK(heater == (rows[row].state == SH01R_STATE_DRYING));
        CHECK(light == (rows[row].state != SH01R_STATE_OFF));
        CHECK(seen.fw_major == 1u && seen.fw_minor == 1u && seen.profile == 0xFFu);
        CHECK(reboots == (rows[row].op == SH01R_OP_ENTER_UPDATE && rows[row].result == SH01R_RES_OK));
    }

    /* A new seq is required; NOP and damaged frames do nothing. */
    prepare(STANDBY);
    CHECK(send(7u, SH01R_OP_START, 50u, 60u, 50u) == SH01R_RES_OK);
    tick(30000u);
    exchange();
    CHECK(seen.remaining_min == 60u && controller_get()->remaining_s < 3600u - 29u);
    CHECK(send(7u, SH01R_OP_STOP, 0u, 0u, 0u) == SH01R_RES_OK && seen.state == SH01R_STATE_DRYING);
    const sh01r_cmd_t stop = {8u, SH01R_OP_STOP, 0u, 0u, 0u, seen.boot_id};
    sh01r_cmd_pack(&stop, command_frame);
    command_frame[SH01R_CMD_LEN - 1u] ^= 1u;
    exchange();
    exchange();
    CHECK(seen.ack_seq == 7u && seen.state == SH01R_STATE_DRYING);

    /* A STOP arriving with a fresh overheat reading latches the fault instead of
     * swallowing it, so a later remote START can't resume unacknowledged. */
    prepare(DRYING);
    sample.temperature_x10 = 730;
    CHECK(send(5u, SH01R_OP_STOP, 0u, 0u, 0u) == SH01R_RES_FAULT);
    CHECK(seen.state == SH01R_STATE_FAULT && !heater);
    sample.temperature_x10 = 270;
    tick(300u);
    CHECK(send(6u, SH01R_OP_START, 50u, 60u, 50u) == SH01R_RES_FAULT && !heater);

    /* An edit reaches Flash with the next checkpoint, not before. */
    static const struct {
        uint32_t wait;
        uint8_t target;
    } cuts[] = {{1000u, 50u}, {SH01_CHECKPOINT_MS, 65u}};
    for (row = 0u; row < sizeof cuts / sizeof cuts[0]; ++row) {
        prepare(DRYING);
        CHECK(send(1u, SH01R_OP_SET_TEMP, 65u, 0u, 0u) == SH01R_RES_OK);
        tick(cuts[row].wait);
        reboot();
        exchange();
        CHECK(seen.state == SH01R_STATE_DRYING && seen.target_c == cuts[row].target);
    }

    /* A remote cycle persists and resumes exactly like a panel cycle. */
    prepare(STANDBY);
    CHECK(send(7u, SH01R_OP_START, 50u, 60u, 50u) == SH01R_RES_OK);
    reboot();
    exchange();
    CHECK(seen.state == SH01R_STATE_DRYING && (seen.flags & SH01R_FLAG_RESUMED));
    CHECK(seen.target_c == 50u && seen.fan_pct == 50u && seen.ack_result == SH01R_RES_NONE);

    /* Remote edits must not release the NTC plate hysteresis. */
    adc_value = 1418u;
    tick(300u);
    adc_value = 1500u;
    tick(300u);
    CHECK(!heater);
    CHECK(send(9u, SH01R_OP_SET_TEMP, 70u, 0u, 0u) == SH01R_RES_OK && !heater);
    CHECK(send(10u, SH01R_OP_START, 70u, 60u, 50u) == SH01R_RES_OK && !heater);
    /* ...nor can a stop/start cycle skip the cool-down to the re-enable level. */
    CHECK(send(11u, SH01R_OP_STOP, 0u, 0u, 0u) == SH01R_RES_OK);
    CHECK(send(12u, SH01R_OP_START, 70u, 60u, 50u) == SH01R_RES_OK && !heater);

    /* Edits every second must not stop the countdown. */
    adc_value = 20480u;
    tick(300u);
    uint32_t before = controller_get()->remaining_s;
    for (uint8_t i = 0u; i < 20u; ++i) {
        const sh01r_cmd_t edit = {(uint8_t)(20u + i), SH01R_OP_SET_FAN, 0u, 0u,
                                  i & 1u ? 50u : 60u, seen.boot_id};
        sh01r_cmd_pack(&edit, command_frame);
        exchange();
    }
    CHECK(before - controller_get()->remaining_s >= 19u);

    tick(3600000u);
    exchange();
    CHECK(seen.state == SH01R_STATE_FINISHED && seen.remaining_min == 0u && !heater);
    CHECK(seen.error_code == 0u && seen.chamber_c_x10 == 270 && seen.ntc_adc_x10 == 20480u);
    printf("remote: command validation and dispatch passed (%u checks)\n", checks);
    return 0;
}
