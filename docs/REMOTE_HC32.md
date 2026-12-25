# SH01 remote link: HC32 side

The I²C master half of [PROTOCOL.md](PROTOCOL.md). The wire layout is
[`protocol/sh01_remote.h`](../protocol/sh01_remote.h). **Not yet run on hardware.**

## Supported commands

| Op | Accepted values | Allowed when |
|---|---|---|
| `START` | temp 40–70 °C in steps of 5; minutes = a panel duration × 60 (1, 2, 3, 4, 5, 6, 8, 10, 12, 18, 24, 32, 48, 72, 96 h); fan 10–100 % in steps of 10 | `OFF`, `FINISHED`, `STANDBY`, `DRYING` (replaces the cycle) |
| `STOP` | none | any state except `FAULT` |
| `SET_TEMP` | as `START` | `DRYING` |
| `SET_FAN` | as `START` | `DRYING` |
| `SET_REMAINING` | any whole minute, 1–5760 | `DRYING` |
| `ENTER_UPDATE` | none | any state except `DRYING` and `FAULT` |

Nothing is rounded. Fields an op does not use are ignored.

`SET_REMAINING` takes any minute because the controller already counts and saves
arbitrary remaining seconds. `total_min` stays the same unless the new time
exceeds it; it then grows to the next panel duration.

Results:

| Result | Meaning |
|---|---|
| `BAD_OP` | unknown op |
| `BAD_RANGE` | unsupported value (checked before state) |
| `FAULT` | latched fault, storage error, or a live safety condition (no valid chamber sensor, NTC invalid, chamber ≥ 73 °C or ≤ −10 °C) |
| `BAD_STATE` | `SET_*` while not drying; `ENTER_UPDATE` while drying |
| `LOCKED` | `ENTER_UPDATE` after `SH01B_CODE_TRIES` wrong update codes, until the dryer is power-cycled (docs/UPDATE.md) |
| `OK` | done; also `STOP` when already off, and `SET_TEMP`/`SET_FAN` to the current value |

### Behaviour worth knowing

- `START` works from `OFF`: it wakes the screen, then starts. If the safety
  check fails, nothing happens (no wake, no Flash write, no latched fault).
- `STOP` is the panel's 1.5 s POWER hold: loads off, screen off, temperature and
  time back to 40 °C / 6 h, fan speed kept. It also turns off a `STANDBY` dryer
  and cancels a pending power-loss resume.
- **A latched fault can only be cleared at the panel.** `START`, `STOP`,
  `SET_*` and `ENTER_UPDATE` all answer `FAULT`. Heating is already off, and a
  remote `STOP` or reboot would otherwise clear the latch and let a following
  `START` restart unattended.
- `START` and `STOP` save to Flash at once. `SET_TEMP`, `SET_FAN` and
  `SET_REMAINING` change RAM only; the 60 s checkpoint persists them, so remote
  edits add no Flash wear. A power cut before that checkpoint resumes the
  previously saved values, which can mean the earlier temperature or a longer
  remaining time. Both were valid settings, and resume runs the same safety checks.
- `ENTER_UPDATE` answers `OK`, and the next status frame carrying that `OK`
  is the last: once it is written, heater and fan go off, the mailbox is set
  and the dryer resets into the bootloader ([UPDATE.md](UPDATE.md)). If a
  cycle was started at the panel in between, the reboot is dropped. A latched
  fault refuses it with `FAULT`: the reboot would clear the latch without
  anybody at the dryer having seen it.
- A command runs only if it echoes this boot's `boot_id` (see
  [PROTOCOL.md](PROTOCOL.md)).
- `boot_id` mixes eight plate-ADC reads, the SysTick counter phase and the
  millisecond count at the first exchange, which varies with sensor timing.
  None is a strong random source; together two boots collide rarely, and a
  collision only matters if a stale command is pending across that reboot.
- A successful `START` or edit clicks the beeper like a key press. An edit keeps
  any menu the person at the panel has open. If they then start that draft, it
  replaces the remote values.

## Status fields

| `state` | Controller condition |
|---|---|
| `OFF` | screen off |
| `FINISHED` | screen off because the timer ran out (not kept across a reboot) |
| `STANDBY` | screen on, not drying (also while a resume waits for sensors) |
| `DRYING` | cycle running |
| `FAULT` | latched fault, or off with a storage error |

- `error_code`: the latched E-number if any, else the lowest active one (1–6), else 0.
  **It can be non-zero while `DRYING`**: E6 means an external SHT4x seen since boot
  stopped answering and the cycle runs on the onboard AHT20. Without an SHT4x (the
  usual case, since the bridge takes the HUMID1 header) there is no E6.
