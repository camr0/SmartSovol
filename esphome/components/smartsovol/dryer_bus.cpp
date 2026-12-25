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
//  * i2c_slave.c, i2c_new_slave_device(): turns SCL stretching ON. When the
//    dryer addresses us for a read, the slave holds SCL and the ISR calls
//    on_request. We load the frame there and release SCL, so the dryer
//    always reads the current one. A sendOnce() frame goes out at the next
//    read instead and is then dropped; the R/W bit tells reads from writes. (Loading it ahead of time does not work
//    on the C3: bytes left in the TX FIFO were found partly drained before
//    the next read, shifting the frame.) The dryer's master waits up to about
//    1 ms per clock edge. releaseStuckClock() ensures we never hold SCL longer,
//    because the chamber sensors share the bus.
//  * Same file, i2c_slave_isr_handler(): the receive callback runs in the ISR at
//    the STOP of a master write, with the whole frame. With the RX watermark at
//    its default of half the FIFO, a late ISR can see watermark and STOP at once
//    and drain the FIFO twice with a stale count, corrupting the frame. A
//    status frame (26 bytes) fits the 32-byte FIFO, so we raise the watermark
//    above it.
//  * Same file, i2c_slave_write(): not used. It takes a mutex, so it can't run
//    in the ISR. onRequest() fills the TX FIFO through hal/i2c_ll.h instead,
//    and the driver's TX ring buffer stays empty.
#include "dryer_bus.h"

#include <string.h>

#include "driver/gpio.h"
#include "esp_rom_sys.h"
#include "freertos/task.h"
#include "hal/i2c_ll.h"
#include "soc/soc_caps.h"

#include "esphome/core/hal.h"

namespace esphome::smartsovol {

static_assert(SH01R_STATUS_LEN < I2C_LL_GET(FIFO_LEN), "status must fit the RX FIFO");
static_assert(TxFrame::kMax <= I2C_LL_GET(FIFO_LEN), "every frame must fit the TX FIFO");
// on_request at address match needs a slave that stretches (C3, S3, ...).
static_assert(SOC_I2C_SLAVE_CAN_GET_STRETCH_CAUSE, "the classic ESP32 is not supported");

static i2c_dev_t *hw() { return I2C_LL_GET_HW(0); }

bool IRAM_ATTR DryerBus::onReceive(i2c_slave_dev_handle_t, const i2c_slave_rx_done_event_data_t *event, void *arg) {
    auto *self = static_cast<DryerBus *>(arg);
    RxFrame frame{};
    frame.len = event->length;
    memcpy(frame.data, event->buffer, frame.len < sizeof frame.data ? frame.len : sizeof frame.data);
    BaseType_t woken = pdFALSE;
    xQueueOverwriteFromISR(self->queue_, &frame, &woken);
    return woken == pdTRUE;
}

// Runs in the ISR on every address match, the slave holding SCL. Also on a
// write's address match: loading the FIFO then is harmless, but it must not
// use up a sendOnce() frame.
bool IRAM_ATTR DryerBus::onRequest(i2c_slave_dev_handle_t, const i2c_slave_request_event_data_t *, void *arg) {
    auto *self = static_cast<DryerBus *>(arg);
    const bool read = i2c_ll_slave_get_read_write_status(hw()) == I2C_SLAVE_READ_BY_MASTER;
    portENTER_CRITICAL_ISR(&self->frameMux_);
    TxFrame &frame = read && self->once_.len != 0 ? self->once_ : self->frame_;
    i2c_ll_txfifo_rst(hw());
    i2c_ll_write_txfifo(hw(), frame.data, frame.len);
    if (read)
        self->once_.len = 0;
    portEXIT_CRITICAL_ISR(&self->frameMux_);
    i2c_ll_slave_clear_stretch(hw());
    return false;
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
    // Until on_request is registered, a read would be stretched with nobody to
    // release it, so register both callbacks before other tasks can run. (The
    // stuck-clock check in the link task is the backstop.)
    const UBaseType_t priority = uxTaskPriorityGet(nullptr);
    vTaskPrioritySet(nullptr, configMAX_PRIORITIES - 1);
    bool created = i2c_new_slave_device(&config, &dev_) == ESP_OK;
    if (created) {
        i2c_ll_set_rxfifo_full_thr(hw(), I2C_LL_GET(FIFO_LEN) - 1);
        i2c_ll_update(hw());
        i2c_slave_event_callbacks_t callbacks{};
        callbacks.on_receive = DryerBus::onReceive;
        callbacks.on_request = DryerBus::onRequest;
        created = i2c_slave_register_event_callbacks(dev_, &callbacks, this) == ESP_OK;
    }
    vTaskPrioritySet(nullptr, priority);
    if (!created && dev_ != nullptr) {
        i2c_del_slave_device(dev_);
        dev_ = nullptr;
    }
    scl_ = scl;
    return created;
}

bool DryerBus::receive(RxFrame &frame, TickType_t wait) { return xQueueReceive(queue_, &frame, wait) == pdTRUE; }

void DryerBus::setFrame(const TxFrame &frame) {
    portENTER_CRITICAL(&frameMux_);
    frame_ = frame;
    portEXIT_CRITICAL(&frameMux_);
}

void DryerBus::sendOnce(const TxFrame &frame) {
    portENTER_CRITICAL(&frameMux_);
    once_ = frame;
    portEXIT_CRITICAL(&frameMux_);
}

void DryerBus::releaseStuckClock() {
    // The dryer's own low phases last tens of microseconds. SCL low for a whole
    // millisecond means our stretch was never released.
    const auto scl = static_cast<gpio_num_t>(scl_);
    for (int i = 0; i < 20; ++i) {
        if (gpio_get_level(scl))
            return;
        esp_rom_delay_us(50);
    }
    i2c_ll_slave_clear_stretch(hw());
}

}  // namespace esphome::smartsovol
