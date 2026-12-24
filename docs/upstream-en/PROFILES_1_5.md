> English translation of [docs/PROFILES_1_5_RU.md](../../firmware/hc32/docs/PROFILES_1_5_RU.md) from Sovol_SH01mod @ c88a029. The Russian original is authoritative.

# 1.5.0 profiles and controls

The confirmed 1.5.0 is described below. In the current 1.5.1 sources the M/POWER roles
and the hold threshold are changed: [patch](../../firmware/hc32/docs/PATCH_1_5_1_RU.md), [controls](USER_GUIDE.md).

The specification and profile order were approved by the owner on 26.10.2026.
**1.5.0 was flashed, verified byte for byte and confirmed by the owner on 26.10.2026.**
This is the current [stable baseline](../../firmware/hc32/docs/BASELINE_1_5_0_RU.md).

## Profiles

The order and spelling are fixed in `src/profiles.c`:

| No. | Name | Temperature | Time | Fan |
|---|---|---:|---:|---:|
| 1 | CUSt | Manual, 40–70 °C | Manual, 1–96 h from the list below | 10–100%, 10% steps |
| 2 | AbS | 70 °C | 6 h | 100% |
| 3 | ASA | 70 °C | 8 h | 100% |
| 4 | HIPS | 70 °C | 3 h | 100% |
| 5 | PA12 | 70 °C | 4 h | 100% |
| 6 | PCtG | 65 °C | 8 h | 100% |
| 7 | PEtG | 60 °C | 6 h | 100% |
| 8 | PLA | 45 °C | 6 h | 100% |
| 9 | TPU | 60 °C | 6 h | 100% |

The rationale for the temperatures/times and the limitations of particular compositions are given in the
[materials research](FILAMENT_DRYING_RESEARCH.md). PA12 denotes the
low-temperature drying variant at 70 °C; it is not a general profile for all nylons.

The factory LCD uses four seven-segment digits. Names are not replaced by
numbers: G has a segment shape, I uses the shape of 1, T the shape of t.
This is a limitation of the glass, not a different profile. Units, colon, TEMP/TIME and WORK
are blanked on the selection page; short names are padded with a blank fourth digit.
The owner confirmed that the version works and approved the stable release.

## Selection

- On the main screen a short **M** press opens the list, each time starting at **CUSt**.
- **▲** scrolls cyclically: CUSt → AbS → ASA → HIPS → PA12 → PCtG → PEtG → PLA → TPU → CUSt.
- A short **M** press in the list returns to the main screen without applying the selection.
- Holding **M for 2 seconds** on a preset profile applies its temperature,
  full time and fan 100%, then starts a new cycle after checking the sensors
  and successfully saving the state.
- Holding **M for 2 seconds** on CUSt opens the temperature editor.

A short M press is recognized on release. A hold does not generate an additional
short press. A hold started on the main screen only opens the list:
you cannot enter CUSt or start drying with the same continuous press.

## CUSt

1. Temperature: ▲ selects 40 → 45 → 50 → 55 → 60 → 65 → 70 → 40 °C.
2. Short M: time. ▲ selects **1 → 2 → 3 → 4 → 5 → 6 → 8 → 10 → 12 →
   18 → 24 → 32 → 48 → 72 → 96 → 1 hour**.
3. Short M: fan. ▲ selects 10–100% cyclically, 10% steps.
4. Short M: apply all three settings and start.

Initial values are taken from the active settings and the remaining time.
If the remainder is zero, the full duration of the last cycle is offered.
The first ▲ press in TIME selects the nearest longer duration: after 07:59 comes
08:00, after 08:00 comes 10:00, after 96:00 comes 01:00.

The editor uses a separate draft: until the final confirmation, the active
temperature, remaining time, speed and RUN record are not replaced.
Drying, regulation, countdown and per-minute checkpoints continue both while browsing
profiles and while editing CUSt. The menu by itself does not pause the cycle.
A power failure inside the menu restores the previous confirmed cycle, not the draft.

