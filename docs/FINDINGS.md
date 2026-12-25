# Findings (2026-12-24)

## Prior art

| Project | What it is | Use to us |
|---|---|---|
| [reziarlleh/Sovol_SH01mod](https://github.com/reziarlleh/Sovol_SH01mod) | Full C replacement firmware for the stock HC32F005C6PA (MIT, Arm GCC + HDSC DDL). 40–70 °C, 1–96 h, profiles, fan PWM, SHT4x, power-loss resume, NTC safety cutoff. v1.5.0 owner-verified 2026-10-26. Docs in Russian. | **Base firmware.** Pin map and schematic already verified. No UART/remote interface yet: that's what we add. |
| [k9ksu/sh01_flasher](https://github.com/k9ksu/sh01_flasher) | Pure-Python HC32F005 ROM-bootloader (UART ISP) flasher + stock-image patcher. | Flash from Mac/Linux/Pi, no Windows tool. Protocol could also be ported to the ESP32 for OTA flashing of the dryer MCU. |
| [rcambrj/sovol-dryer-firmware](https://github.com/rcambrj/sovol-dryer-firmware) | Stock firmware dumps + binary-patched long-runtime variants. No source. | Stock images for backup/restore. |
| [justinh-rahb/DragonWheeze](https://github.com/justinh-rahb/DragonWheeze) | ESP32 add-on: optocoupler button presses + passive TM1621 LCD sniff, stock firmware untouched. | Fallback approach if we don't reflash. |

## Board pin map (G24_V2.1 / HC32F005C6PA, TSSOP20)

The silkscreen reads **GZJ_V2.1 20210128**; upstream docs call it G24_V2.1. Same board (confirmed on a real unit, Dec 2026).

From `third_party/Sovol_SH01mod/docs/HARDWARE_RU.md`, cross-checked there against schematic v1.3.
Verify against your own board revision before flashing.

| Pin | MCU | Function |
|---:|---|---|
| 1 | P34 | Buzzer, HIGH=on (TIM1 toggle) |
| 2 | P35 | LED M, active LOW; alt ISP TX |
| 3 | P36 | LED POWER, active LOW; alt ISP RX |
| 4 | RESETB | NRST |
| 5 | P01 | TM1621C CS |
| 6 | P02 | LCD backlight, HIGH=on |
| 10 | P03 | Heater MOSFET (AO3400 Q2), HIGH=on |
| 11 | P15 | I²C SDA (AHT20 @0x38, HUMID1 header) |
| 12 | P14 | I²C SCL |
| 13 | P23 | Button M (BS813A-1 O2), active LOW |
| 14 | P24/AIN0 | Heater-plate NTC 100k, 100k pull-up to 3.3 V |
| 15 | P25 | TM1621C WR |
| 16 | P26 | Button ▲ (O1), active LOW |
| 17 | P27/SWDIO | TM1621C DATA after boot; ROM ISP RX |
| 18 | P31/SWCLK | Fan MOSFET (AO3400 Q1) after boot, HIGH=on; ROM ISP TX |
| 19 | P32 | Button POWER (O3), active LOW |
| 20 | P33 | LED ▲, active LOW |

HUMID1 header order: GND, SDA, SCL, 3.3 V. Bus pull-ups R3/R12 10 kΩ.
Sovol_SH01mod's I²C (`src/bus.c`) is bit-banged and honours clock stretching.
J1 header (silkscreened SWD): 3V3, GND, SWDIO, SWDCK, NRST — actually the ROM UART ISP.

## Glossary

- **HDSC / XHSC**: Huada Semiconductor (now Xiaohua Semiconductor), Chinese maker of the HC32 ARM Cortex-M MCUs.
- **DDL**: their Device Driver Library — C headers (register structs) + peripheral drivers (`Gpio_Init`, `Adc_Start`, …), compiled with arm-none-eabi-gcc.
