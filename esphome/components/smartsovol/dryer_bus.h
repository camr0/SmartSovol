// The I2C slave at SH01R_I2C_ADDR, port 0. All calls are from the link task.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "driver/i2c_slave.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

#include "sh01_boot.h"
#include "sh01_remote.h"

namespace esphome::smartsovol {

struct RxFrame {
    size_t len;  // as received; only the first SH01R_STATUS_LEN bytes are kept
    uint8_t data[SH01R_STATUS_LEN];
};
static_assert(SH01B_STATUS_LEN <= SH01R_STATUS_LEN, "a bootloader status must fit RxFrame");

// A frame for the dryer to read: a command, or a reply to the bootloader.
struct TxFrame {
    static constexpr size_t kMax = SH01B_REPLY_LEN > SH01R_CMD_LEN ? SH01B_REPLY_LEN : SH01R_CMD_LEN;
    size_t len = 0;
    uint8_t data[kMax]{};
};

class DryerBus {
public:
    // False if the bus isn't idle or the driver fails; try again later.
    bool begin(int sda, int scl);
    // Waits for the dryer to finish a write.
    bool receive(RxFrame &frame, TickType_t wait);
    // The frame the dryer gets on every read from now on.
    void setFrame(const TxFrame &frame);
    // A frame the dryer gets on its next read only; later reads get setFrame()'s.
    void sendOnce(const TxFrame &frame);
    // Releases SCL if we have held it for about a millisecond. Call often.
    void releaseStuckClock();

private:
    static bool onReceive(i2c_slave_dev_handle_t dev, const i2c_slave_rx_done_event_data_t *event, void *arg);
    static bool onRequest(i2c_slave_dev_handle_t dev, const i2c_slave_request_event_data_t *event, void *arg);

    i2c_slave_dev_handle_t dev_{nullptr};
    QueueHandle_t queue_{nullptr};
    int scl_{-1};
    TxFrame frame_;  // guarded by frameMux_
    TxFrame once_;   // len 0 = none; guarded by frameMux_
    portMUX_TYPE frameMux_ = portMUX_INITIALIZER_UNLOCKED;
};

}  // namespace esphome::smartsovol
