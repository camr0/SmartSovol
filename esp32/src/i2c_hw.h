// The few I2C0 register accesses Wire doesn't offer. In a C file because
// hal/i2c_ll.h doesn't compile as C++.
#pragma once

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

// C3/S3 only; the classic ESP32 has no slave clock stretching.
void i2c_hw_disable_stretch(void);
void i2c_hw_tx_reset(void);
bool i2c_hw_tx_empty(void);
bool i2c_hw_bus_busy(void);

#ifdef __cplusplus
}
#endif
