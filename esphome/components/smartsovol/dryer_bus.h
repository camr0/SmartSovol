// The I2C slave at SH01R_I2C_ADDR, port 0. All calls are from the link task.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "driver/i2c_slave.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

#include "sh01_remote.h"

namespace esphome::smartsovol {

struct RxFrame {
    size_t len;  // as received; only the first SH01R_STATUS_LEN bytes are kept
    uint8_t data[SH01R_STATUS_LEN];
};

class DryerBus {
public:
    // False if the bus isn't idle or the driver fails; try again later.
    bool begin(int sda, int scl);
    // Waits for the dryer to finish a write.
    bool receive(RxFrame &frame, TickType_t wait);
    // Replaces whatever is in the TX FIFO, for the next read. False, and the
    // FIFO untouched, if the bus is busy.
    bool preload(const uint8_t (&command)[SH01R_CMD_LEN]);
    bool txEmpty() const;
    // millis() at the end of the latest write.
    uint32_t lastRxMs() const { return lastRxMs_; }

private:
    static bool onReceive(i2c_slave_dev_handle_t dev, const i2c_slave_rx_done_event_data_t *event, void *arg);

    i2c_slave_dev_handle_t dev_{nullptr};
    QueueHandle_t queue_{nullptr};
    volatile uint32_t lastRxMs_{0};
    portMUX_TYPE txMux_ = portMUX_INITIALIZER_UNLOCKED;
};

}  // namespace esphome::smartsovol
