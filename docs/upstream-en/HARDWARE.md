> English translation of [docs/HARDWARE_RU.md](../../firmware/hc32/docs/HARDWARE_RU.md) from Sovol_SH01mod @ c88a029. The Russian original is authoritative.

# Board G24_V2.1 / HC32F005C6PA

| TSSOP20 pin | MCU | Function |
|---:|---|---|
| 1 | P34 | Sound output, HIGH=ON |
| 2 | P35 | LED M, active LOW; alternate ISP TX |
| 3 | P36 | LED POWER, active LOW; alternate ISP RX |
| 4 | RESETB/P00 | NRST |
| 5 | P01 | TM1621C CS |
| 6 | P02 | LCD backlight, HIGH=ON |
| 7 | VSS | GND |
| 8 | VCAP | Core capacitor |
| 9 | VDD | 3.3 V |
| 10 | P03 | Heater switch, HIGH=ON |
| 11 | P15 | I²C SDA |
| 12 | P14 | I²C SCL |
| 13 | P23 | M button, active LOW |
| 14 | P24/AIN0 | Heater plate NTC, ADC CH0 |
| 15 | P25 | TM1621C WR |
| 16 | P26 | ▲ button, active LOW |
| 17 | P27/SWDIO | TM1621C DATA after startup; ROM ISP RX |
| 18 | P31/SWCLK | Fan switch after startup, HIGH=ON; ROM ISP TX |
| 19 | P32 | POWER button, active LOW |
| 20 | P33 | LED ▲, active LOW |

FT232 via the factory header: **3.3V → 3V3, GND → GND, TX → SWDIO,
RX → SWDCK, DTR → NRST**. The stock 12 V is disconnected during ISP.
On this board the UART ROM loader on P27/P31 is used; this is not the SWD protocol.
In 1.5.0 the fan in CUSt is adjustable from 10–100% in 10% steps, 100 Hz PWM on P31.
Start-up is 100% for 500 ms, then the selected duty cycle; OFF disables the output immediately.
[Recommended 5015 ventilation modification and sensor placement](MODIFICATIONS.md).

According to the supplied schematic, the factory chamber sensor is an AHT20, I²C `0x38`. The status
is read first; if CAL=0, BE 08 00 is executed, then AC 33 00 and a six-byte
response. The seventh CRC byte is optional according to the AHT20 manual; the sixth byte
is terminated with a NACK. Starting with 1.2.0 the AHT20 is used as an emergency backup,
and the primary source is the additional SHT4x. If neither provides usable data,
heating is inhibited; overheating reported by the active digital sensor also inhibits heating.
SDA is switched to input for ACK and during reads. The ADC uses AVDD and nine
conversions for the average NTC value. Independent thresholds on the average ADC ×10:
heating OFF below 1419, permitted from 1860; chamber cutoff 73 °C.

## Additional SHT4x in the chamber

Digital I²C SHT40/SHT41/SHT43/SHT45 sensors connect to HUMID1 in parallel with the AHT20:

| HUMID1 / board | SHT4x module |
|---|---|
| 3.3 V | VDD / VCC |
| GND | GND |
| SDA / P15 | SDA |
| SCL / P14 | SCL |

Power and signals are 3.3 V; take the pin assignment of a particular module
from its markings. Physical order of HUMID1 on the schematic: GND, SDA, SCL, 3.3 V.
The SDA/SCL assignments do not change. The shared bus already has 10 kΩ pull-ups R3/R12.

The firmware searches for an SHT4x at `0x44`, `0x45`, `0x46`: serial `0x89` with two CRCs,
measurement `0xFD`. Wait times are counted from the completion of the command write:
2 ms for serial/reset and 10 ms for measurement. CRC-8: `0x31`, initial value `0xFF`.
Soft reset `0x94` is needed only for recovery after a confirmed failure of a
known sensor. The SHT4x built-in heater is never enabled.

Since 1.3.1, a NACK on the read address permits a retry after 2 ms, up to a limit of 30 ms after
the command. A CRC error means the response has already been consumed: a new measurement is started
after 20 ms. Three unsuccessful attempts confirm a failure. Only then is the
backup started and E6 shown; while the primary is healthy, the AHT20 is not polled.
Waiting for the SHT4x response excludes any polling of the AHT20. SCL/SDA lines stuck LOW
are recovered with the standard clock sequence; an ordinary NACK does not trigger this.

The last valid measurement is not used for longer than 3 seconds. While the backup
is being prepared, a still-fresh measurement from the primary remains available. Return from the backup
happens after three successful frames from the primary; if the backup is unusable, a healthy primary
is used immediately. After a pause the AHT20 starts a new conversion rather than passing off an old one
as fresh. The 73 °C cutoff is checked against the active source; the NTC remains independent.
The protocol is checked against the [Sensirion documentation](https://sensirion.com/resource/datasheet/sht4x).
Details of the defect and the regression check: [E6_1_3_1_RU.md](../../firmware/hc32/docs/E6_1_3_1_RU.md).

## Cross-check against the schematic supplied by the owner

Source: [hardlock.org.ua/Sovol3D](https://hardlock.org.ua/Sovol3D/),
schematic v1.3 dated 07.12.2022, image provided by the owner.
On the schematic U5 is labelled HC32F003C4PA; the project's actual target MCU is HC32F005C6PA.
The schematic is used for the connections, not to change the MCU type in the build/programmer.

- The buttons are touch buttons: BS813A-1, outputs O1 → P26/▲, O2 → P23/M, O3 → P32/POWER;
  external 68 kΩ pull-ups. The stable active state is LOW.
- LEDs ▲/M/POWER are connected to P33/P35/P36 through resistors from 5 V, driven LOW.
- The AHT20 sensor is powered from 3.3 V through R2 470 Ω; SCL=P14, SDA=P15,
  external 10 kΩ pull-ups R3/R12. HUMID1: GND, SDA, SCL, 3.3 V.
- TEMP1: 100 kΩ NTC, R8 100 kΩ pull-up to 3.3 V, input P24/ADC0.
- Heater switch Q2 and fan switch Q1 are AO3400, driven by P03/P31 through 1 kΩ.
- LCD CS=P01, WR=P25, DATA=P27; backlight P02 via Q3.

These assignments match the current table. No SDA/SCL swap is required.

![SH01 v1.3 schematic](../../firmware/hc32/docs/images/sh01-schematic-v1.3.png)
