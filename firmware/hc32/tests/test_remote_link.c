/* The remote link must not disturb the sensors: real sensor.c + remote.c on a
 * fake bus where transfers take time and the slave may be absent. */
#include "config.h"
#include "controller.h"
#include "hal.h"
#include "remote.h"
#include "sensor.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned checks;
#define CHECK(x)                                                                                   \
    do {                                                                                           \
        ++checks;                                                                                  \
        if (!(x)) {                                                                                \
            fprintf(stderr, "FAIL remote_link:%u %s (clock=%lu)\n", __LINE__, #x,                  \
                    (unsigned long)now);                                                           \
            exit(1);                                                                               \
        }                                                                                          \
    } while (0)

static uint32_t now, ready_at, attempts, last_attempt, min_gap, reads, measurements, aht_io;
static unsigned budget;
static bool sht_present, slave_present, sht_pending, aht_pending, stretch_hang;
static bus_error_t error;
static unsigned recoveries;

uint32_t hal_millis(void) { return now; }
uint32_t hal_boot_entropy(void) { return 0u; }
bool hal_adc(uint16_t *out) {
    *out = 20480u;
    return true;
}
bus_error_t bus_last_error(void) { return error; }
void bus_recover(void) { ++recoveries; }
void bus_stretch_budget(unsigned polls) { budget = polls; }
void controller_status(uint32_t t, sh01r_status_t *out) {
    (void)t;
    memset(out, 0, sizeof *out);
}
sh01r_result_t controller_remote(const sh01r_cmd_t *cmd, uint32_t t) {
    (void)cmd, (void)t;
    CHECK(false); /* nothing valid is ever read here */
    return SH01R_RES_BAD_OP;
}
const controller_state_t *controller_get(void) {
    CHECK(false); /* only asked after an ENTER_UPDATE ack */
    return NULL;
}
void hal_enter_bootloader(void) { CHECK(false); }
bool hal_update_locked(void) { return false; }
static uint8_t crc(const uint8_t *p) { return sh01r_crc8(p, 2u); }
bool bus_write(uint8_t address, const uint8_t *data, size_t length) {
    (void)length;
    error = BUS_OK;
    now += 6u;
    if (address == SH01R_I2C_ADDR) {
        CHECK(!sht_pending && !aht_pending); /* never inside a sensor transaction */
        CHECK(budget == SH01_REMOTE_STRETCH_POLLS);
        if (attempts && now - last_attempt < min_gap)
            min_gap = now - last_attempt;
        ++attempts;
        last_attempt = now;
        error = stretch_hang ? BUS_SCL_LOW : slave_present ? BUS_OK : BUS_ADDRESS_NACK;
        return error == BUS_OK;
    }
    CHECK(budget == 0u);
    if (address == 0x38u) {
        ++aht_io;
        aht_pending = data[0] == 0xACu;
        return true;
    }
    if (!sht_present || address != 0x44u) {
        error = BUS_ADDRESS_NACK;
        return false;
    }
    sht_pending = true;
    ready_at = now + (data[0] == 0xFDu ? 10u : 2u);
    measurements += data[0] == 0xFDu;
    return true;
}
bool bus_read(uint8_t address, uint8_t *data, size_t length) {
    error = BUS_OK;
    now += 6u;
    if (address == SH01R_I2C_ADDR) {
        CHECK(slave_present);
        ++reads;
        memset(data, 0xFF, length); /* empty slave FIFO */
        return true;
    }
    memset(data, 0, length);
    if (address == 0x38u) {
        ++aht_io;
        data[0] = 0x08u;
        if (length == 6u) {
            aht_pending = false;
            data[3] = 0x05u; /* about -0 C, 0 %RH: any in-range value */
            data[4] = 0xC0u;
        }
        return true;
    }
    if ((int32_t)(now - 6u - ready_at) < 0) {
        error = BUS_ADDRESS_NACK;
        return false;
    }
    sht_pending = false;
    data[0] = data[3] = 0x66u;
    data[2] = crc(data);
    data[5] = crc(data + 3);
    return true;
}
static uint32_t phase; /* link start relative to the sensor cycle */
static void run(bool with_link, bool primary, bool slave, bool hang) {
    now = 0u;
    attempts = last_attempt = reads = measurements = aht_io = recoveries = 0u;
    min_gap = UINT32_MAX;
    sht_present = primary;
    slave_present = slave;
    stretch_hang = hang;
    sht_pending = aht_pending = false;
    sensor_init(now);
    recoveries = 0u; /* boot recovery is not the link's */
    remote_init(now + phase);
    while (now < 60000u) {
        sensor_task(now);
        if (with_link)
            remote_task(now);
        ++now;
    }
    CHECK(sensor_ok(now) && sensor_source() == (primary ? SENSOR_SHT4X : SENSOR_AHT20));
    CHECK(budget == 0u);
}
int main(void) {
    run(false, true, false, false);
    uint32_t baseline = measurements;

    run(true, true, false, false); /* no ESP32 */
    CHECK(attempts >= 10u && attempts <= 13u && min_gap >= SH01_REMOTE_BACKOFF_MS && !reads);
    CHECK(measurements + 1u >= baseline && !aht_io && !recoveries);
    CHECK(!sensor_primary_fault(now) && !sensor_overheated(now));

    run(true, true, true, false);
    CHECK(attempts >= 50u && reads == attempts && min_gap >= SH01R_POLL_MS);
    CHECK(measurements + 2u >= baseline && !aht_io && !sensor_primary_fault(now));

    run(true, false, true, false); /* reserve AHT20 has its own conversion window */
    CHECK(attempts >= 40u && aht_io > 0u);

    run(true, true, true, true); /* slave holding SCL: recover, back off */
    CHECK(min_gap >= SH01_REMOTE_BACKOFF_MS && recoveries >= attempts && !reads);
    CHECK(!sensor_primary_fault(now));

    /* Drift alone rarely lands on a 10 ms conversion: try every start phase.
     * bus_write() fails the test if the link ever cuts into one. */
    for (phase = 0u; phase < 1100u; phase += 3u) {
        run(true, true, true, false);
        run(true, false, true, false);
    }

    printf("remote link: exclusive slots, absent/hung slave leaves sensors alone (%u checks)\n",
           checks);
    return 0;
}
