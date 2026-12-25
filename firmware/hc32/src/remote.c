#include "remote.h"
#include "config.h"
#include "controller.h"
#include "hal.h"
#include "sensor.h"
/* I2C master side of docs/PROTOCOL.md. Losing the link changes nothing. */
static uint32_t next_at;
static uint8_t frame_seq, ack_seq, ack_result;
static uint16_t boot_id; /* 0 until the first exchange */
static bool update_acked; /* ENTER_UPDATE answered OK; reboot once that ack is sent */

void remote_init(uint32_t now) {
    next_at = now + SH01R_POLL_MS;
    frame_seq = ack_seq = 0u;
    ack_result = SH01R_RES_NONE;
    boot_id = 0u;
    update_acked = false;
}
/* Tells the ESP32 that we rebooted, and it us that a command was made since.
 * Mixed from plate-ADC noise, SysTick phase and the time of the first
 * exchange. Never 0. */
static uint16_t pick_boot_id(void) {
    uint32_t mix = hal_boot_entropy();
    for (unsigned i = 0u; i < 8u; ++i) {
        uint16_t adc = 0u;
        (void)hal_adc(&adc);
        mix = (mix ^ adc) * 16777619u; /* FNV prime */
    }
    mix = (mix ^ hal_millis()) * 16777619u;
    uint16_t id = (uint16_t)(mix ^ (mix >> 16));
    return id ? id : 1u;
}
void remote_task(uint32_t now) {
    sh01r_status_t status;
    sh01r_cmd_t cmd;
    uint8_t out[SH01R_STATUS_LEN], in[SH01R_CMD_LEN];
    if ((int32_t)(now - next_at) < 0 || !sensor_bus_idle())
        return;
    if (!boot_id)
        boot_id = pick_boot_id();
    controller_status(now, &status);
    status.chamber_c_x10 = SH01R_TEMP_UNKNOWN;
    status.humidity_x10 = SH01R_U16_UNKNOWN;
    if (sensor_ok(now)) {
        const sensor_sample_t *s = sensor_get();
        status.chamber_c_x10 = s->temperature_x10;
        status.humidity_x10 = s->humidity_x10;
        status.flags |= sensor_source() == SENSOR_SHT4X ? SH01R_FLAG_SENSOR_SHT4X
                                                        : SH01R_FLAG_SENSOR_AHT20;
    }
    status.boot_id = boot_id;
    status.seq = frame_seq++;
    status.ack_seq = ack_seq;
    status.ack_result = ack_result;
    status.fw_major = SMARTSOVOL_FW_MAJOR;
    status.fw_minor = SMARTSOVOL_FW_MINOR;
    sh01r_status_pack(&status, out);
    /* A slow slave must not hold up the safety loop. */
    bus_stretch_budget(SH01_REMOTE_STRETCH_POLLS);
    bool ok = bus_write(SH01R_I2C_ADDR, out, sizeof out);
    if (ok && update_acked) {
        update_acked = false;
        /* Unless someone started a cycle at the panel since. */
        if (controller_get()->mode != MODE_DRY)
            hal_enter_bootloader();
    }
    ok = ok && bus_read(SH01R_I2C_ADDR, in, sizeof in);
    bus_error_t error = bus_last_error();
    bus_stretch_budget(0u);
    next_at = hal_millis() + (ok ? SH01R_POLL_MS : SH01_REMOTE_BACKOFF_MS);
    if (!ok) {
        /* Free the lines for the sensors if the transfer was cut short. */
        if (error == BUS_SCL_LOW || error == BUS_SDA_LOW)
            bus_recover();
        return;
    }
    /* A command made before the ESP32 saw this boot's id may already have run. */
    if (!sh01r_cmd_unpack(in, &cmd) || cmd.op == SH01R_OP_NOP || cmd.boot_echo != boot_id ||
        (ack_result != SH01R_RES_NONE && cmd.seq == ack_seq))
        return;
    ack_seq = cmd.seq;
    ack_result = (uint8_t)controller_remote(&cmd, hal_millis());
    if (cmd.op == SH01R_OP_ENTER_UPDATE && ack_result == SH01R_RES_OK && hal_update_locked())
        ack_result = SH01R_RES_LOCKED;
    update_acked = cmd.op == SH01R_OP_ENTER_UPDATE && ack_result == SH01R_RES_OK;
}