Five seconds without presses close any menu page and discard the draft.
There is no automatic start/move to the next setting on timeout.
The timeout does not fire while M/▲ is held or while an error is being viewed.
In the editor a long M press does not substitute for the short confirmation.

## Quick view and previous features

**▲ on the main screen** shows the active target temperature for **5 seconds**.
Pressing ▲ again extends the view; then the previous normal page returns.
Heating, fan, time and state saving continue. M immediately opens the
profile list; POWER immediately shows the error code. Inside the menu ▲ edits the
corresponding value rather than opening the target view.

Temperature/humidity and remaining time still alternate every 4 seconds.
A short POWER press shows errors; POWER for 2 seconds turns everything off, resets
to 40 °C/6 h and saves OFF, keeping the active fan speed.
An unconfirmed speed from CUSt does not replace it. The protections, SHT4x priority,
AHT20 backup and E6 warning are preserved.

On a fault the active cycle stops even inside the menu, and the draft is closed.
Browsing/cancelling a profile and viewing the target do not reset the fault lockout.
Once the cause is removed, an explicit confirmation of a new start is required.

## Persistence and compatibility

The SHR1 format, CRC, stop marker, addresses and per-minute checkpoint are preserved.
The first ten duration codes still mean
6/8/10/12/18/24/32/48/72/96 h. The new 1/2/3/4/5 h were added as codes 10–14
rather than inserted between the old ones. Old journals are read without any change in meaning.
On rollback, 1.4.1 will reject the new short durations; its protection against a
newer unrecognized record prevents resuming an old RUN.
The profile name is not added to the journal: the active
temperature, duration, remainder and fan are enough to continue. The list always opens at CUSt.

## Checks

Nine C test suites passed, including the real controller, LCD transmissions and a Flash model.
Verified: the order/all presets, full CUSt selection, an M hold of exactly 2 s,
debounce, buttons held at boot and millisecond counter overflow; cancel/timeout
without stopping/reconfiguring RUN; 5 s target view; protections and POWER from the menu.
Verified: all 15 duration codes, old fixed SHR1 records with independent
CRCs, interruption of every word write when replacing a long cycle with a short one, checkpoint
and cold start of 1–5 h durations, HIPS/PA12 and power failure on every page.
Ten Python checks of the offline utility also passed.

ARM GCC builds HEX/BIN/ELF/MAP; the audit checks the compiled names, order,
profile parameters, both duration orderings and the journal boundary.

[Windows CI](https://github.com/reziarlleh/Sovol_SH01mod/actions/runs/40352181270)
for commit `19520963bdd616bd12425a121d68dd7fbfabed8f` passed. The HEX/BIN downloaded from CI
matched the local ones byte for byte; the server-side ZIP SHA and source hashes were also checked.

| Artifact | Value |
|---|---|
| BIN | 13400 bytes, addresses 0x00000000..0x00003457 |
| BIN SHA-256 | `a22a52d7b366ab2724326caa1660fd2c217e9303edd8d8d4c7948514b2121076` |
| HEX SHA-256 | `771dc3cffa9c735510f8c950fa6ca2a2d015a00c8e46d5c70da2d89e6395bb7f` |
| Static RAM | 252 bytes, 3844 bytes free above BSS up to the stack |
| Flashing 26.10.2026 | 27 pages, Program/Verify 0xAB35; full readback matched |

On 26.10.2026 flashing via FT232/COM4 and an independent read of all 32 KiB were performed.
The 13400-byte application matched the BIN, the tail up to 0x3600 is FF, the area
0x3600..0x6FFF matched the previous read. The journal is preserved, 192 valid
SHR1 records. [Log](../../firmware/hc32/docs/STATUS_RU.md). The programmer was closed.
After testing, the owner reported: "Everything went well. The release can be locked in."
Version 1.5.0 is accepted as the current stable baseline; 1.4.1 remains historical.
Further fixes are released as 1.5.x patches without adding new features
to the accepted image.