- Sensor flags, chamber and humidity come from the active source. With no valid
  source: no sensor flag and unknown values.
- `ntc_adc_x10`: the last plate ADC mean ×10, unknown if the conversion failed.
  An open or shorted NTC still reports its raw value.
- `target_c`, `fan_pct`, `total_min`: current settings, also when not drying.
  `remaining_min` is rounded up.
- `HEATER_ON` and `FAN_ON` are the commanded outputs. `RESUMED` is set while a
  cycle restored after power loss runs; any start or edit clears it.
- `profile` is always `0xFF`: the controller does not record which preset
  started a cycle.
- `fw_major.fw_minor` = 1.1. The version string in Flash is
  `1.5.1 SmartSovol 1.1`; `FW_VERSION` is unchanged.

## Scheduling

`main()` calls `sensor_task()`, `remote_task()`, `controller_task()` in that
order. Bus transfers are blocking and single-threaded. `remote_task()` starts an
exchange only when `sensor_bus_idle()` is true: no SHT4x reset, serial or
measurement response pending, and no AHT20 initialisation or conversion pending.
So it never sits between a sensor command and its read, and sensor waits are
still counted from the end of the sensor's own write. A sensor read that comes
due during an exchange is late by at most that exchange.

- Period: 1 s after the previous exchange ends. Any failed transfer: 5 s.
- No ESP32: one unanswered address byte every 5 s. No error code, sound or LCD change.
- Clock stretching: each exchange has a total budget of 500 polls
  (`SH01_REMOTE_STRETCH_POLLS`) on top of the per-bit limit of 100, so a slow
  slave cannot stall the safety loop for long. Sensor transfers are unaffected.
  A transfer cut short with a line low is followed by `bus_recover()`.
- No exchange happens during the 2.5 s boot grace period.
- A lost link never changes a running cycle.

## Safety and integration points

- `controller.c`: `controller_remote()` runs commands through `safety()`,
  `wake()`, `begin_drying()` and `off()` for `START`/`STOP`, so persistence and
  power-loss resume match a panel start. Edits pass `safety()` and then update
  the running cycle in place. `controller_status()` fills the controller fields.
  The per-loop NTC cutoff, 73 °C cutoff, sensor-fault inhibit and watchdog are
  unchanged. A remote restart or edit keeps the NTC hysteresis latch, and an
  edit keeps the timer's sub-second phase.
- `remote.c`: transport, sequence/ack handling, sensor status fields.
- `sensor.c`: `sensor_bus_idle()`. `bus.c`: `bus_stretch_budget()`.
- `main.c`, `config.h`: calls, version marker, constants.

## Cost

| | text | data | bss |
|---|---|---|---|
| upstream 1.5.1 | 13420 | 4 | 248 |
| with remote link | 15020 | 4 | 268 |
| 1.1, started by the bootloader | 15200 | 4 | 264 |
| bootloader 1.0 | 5472 | 4 | 60 |

The app runs from 0x1800 and ends near 0x5360 (limit 0x6E00, the app record).
The bootloader is limited to 6144 bytes by its linker script. The remote link
added +1600 bytes Flash and +20 bytes static RAM. An exchange adds about 100 bytes of stack buffers. No heap.

## Build and test

`/usr/bin/make` builds `build/sovol_sh01_app.bin` (linked at 0x1800, what the
bridge embeds), `build/sovol_sh01_boot.bin` and `build/sovol_sh01_full.bin`
(the ISP image, see [UPDATE.md](UPDATE.md#first-install)); `/usr/bin/make
test` runs the host tests (native `cc`), including the bootloader's. The Windows scripts
`tools/build.ps1` and `tools/test.ps1` were **not** updated: they list sources
explicitly and will not link this tree.

## Limits and hardware checks

The protocol has no authentication; anything that can drive the ESP32 can start
the heater within the limits above.

An ESP32 that reboots and reuses the last `seq` has that command ignored until
it times out. A client that repeats `START` writes Flash every time.

To verify on the dryer:

1. Exchange duration on a scope (38 bytes on the wire, unmeasured; likely tens of ms),
   and that buttons, beeps and display still feel normal.
2. Status and acks arrive reliably. The ESP32 stretches SCL only while its
   interrupt loads the command, well inside the 500-poll budget.
3. An **unpowered** ESP32 left on SDA/SCL does not pull the bus low. If it did,
   the chamber sensors would fail and heating would stop.
4. No E6 with the ESP32 connected, absent, and reset mid-transfer.
5. Remote start from `OFF`, stop, edits, and resume after a power cut.
6. `boot_id` differs between power cycles and between resets.
