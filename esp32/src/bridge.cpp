// I2C slave at 0x2C.
//
// How the slave API of Arduino-ESP32 2.0.17 (platform espressif32 6.12.0)
// behaves. Paths are inside framework-arduinoespressif32.
//
//  * cores/esp32/esp32-hal-i2c-slave.c, i2cSlaveWrite(): puts bytes straight
//    into the 32-byte hardware TX FIFO (the rest into a queue), so data written
//    before a read goes out with no CPU involvement. On the classic ESP32 it
//    resets a non-empty FIFO first; on C3/S3 it does NOT, it appends. We reset
//    the FIFO ourselves before every write.
//  * Same file, i2c_slave_isr_handler(): on C3/S3 the FIFO is flushed at the
//    STOP of every read, so a preload is good for one read. On the classic
//    ESP32 the read just consumes it.
//  * Wire's onRequest (libraries/Wire/src/Wire.cpp, onRequestService) fires
//    after the read on the classic ESP32, but during the read, with SCL
//    stretched, on C3/S3. We don't use it.
//  * onReceive runs in the core's own task (priority 20) after the STOP of a
//    master write; the whole frame arrives in one call.
//  * i2cSlaveInit() enables SCL stretching on C3/S3: every master read is held
//    until that task gets to run. We turn it off after begin(), so the ESP32
//    never holds SCL and a read never waits for software.
//  * i2c_slave_gpio_mode() enables the internal pull-ups. We disable them; the
//    dryer board has 10k.
//  * Wire.begin() fails if SDA or SCL is low, and pulses SCL to "recover" the
//    bus. We wait for an idle bus first so it can't disturb the dryer's sensor
//    traffic.
//
// The HC32 reads the command immediately after writing its status, too soon to
// prepare anything in between. So the frame is (re)loaded well after each
// exchange, for the next one. An acked command is therefore read once more,
// which the dryer ignores (same seq).
#include "bridge.h"

#include <Arduino.h>
#include <Wire.h>
#include <driver/gpio.h>
#include <soc/soc_caps.h>

#include "i2c_hw.h"
namespace bridge {
namespace {

constexpr uint32_t kSettleMs = 20;  // after a status frame: the read is over
constexpr TickType_t kTaskPeriod = pdMS_TO_TICKS(10);

DryerLink link_;
SemaphoreHandle_t mutex_;
volatile uint32_t lastWriteMs_;
volatile bool reload_ = true;

struct Lock {
    Lock() { xSemaphoreTake(mutex_, portMAX_DELAY); }
    ~Lock() { xSemaphoreGive(mutex_); }
};

void onReceive(int) {
    uint8_t buf[SH01R_STATUS_LEN];
    size_t len = 0;
    while (Wire.available()) {
        const uint8_t b = Wire.read();
        if (len < sizeof buf)
            buf[len] = b;
        ++len;
    }
    Lock lock;
    // Read the clock under the lock: a time older than a command's sentMs
    // would wrap around and expire it at once.
    const uint32_t now = millis();
    link_.receive(buf, len, now);
    lastWriteMs_ = now;
    reload_ = true;
}

bool busIdle() { return digitalRead(PIN_SDA) && digitalRead(PIN_SCL); }

bool startSlave() {
    pinMode(PIN_SDA, INPUT);
    pinMode(PIN_SCL, INPUT);
    for (int i = 0; i < 100; ++i) {  // idle for 10 ms straight
        if (!busIdle())
            return false;
        delayMicroseconds(100);
    }
    Wire.onReceive(onReceive);
    if (!Wire.begin(static_cast<uint8_t>(SH01R_I2C_ADDR), PIN_SDA, PIN_SCL, 100000u))
        return false;
    gpio_pullup_dis(static_cast<gpio_num_t>(PIN_SDA));
    gpio_pullup_dis(static_cast<gpio_num_t>(PIN_SCL));
    i2c_hw_disable_stretch();
    return true;
}

// Replaces whatever is in the TX FIFO with the current command frame. The whole
// frame (10 bytes) goes straight into the 32-byte hardware FIFO, none into the
// core's overflow queue.
static_assert(SH01R_CMD_LEN <= SOC_I2C_FIFO_LEN, "command must fit the TX FIFO");
void preload() {
    static uint8_t loaded[SH01R_CMD_LEN];
    uint8_t frame[SH01R_CMD_LEN];
    {
        Lock lock;
        link_.tick(millis());
        link_.commandFrame(frame);
    }
    const bool empty = i2c_hw_tx_empty();
    if (!reload_ && !empty && memcmp(frame, loaded, sizeof frame) == 0)
        return;
    // Don't touch the FIFO while a transfer may be using it.
    if (millis() - lastWriteMs_ < kSettleMs || i2c_hw_bus_busy())
        return;
    reload_ = false;
    i2c_hw_tx_reset();
    Wire.slaveWrite(frame, sizeof frame);
    memcpy(loaded, frame, sizeof frame);
}

void task(void *) {
    while (!startSlave()) {
        log_w("I2C bus not idle or slave init failed, retrying");
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
    for (;;) {
        preload();
        vTaskDelay(kTaskPeriod);
    }
}

}  // namespace

void begin() {
    mutex_ = xSemaphoreCreateMutex();
    xTaskCreate(task, "link", 4096, nullptr, 5, nullptr);
}

Outcome submit(uint8_t op, uint8_t temp_c, uint16_t minutes, uint8_t fan_pct) {
    Lock lock;
    return link_.submit(op, temp_c, minutes, fan_pct, millis());
}

Snapshot snapshot() {
    Lock lock;
    const uint32_t now = millis();
    link_.tick(now);
    return {link_.online(now),
            link_.hasStatus(),
            link_.status(),
            link_.last(),
            now - link_.lastRxMs(),
            link_.framesOk(),
            link_.framesBad(),
            link_.dryerReboots()};
}

}  // namespace bridge
