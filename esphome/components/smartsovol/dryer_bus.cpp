// I2C slave on the ESP-IDF 6.1.1 slave driver (driver/i2c_slave.h), with a few
// registers set afterwards through hal/i2c_ll.h. Paths are inside the framework's
// components/ directory.
//
// Why this driver: the only other slave driver in IDF 6.1.1 is the legacy
// driver/i2c.h, which its own header marks END-OF-LIFE since IDF 6.0. This one
// allocates the interrupt, sets the pins and carries Espressif's C3/S3 slave
// workaround (auto_start), so we don't own an ISR. How it behaves:
//
//  * esp_driver_i2c/i2c_common.c, s_hp_i2c_pins_config(): open drain, pull-ups
//    only if enable_internal_pullup. We leave it off; the dryer board has 10k.
//    It does not pulse SCL to "recover" the bus. We still wait for an idle bus
//    first, so we never attach to the middle of the dryer's sensor traffic.
//  * i2c_slave.c, i2c_new_slave_device(): turns SCL stretching ON. On a master
//    read the ISR then holds SCL until the application calls i2c_slave_write().
//    We turn it off, so the ESP32 never holds SCL and a read never waits for
//    software. The address is live in between, so we raise our priority to keep
//    other tasks out. The scheduler can't be suspended instead: the driver takes
//    a lock that may block.
//  * Same file, i2c_slave_isr_handler(): the receive callback runs in the ISR at
//    the STOP of a master write, with the whole frame. With the RX watermark at
//    its default of half the FIFO, a late ISR can see watermark and STOP at once
//    and drain the FIFO twice with a stale count, corrupting the frame. A
//    status frame (26 bytes) fits the 32-byte FIFO, so we raise the watermark
//    above it.
//  * Same file, i2c_slave_write(): not used. A reset followed by that call can't
//    be made one step (it takes a mutex), so preload() resets and fills the TX
//    FIFO itself through hal/i2c_ll.h. The driver's TX ring buffer then stays
//    empty and its TX interrupt, which only that call enables, stays off.
//
// The HC32 reads the command immediately after writing its status, too soon to
// prepare anything in between. So the frame is (re)loaded well after each
// exchange, for the next one (see SmartSovol::linkTask). An acked command is
// therefore read once more, which the dryer ignores (same seq).
#include "dryer_bus.h"

#include <string.h>

#include "driver/gpio.h"
#include "esp_rom_sys.h"
#include "freertos/task.h"
#include "hal/i2c_ll.h"

#include "esphome/core/hal.h"

namespace esphome::smartsovol {

static_assert(SH01R_STATUS_LEN < I2C_LL_GET(FIFO_LEN), "status must fit the RX FIFO");
static_assert(SH01R_CMD_LEN < I2C_LL_GET(FIFO_LEN), "command must fit the TX FIFO");

static i2c_dev_t *hw() { return I2C_LL_GET_HW(0); }

bool IRAM_ATTR DryerBus::onReceive(i2c_slave_dev_handle_t, const i2c_slave_rx_done_event_data_t *event, void *arg) {
    auto *self = static_cast<DryerBus *>(arg);
    RxFrame frame{};
    frame.len = event->length;
    memcpy(frame.data, event->buffer, frame.len < sizeof frame.data ? frame.len : sizeof frame.data);
    self->lastRxMs_ = millis();
    BaseType_t woken = pdFALSE;
    xQueueOverwriteFromISR(self->queue_, &frame, &woken);
    return woken == pdTRUE;
}

bool DryerBus::begin(int sda, int scl) {
    if (queue_ == nullptr)
        queue_ = xQueueCreate(1, sizeof(RxFrame));

    gpio_config_t io{};
    io.pin_bit_mask = (1ULL << sda) | (1ULL << scl);
    io.mode = GPIO_MODE_INPUT;
    gpio_config(&io);
    for (int i = 0; i < 100; ++i) {  // idle for 10 ms straight
        if (!gpio_get_level(static_cast<gpio_num_t>(sda)) || !gpio_get_level(static_cast<gpio_num_t>(scl)))
            return false;
        esp_rom_delay_us(100);
    }

    i2c_slave_config_t config{};
    config.i2c_port = I2C_NUM_0;
    config.sda_io_num = static_cast<gpio_num_t>(sda);
    config.scl_io_num = static_cast<gpio_num_t>(scl);
    config.clk_source = I2C_CLK_SRC_DEFAULT;
    config.send_buf_depth = 64;
    config.receive_buf_depth = 64;
    config.slave_addr = SH01R_I2C_ADDR;
    config.addr_bit_len = I2C_ADDR_BIT_LEN_7;
    config.flags.enable_internal_pullup = 0;
    const UBaseType_t priority = uxTaskPriorityGet(nullptr);
    vTaskPrioritySet(nullptr, configMAX_PRIORITIES - 1);
    const bool created = i2c_new_slave_device(&config, &dev_) == ESP_OK;
    if (created) {
#if !CONFIG_IDF_TARGET_ESP32  // the classic ESP32 has no slave clock stretching
        i2c_ll_slave_enable_scl_stretch(hw(), false);
        i2c_ll_slave_clear_stretch(hw());
#endif
        i2c_ll_set_rxfifo_full_thr(hw(), I2C_LL_GET(FIFO_LEN) - 1);
        i2c_ll_update(hw());
    }
    vTaskPrioritySet(nullptr, priority);
    if (!created)
        return false;

    i2c_slave_event_callbacks_t callbacks{};
    callbacks.on_receive = DryerBus::onReceive;
    ESP_ERROR_CHECK(i2c_slave_register_event_callbacks(dev_, &callbacks, this));
    return true;
}

bool DryerBus::receive(RxFrame &frame, TickType_t wait) { return xQueueReceive(queue_, &frame, wait) == pdTRUE; }

bool DryerBus::preload(const uint8_t (&command)[SH01R_CMD_LEN]) {
    // The critical section keeps this task from being preempted between the check
    // and the last byte. It can't hold off the master: linkTask's timing does.
    portENTER_CRITICAL(&txMux_);
    const bool idle = !i2c_ll_is_bus_busy(hw());
    if (idle) {
        i2c_ll_txfifo_rst(hw());
        i2c_ll_write_txfifo(hw(), command, sizeof command);
    }
    portEXIT_CRITICAL(&txMux_);
    return idle;
}

bool DryerBus::txEmpty() const {
    uint32_t space = 0;
    i2c_ll_get_txfifo_len(hw(), &space);
    return space == I2C_LL_GET(FIFO_LEN);
}

}  // namespace esphome::smartsovol
