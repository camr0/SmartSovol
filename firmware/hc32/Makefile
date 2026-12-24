# macOS/Linux build for the SH01 HC32F005 firmware. Mirrors tools/build.ps1 (upstream).
# Usage: make            -> build/sovol_sh01.{elf,hex,bin,map}
#        make size       -> section sizes
#        make test       -> host tests with the native cc

TOOLCHAIN ?= $(firstword $(wildcard $(HOME)/.local/toolchains/arm-gnu-toolchain-15.3.rel1-*/bin/))
CC      := $(TOOLCHAIN)arm-none-eabi-gcc
OBJCOPY := $(TOOLCHAIN)arm-none-eabi-objcopy
SIZE    := $(TOOLCHAIN)arm-none-eabi-size

BUILD   := build
NAME    := sovol_sh01
DDL     := vendor/HC32F005_DDL_Rev2.0.0
LDSCRIPT:= tools/gnu_build/hc32f005c6pa.ld

APP_SRC := src/main.c src/hal.c src/actuators.c src/bus.c src/sensor.c src/lcd.c \
           src/profiles.c src/controller.c src/storage.c src/flash_hal.c
APP_SRC += $(wildcard src/remote*.c)
VENDOR_SRC := $(DDL)/driver/src/ddl.c $(DDL)/driver/src/sysctrl.c $(DDL)/driver/src/gpio.c \
              $(DDL)/driver/src/adc.c $(DDL)/driver/src/bt.c $(DDL)/driver/src/wdt.c \
              $(DDL)/driver/src/flash.c $(DDL)/mcu/common/system_hc32f005.c
SUPPORT_SRC := tools/gnu_build/startup_hc32f005_gcc.c tools/gnu_build/runtime.c

INC := -Isrc -I../../protocol -Itools/gnu_build -I$(DDL)/driver/inc -I$(DDL)/mcu/common \
       -Ivendor/CMSIS_5/CMSIS/Core/Include

ARCH   := -mcpu=cortex-m0plus -mthumb -mfloat-abi=soft
CFLAGS := -std=c11 $(ARCH) -ffreestanding -fno-builtin -fno-common -ffunction-sections \
          -fdata-sections -Os -g3 -Wall -Wextra -Werror
LDFLAGS:= $(ARCH) -nostdlib -Wl,--gc-sections -Wl,-Map=$(BUILD)/$(NAME).map -T$(LDSCRIPT)

APP_OBJ     := $(patsubst %.c,$(BUILD)/%.o,$(APP_SRC))
VENDOR_OBJ  := $(patsubst %.c,$(BUILD)/%.o,$(VENDOR_SRC))
SUPPORT_OBJ := $(patsubst %.c,$(BUILD)/%.o,$(SUPPORT_SRC))
OBJ := $(APP_OBJ) $(VENDOR_OBJ) $(SUPPORT_OBJ)

all: $(BUILD)/$(NAME).hex $(BUILD)/$(NAME).bin size

$(APP_OBJ) $(SUPPORT_OBJ): $(BUILD)/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INC) -MMD -MP -c $< -o $@

$(VENDOR_OBJ): $(BUILD)/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -Wno-unused-parameter $(INC) -MMD -MP -c $< -o $@

$(BUILD)/$(NAME).elf: $(OBJ)
	$(CC) $(LDFLAGS) $^ -lgcc -o $@

$(BUILD)/$(NAME).hex: $(BUILD)/$(NAME).elf
	$(OBJCOPY) -O ihex $< $@

$(BUILD)/$(NAME).bin: $(BUILD)/$(NAME).elf
	$(OBJCOPY) -O binary $< $@

size: $(BUILD)/$(NAME).elf
	$(SIZE) $<

# Host tests: each suite is tests/test_<name>.c plus the sources it exercises.
HOSTCC     ?= cc
HOSTCFLAGS := -std=c11 -O1 -g -Wall -Wextra -Werror -Isrc -I../../protocol
TESTS := actuators controller sensor dual_sensor sensor_timing bus lcd storage resume \
         remote remote_link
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

test: $(TESTS:%=run-%)

define host_test
$(BUILD)/host-tests/test_$(1): tests/test_$(1).c $(SRC_$(1):%=src/%.c) $$(wildcard src/*.h) ../../protocol/sh01_remote.h
	@mkdir -p $$(dir $$@)
	$$(HOSTCC) $$(HOSTCFLAGS) $$(filter %.c,$$^) -o $$@
run-$(1): $(BUILD)/host-tests/test_$(1)
	@$$<
endef
$(foreach t,$(TESTS),$(eval $(call host_test,$(t))))

clean:
	rm -rf $(BUILD)

-include $(OBJ:.o=.d)
.PHONY: all size clean test $(TESTS:%=run-%)
