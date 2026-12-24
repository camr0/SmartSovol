#include "i2c_hw.h"

#include "hal/i2c_ll.h"
#include "soc/i2c_struct.h"
#include "soc/soc_caps.h"
#include "sdkconfig.h"

void i2c_hw_disable_stretch(void) {
#if !CONFIG_IDF_TARGET_ESP32
    I2C0.scl_stretch_conf.slave_scl_stretch_en = 0;
    I2C0.scl_stretch_conf.slave_scl_stretch_clr = 1;
    I2C0.int_ena.val &= ~I2C_SLAVE_STRETCH_INT_ENA;
    i2c_ll_update(&I2C0);
#endif
}

void i2c_hw_tx_reset(void) { i2c_ll_txfifo_rst(&I2C0); }

bool i2c_hw_tx_empty(void) { return i2c_ll_get_txfifo_len(&I2C0) == SOC_I2C_FIFO_LEN; }

bool i2c_hw_bus_busy(void) { return i2c_ll_is_bus_busy(&I2C0); }
