> English translation of [docs/MODIFICATIONS_RU.md](../../firmware/hc32/docs/MODIFICATIONS_RU.md) from Sovol_SH01mod @ c88a029. The Russian original is authoritative.

# Recommended SH01 modifications

The controls described below are for stable 1.5.0. Patch 1.5.1 changes the
M/POWER roles: [controls](USER_GUIDE.md), [patch description](../../firmware/hc32/docs/PATCH_1_5_1_RU.md).

Firmware 1.5.0 keeps the factory HC32 board. For more even air circulation
and readings taken in the chamber itself, the following changes are recommended.

## Ventilation with a 5015 blower

[5015 Blower Upgrade for 2-Spool Filament Dryer (SOVOL/Comgrow), AdvenDrew on Thangs](https://thangs.com/designer/AdvenDrew/3d-model/5015%20Blower%20Upgrade%20for%202-Spool%20Filament%20Dryer%20%28SOVOL%2FComgrow%29-1093262).

The author describes installing a **12 V 5015 blower** with a two-outlet air duct
in place of the stock fan; the Anselor project is credited as the original basis.
According to the author's instructions, you will need to remove the two stock fan posts and
trim/file the rear left rib of the case, as seen from the control panel
side. The stock blower wire may not be long enough; check the length
during test fitting. Full mounting details and model files are at the author's link.

This is a recommended design option. The 3D model files are not included in the repository:
download them from the author and follow their terms of use. Check the exact fit
for your own case and fan before cutting any plastic.

Adjustment in CUSt in 1.5.0: M opens the list, holding M on CUSt gives TEMP,
then short M presses give TIME → FAN; ▲ selects 10–100% in 10% steps.
The last short M press starts drying. In the preset profiles the fan is at 100%.
At start-up 100% is applied for 0.5 seconds, then the selected PWM duty cycle.
The percentage is the fraction of power on-time, not measured RPM: there is no tachometer.

## External temperature and humidity sensor in the chamber

An **SHT4x** is recommended, for example a [Sensirion SHT40](https://sensirion.com/products/catalog/SHT40) module,
on the shared I²C bus. Moving it into the chamber is necessary so that the measurement reflects the
conditions next to the spools, not just where the factory electronics are mounted.

| Board HUMID1 | External SHT4x module |
|---|---|
| 3.3 V | VDD / VCC |
| GND | GND |
| SDA / P15 | SDA |
| SCL / P14 | SCL |

Physical order of HUMID1 on the verified schematic: **GND, SDA, SCL, 3.3 V**.
Check the labels on your particular module. Power and logic levels are 3.3 V;
12 V belongs to the fan/heater and is not connected to the sensor.
The SCL/SDA assignments are not swapped. Details: [HARDWARE.md](HARDWARE.md).

Practical placement: free air access next to the spools, without touching
the heater plate, a wall or a spool. The direct hot stream at the heater
outlet is best not used as the measurement point for the whole chamber.
This is a placement recommendation, not a statement about the geometry of every modification.

The firmware searches for the primary SHT4x at addresses 0x44/0x45/0x46. While it is healthy,
the built-in AHT20 is not polled and does not affect control or the display.
A single read error is tolerated; a confirmed failure switches to a usable
backup and raises E6. Return happens after three consecutive valid frames from the primary.
The display always shows only the active source, without alternating between two sensors.
The heater NTC remains a separate protection regardless of the digital source.
