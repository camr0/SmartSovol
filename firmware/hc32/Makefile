# macOS/Linux build for the SH01 HC32F005 firmware. Mirrors tools/build.ps1 (upstream).
# Usage: make            -> app, boot and full (below)
#        make app        -> build/sovol_sh01_app.{elf,hex,bin,map}, linked at 0x1800;
#                           the image the ESP32 bridge embeds (docs/UPDATE.md)
#        make size       -> section sizes
#        make test       -> host tests with the native cc

TOOLCHAIN ?= $(firstword $(wildcard $(HOME)/.local/toolchains/arm-gnu-toolchain-15.3.rel1-*/bin/))
CC      := $(TOOLCHAIN)arm-none-eabi-gcc
OBJCOPY := $(TOOLCHAIN)arm-none-eabi-objcopy
SIZE    := $(TOOLCHAIN)arm-none-eabi-size

BUILD   := build
APP     := $(BUILD)/sovol_sh01_app
DDL     := vendor/HC32F005_DDL_Rev2.0.0

APP_SRC := src/main.c src/hal.c src/actuators.c src/bus.c src/sensor.c src/lcd.c \
           src/profiles.c src/controller.c src/storage.c src/flash_hal.c src/remote.c
VENDOR_SRC := $(DDL)/driver/src/ddl.c $(DDL)/driver/src/sysctrl.c $(DDL)/driver/src/gpio.c \
              $(DDL)/driver/src/adc.c $(DDL)/driver/src/bt.c $(DDL)/driver/src/wdt.c \
              $(DDL)/driver/src/flash.c $(DDL)/mcu/common/system_hc32f005.c
SUPPORT_SRC := tools/gnu_build/startup_hc32f005_gcc.c tools/gnu_build/runtime.c

INC := -Isrc -I../../protocol -Itools/gnu_build -I$(DDL)/driver/inc -I$(DDL)/mcu/common \
       -Ivendor/CMSIS_5/CMSIS/Core/Include

ARCH   := -mcpu=cortex-m0plus -mthumb -mfloat-abi=soft
CFLAGS := -std=c11 $(ARCH) -ffreestanding -fno-builtin -fno-common -ffunction-sections \
          -fdata-sections -Os -g3 -Wall -Wextra -Werror
LDFLAGS:= $(ARCH) -nostdlib -Wl,--gc-sections

APP_OBJ := $(patsubst %.c,$(BUILD)/app/%.o,$(APP_SRC) $(VENDOR_SRC) $(SUPPORT_SRC))

all: app size
app: $(APP).bin $(APP).hex

# Vendor code is built with -Wno-unused-parameter; ours without.
$(BUILD)/app/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(if $(findstring vendor/,$<),-Wno-unused-parameter) $(INC) -MMD -MP -c $< -o $@

$(APP).elf: $(APP_OBJ) tools/gnu_build/hc32f005c6pa.ld
	$(CC) $(LDFLAGS) -Wl,-Map=$(APP).map -Ttools/gnu_build/hc32f005c6pa.ld $(filter %.o,$^) -lgcc -o $@

%.hex: %.elf
	$(OBJCOPY) -O ihex $< $@

%.bin: %.elf
	$(OBJCOPY) -O binary $< $@

size: $(APP).elf
	$(SIZE) $^

# Host tests: each suite is tests/test_<name>.c plus the sources it exercises.
HOSTCC     ?= cc
HOSTCFLAGS := -std=c11 -O1 -g -Wall -Wextra -Werror -Isrc -Iboot -I../../protocol
TESTS := actuators controller sensor dual_sensor sensor_timing bus lcd storage resume \
         remote remote_link boot
SRC_actuators     := actuators
SRC_controller    := controller profiles
SRC_sensor        := sensor
SRC_dual_sensor   := sensor
SRC_sensor_timing := sensor
SRC_bus           := bus
SRC_lcd           := lcd
SRC_storage       := storage
SRC_resume        := controller storage profiles
SRC_remote        := remote controller storage profiles
SRC_remote_link   := remote sensor
SRC_boot          := ../boot/boot

test: $(TESTS:%=run-%)

define host_test
$(BUILD)/host-tests/test_$(1): tests/test_$(1).c $(SRC_$(1):%=src/%.c) $$(wildcard src/*.h boot/*.h ../../protocol/*.h)
	@mkdir -p $$(dir $$@)
	$$(HOSTCC) $$(HOSTCFLAGS) $$(filter %.c,$$^) -o $$@
run-$(1): $(BUILD)/host-tests/test_$(1)
	@$$<
endef
$(foreach t,$(TESTS),$(eval $(call host_test,$(t))))

clean:
	rm -rf $(BUILD)

-include $(APP_OBJ:.o=.d)
.PHONY: all app size clean test $(TESTS:%=run-%)
