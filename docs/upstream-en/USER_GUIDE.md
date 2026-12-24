> English translation of [docs/USER_GUIDE_RU.md](../../firmware/hc32/docs/USER_GUIDE_RU.md) from Sovol_SH01mod @ c88a029. The Russian original is authoritative.

# 1.5.1 controls

1.5.1 was flashed and verified byte for byte on 28.10.2026; the owner's check of the controls is pending. [Changes and checks](../../firmware/hc32/docs/PATCH_1_5_1_RU.md).
The stable baseline is [1.5.0](../../firmware/hc32/docs/BASELINE_1_5_0_RU.md); [its manual](https://github.com/reziarlleh/Sovol_SH01mod/blob/v1.5.0/docs/USER_GUIDE_RU.md).
The order and numeric parameters of the profiles are unchanged.

POWER is on the left, M is at the top right, ▲ is at the bottom right.
On first start-up the main screen opens after about 2.5 seconds. If POWER was previously
held, the device stays off even after power has been removed:
a short POWER press turns on only the screen with 40 °C/6 h. The fan speed is preserved.
If power was lost during drying, the confirmed cycle continues after the sensor
check; drafts being edited are not included in it.

## Profiles and settings

Order: **CUSt → AbS → ASA → HIPS → PA12 → PCtG → PEtG → PLA → TPU → CUSt**.

| Button / page | Action |
|---|---|
| Short M on the main screen | Open the list, always starting at CUSt |
| ▲ in the list | Next profile, wrapping around |
| Short M in the list | Stay on the selected profile without starting |
| M for 1.5 seconds on a preset | Apply the profile's temperature/full time, fan 100%, start drying |
| M for 1.5 seconds on CUSt | Open TEMP with the current temperature |
| ▲ in TEMP | 40 → 45 → 50 → 55 → 60 → 65 → 70 → 40 °C |
| Short M in TEMP | Go to TIME, without applying the temperature yet |
| ▲ in TIME | 1 → 2 → 3 → 4 → 5 → 6 → 8 → 10 → 12 → 18 → 24 → 32 → 48 → 72 → 96 → 1 hour |
| Short M in TIME | Go to FAN |
| ▲ in FAN | 10–100%, wrapping around, 10% steps; initially the current speed |
| Short M in FAN | Return to TEMP, keeping the draft; cycle TEMP → TIME → FAN → TEMP |
| M for 1.5 seconds on any CUSt parameter | Apply the whole draft and start drying |
| Short POWER in the list or CUSt | Cancel the selection/whole draft, return to the main screen without changing the running cycle |
| ▲ on the main screen | Show the target temperature for 5 seconds; pressing ▲ again extends the view |
| Short POWER on the main screen | Show the error code for 5 seconds; pressing again scrolls through the existing codes |
| POWER for 1.5 seconds | Cancel the cycle, reset temperature/time to 40 °C/6 h and turn the device off completely; OFF is preserved after power is removed |
| Short POWER from OFF | Turn on only the main screen, without heating |

| Profile | Temperature | Time | Fan |
|---|---:|---:|---:|
| AbS | 70 °C | 6 h | 100% |
| ASA | 70 °C | 8 h | 100% |
| HIPS | 70 °C | 3 h | 100% |
| PA12 | 70 °C | 4 h | 100% |
| PCtG | 65 °C | 8 h | 100% |
| PEtG | 60 °C | 6 h | 100% |
| PLA | 45 °C | 6 h | 100% |
| TPU | 60 °C | 6 h | 100% |

While browsing/editing, a running drying cycle keeps regulating, counting down
and saving its state. Settings change only on an explicit start. Five seconds
without presses close any menu page and discard the draft; there is no auto-start on
timeout. Holding M/▲ does not count as inactivity. A short M press in CUSt
only cycles through the parameters; a long M press starts drying from any of them. An M hold started on the main
screen only opens the list and does not start a cycle with the same press.

TIME initially offers the remaining time of the current cycle; if the remainder
is zero, its full time. ▲ selects the nearest longer duration: after
07:59 comes 08:00, after 08:00 comes 10:00. A preset always starts its full
cycle. As before, the countdown begins at start, not when the temperature is reached.

## Main screen

Chamber temperature in °C on the left, humidity in % on the right. Remaining time is shown
as hours:minutes, for example 01:00 or 96:00. Temperature/humidity and time alternate
every 4 seconds. Menus and short views temporarily cover the normal page,
while the countdown continues. After viewing the target, the previous normal
page returns. M opens the list, POWER on the main screen shows errors.
POWER inside a menu returns to the main screen without showing an error; the next
short POWER press on the main screen opens diagnostics.

TEMP/TIME indicate the parameter being edited; F and % indicate fan power.
`----` means there is no usable measurement, not zeros. The list displays
names rather than numbers; the seven-segment glass renders I with the shape of 1, T with the shape of t.

At start-up the fan gets 100% for 0.5 seconds, then the selected percentage.
The speed sets the fraction of power on-time, not measured RPM: there is no tachometer.
After a stop the fan turns off immediately. The end of a cycle turns off the loads
and the screen. A manual 1.5-second POWER hold works on any page, discards the draft,
resets to 40 °C/6 h and saves the previously active fan speed.

## Primary sensor and backup

Temperature, humidity and heating control are taken from the additional SHT4x
located in the chamber. While it is healthy, the factory AHT20 is not polled and does not
take part in the readings, the regulation or the chamber temperature cutoff.
The heater NTC remains an independent protection.

The primary sensor gets three attempts. A temporary "not ready yet" response permits
re-reading within a limited interval; a CRC error requires a new measurement.
A single failure does not start polling the backup and does not raise E6. Until the failure
is confirmed, the last valid primary measurement no older than 3 seconds may be used.
Only after a confirmed failure or staleness does the AHT20 start up,
E6 appear and its usable readings get selected. When the primary returns,
three successful measurements in a row are required. Between an SHT4x command and reading its
response, no other sensors are polled.
If the backup has also failed, a usable primary may be used immediately.
If neither sensor has usable readings, E1 appears and drying stops.

A temperature of 73 °C or higher on the active digital sensor raises E4 and stops.
A small discrepancy between the sensors due to their location is not in itself considered an error.
Connecting the additional sensor is described in HARDWARE.md.

Contact bounce is suppressed over 30 ms. ▲ triggers once on a stable press.
Short M and POWER presses are recognized on release; a 1.5-second hold does not
generate an additional short event. Buttons held down at power-on
must first be released.

## Power failure

Temperature, selected duration, fan speed and remaining time are saved at start and once
a minute. After power is restored, healthy sensors allow drying to continue
without any presses. The last incomplete minute may be repeated. Time spent
without power is not subtracted: the board has no real-time clock.

POWER for 1.5 seconds, timer expiry and faults E1–E5 cancel continuation after the
next power-on. Browsing profiles, the CUSt editor, viewing the target with ▲
and POWER diagnostics do not cancel RUN. If power is lost inside a menu,
the previous confirmed cycle continues. Confirming a new start replaces
it with the full parameters of the selected profile or with the CUSt draft.
Browsing the menu while waiting for the sensors also does not cancel auto-resume.

To test: start drying, let it run for more than a minute, disconnect 12 V
and reconnect it. The temperature and remaining time should be restored, then
the fan and heating control should turn on. After a manual POWER shutdown,
reapplying power should not turn on even the display. After turning on the
screen with the POWER button, the initial 40 °C and 06:00 should appear, without restoring
the remainder of the cancelled cycle. A power failure during RUN preserves the previous settings
and remaining time for auto-resume.

## Errors and warnings

When an error or warning appears, two tones sound once. While the same
code persists, the sound is not repeated. If the cause disappears and arises again,
a new signal is given. Several errors arising while a signal is sounding are combined;
buttons do not interrupt the signal; a 1.5-second POWER hold turns it off immediately.
POWER blinks with a 1-second period while there is an error or warning. The normal
temperature/humidity and time remain available. A short POWER press shows the code
for 5 seconds; several presses in a row scroll through all existing codes.

| Screen | Meaning |
|---|---|
| `E  0` | No errors or warnings at present |
| `E  1` | No usable fresh readings from either the SHT4x or the AHT20 |
| `E  2` | Heater ADC/NTC error |
| `E  3` | Chamber temperature ≤ −10 °C |
| `E  4` | Active digital sensor reads ≥ 73 °C |
| `E  5` | Failed to write or cancel the saved cycle in Flash |
| `E  6` | Confirmed failure of the primary SHT4x, or running on the backup AHT20 |

E1–E5 stop the heater and fan, latch an emergency stop and
cancel auto-resume. The timer stays with the saved remainder. Viewing the
code with POWER does not reset the lockout. Once the cause is removed, M opens
the profile list; only an explicit confirmation of a healthy new start clears
the fault lockout. Opening and cancelling the list does not clear it.

E6 is a warning: with a usable active sensor, drying and state saving
continue. Once the primary has recovered stably, the warning disappears.
A 1.5-second POWER hold turns the device off completely, including the blinking, even when there is an error.
