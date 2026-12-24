> English translation of [docs/PERSISTENCE_RU.md](../../firmware/hc32/docs/PERSISTENCE_RU.md) from Sovol_SH01mod @ c88a029. The Russian original is authoritative.

# 1.5.0 state persistence

`src/storage.c` stores the temperature, fan speed, selected duration, remaining seconds, the flag for
drying in progress, and the explicit device shutdown. `src/flash_hal.c` performs only aligned word writes and sector
erases within `0x7000..0x7FFF`. The official HC32 DDL Flash driver is used.
Interrupts are saved/disabled for the duration of an operation, then restored;
the Flash controller is locked and returned to read mode even after an error.

## Format

Eight 512-byte sectors, 25 records of 20 bytes each (200 records).
Five little-endian words:

| Offset | Contents |
|---|---|
| 0 | `0x31524853` (`SHR1`), format 1; written last |
| 4 | Sequence counter |
| 8 | Bits 0–18: remaining seconds; 19–25: temperature/speed code; 26–29: preset index; 30: drying; 31: OFF |
| 12 | CRC32 IEEE of the first three words |
| 16 | Cancel marker: FF FF FF FF permits continuation, any other value forbids it |

The CRC, ranges, temperature step, preset, remainder not exceeding the preset
and a non-zero remainder for active drying are checked. Simultaneous RUN and OFF are forbidden. SHR1 records of versions 1.1.0–1.3.1
are loaded with 100% speed. Other magic values are not recognized.
With an empty journal, stopped default values of 40 °C/6 hours are written.

## Duration codes in 1.5.0

Field 26–29 keeps the previous codes 0–9: 6, 8, 10, 12, 18, 24, 32, 48, 72, 96 h.
Codes 10–14 add 1, 2, 3, 4, 5 h respectively; code 15 is invalid.
The sorted menu list is separated from the storage order, so old 1.4.1
records do not change meaning. On rollback to 1.4.1 a new short duration is rejected,
and the protection based on the newest committed record does not allow an older RUN to continue.
The profile name is not saved: only its numeric parameters are needed to continue.

Browsing the list and editing CUSt do not cancel RUN and do not save the draft.
The old cycle continues its countdown/checkpoints. Only the final confirmation
first saves a complete new record, then applies it to the controller.
A power failure before commit leaves the previous cycle, after commit the whole new one;
partially mixed settings are never applied. A fault/POWER/end of cycle
still cancel RUN regardless of which menu page is open.

## Temperature and fan code

At 100%, field 19–25 contains the previous temperature 40, 45, 50, 55, 60, 65, 70:
with OFF=0 the record is fully compatible with 1.3.1. For 10–90% the index
`(температура − 40) / 5 * 9 + процент / 10 − 1` (0–62) is taken. The index is mapped
onto the code sequence 0–68, skipping the seven old temperature codes.
The unused 69 and 71–127 are rejected. Decoding excludes the old codes,
then divides the index by 9, yielding temperature and speed. The CRC covers the whole field.

On returning to 1.3.1, a record with speed below 100% will be rejected by the old
decoder. The existing protection based on the newest committed magic forbids continuing
an older active cycle. This preserves the cancellation of auto-resume on rollback.
The number of record words, the stop marker, the addresses and the checkpoint frequency are unchanged.

## Turning off and on

Since 1.4.1, holding POWER shuts off the loads/screen/sound, resets temperature/time
to 40 °C/6 hours, cancels the active record and saves the initial values with
OFF=1, RUN=0. The fan speed is preserved.
At boot OFF is restored without turning on the LCD; its initialization stays
dark until the journal has been read. A short or long POWER press from OFF turns on the screen,
saves OFF=0/RUN=0 and leaves drying stopped. After a manual POWER shutdown
setup starts from 40 °C/6 hours; the cancelled remainder does not come back. After a cycle ends,
OFF with a zero remainder is saved; a new start via the menu offers the preset's full time.

A power failure during RUN still permits auto-resume after the sensor
check. Records from before 1.4.1 are read with OFF=0: they had no separate flag for
manual shutdown. Old 1.3.1/1.4.0 reject the new OFF records because of bit 31,
and the protection based on the newest committed magic forbids continuing an old active cycle.

If power disappears while OFF is being saved after RUN was successfully cancelled,
drying will not resume: either the old cancelled record or a complete new
OFF record will remain. Until the new record is committed, restoring a switched-off LCD is not yet guaranteed.

## Power interruptions

An incomplete record without magic is skipped. Before the next sector is erased,
the last committed record remains in another sector. With a new magic and a
corrupted CRC, continuation of an older active record is forbidden.
On stop the loads are turned off first, then a separate word cancels the
active record; even a partial write of this word forbids continuation.
Before cancelling, the journal is rescanned, including a commit that managed to be physically
written before the driver returned an error.

Saving happens before heating starts and once a minute during drying. A power loss
between checkpoints may repeat the last incomplete minute. Time without power
is not counted. On restoration the loads stay off until fresh,
usable sensor data arrives; sensors not being ready within 5 seconds raises an error.
Write/cancel errors give E5 and do not permit a start.

## Checks and limits

`test_storage.c` checks rotation, CRC, boundaries and interruptions before, during and after
every word write/erase. `test_resume.c` connects the real controller to the
real journal and a Flash model: cold start, remainder, temperature,
cancellation after manual shutdown and a fault. `test_controller.c` additionally
checks the checkpoint period, the menu and the 96-hour countdown.

When 1.1.0 was flashed, the full MCU contents were verified; after testing it on 12 V
the owner confirmed that timekeeping and auto-resume work. In 1.2.0 the SHR1 format and
journal location do not change. The usable source for resuming may now
be the SHT4x or the backup AHT20; starting with 1.3.0 overheating is checked on the
active digital sensor and independently via the NTC. The E6 warning and viewing the
code with POWER do not cancel the saved cycle. Faults E1–E5 cancel it.
Checking the Flash model on a PC remains separate from physical
testing of the device. The test procedure is given in the user manual.

In 1.4.1 the manual OFF with temperature/time reset and RUN auto-continuation after
a power failure were confirmed by the owner. 1.5.0 accepted the profiles and short
durations while preserving the previous codes; [current baseline](../../firmware/hc32/docs/BASELINE_1_5_0_RU.md).
