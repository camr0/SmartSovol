# Remote firmware update

Updates the dryer's HC32 firmware over the I2C link to the ESP32 bridge. A
person at the dryer approves each update by holding its **M** key for 2 s.

Wire format and constants: `protocol/sh01_boot.h`.

## Security model

- Holding M proves someone is at the dryer. Only the bootloader reads the
  keys, and approval never goes over I2C: a remote attacker, including one who
  controls the ESP32 or Home Assistant, can't approve an update.
- Approval needs M seen down on every key sample across at least
  `SH01B_HOLD_MS` (2 s) of sampled time, with no two samples more than
  `SH01_BOOT_KEY_GAP_MS` (300 ms) apart, starting from a release seen during
  the prompt, and a valid `HEADER` in the exchange whose sample crosses 2 s.
  Each hold gets that one chance: once it reaches 2 s it is spent, offer or
  not, and M must be released and held again. The state machine is in Key
  sampling.
- So a key held since before the prompt, or stuck, approves nothing, even if
  another key is pressed meanwhile. M is read apart from the other keys. Any
  sample that reads M up ends the hold, so two presses never add up. A bus
  the bridge stalls spends the hold rather than counting as time M was held.
- If the bridge has gone, or offers a length outside 1..`SH01B_APP_MAX`,
  nothing is erased and the old app stays.
- Power or up cancels while a valid app remains. Nothing has to be pressed for
  the update to stop: without approval the bootloader returns to the app after
  `SH01B_CONFIRM_TIMEOUT_MS` (2 min).
- The bootloader holds the approval logic and never writes its own pages, so
  an unapproved update can't remove the check. Approved images are trusted:
  an app has full Flash access and could replace the bootloader. Otherwise,
  installing or replacing the bootloader needs the USB adapter on J1 (ROM UART
  ISP).
- Not covered: an approved image is trusted. If the ESP32 is already
  compromised when someone approves an update, it can supply its own image.
  Only signatures would close that; there is no room reserved for them.
- CRC-32 and CRC-16 detect transfer errors only. They are not security.

## Key sampling

The bootloader runs at the 4 MHz reset clock and reads the keys once per
loop: keys, one exchange, then `SH01B_POLL_IDLE_MS` (20 ms) of waiting.
Counted from the compiled bootloader (`hal_delay_us`, `src/bus.c`):

- An exchange is 1,090 `pause_bus()` calls: write 16 bytes (start 4,
  17 bytes × 27, stop 4 = 467) plus read 28 bytes (start 4, address 27,
  28 × 21, stop 4 = 623).
- Each nominal 10 µs pause takes about 55 cycles, about 14 µs (4 cycles
  per µs plus the call).
- Pin changes add about 20 ms: 254 `pin_cfg` calls of about 165 cycles and
  836 `write_pin` calls of about 45.

So an exchange takes about 35 ms and a loop about 55 ms (estimated; before
`hal_delay_us` lost its division they were 110 and 130 ms, which matched
the ~120 ms per chunk measured on a dryer), more if the bridge stretches
the clock. `SH01_BOOT_KEY_GAP_MS` (300 ms) sits well above
that, so only a stall gets there.

During the prompt each sample of M moves one state machine
(`hold_step` in `boot/boot.c`). It starts UNARMED, and again after every
FAILED report that returns to the prompt.

| State | Sample | Next |
|---|---|---|
| any | more than 300 ms after the last | HOLDING becomes UNARMED, then as below |
| UNARMED | M up | RELEASING, from this sample |
| RELEASING | M down | UNARMED |
| RELEASING | M up, `SH01_BOOT_RELEASE_MS` (50 ms) since it began | READY |
| READY | M down | HOLDING, from this sample |
| HOLDING | M up | READY |
| HOLDING | M down, `SH01B_HOLD_MS` since it began | UNARMED; take this exchange's `HEADER` if valid |

UNARMED covers both the prompt's start, when a key may already be held,
and a hold that is spent. At 55 ms a release is seen on two samples in a
row. Contact bounce lasts under 30 ms, so a sample rarely lands in it, and
when one does the hold ends and the person holds again: never a false
approval, at worst a retry. A hold is seen to last 2 s within about
2.1 s of pressing; a press shorter than 2 s never approves. Power or up
cancels to a valid app before M is looked at; in recovery they are
ignored and M's state machine goes on. `firmware/hc32/tests/test_boot.c`
runs the bootloader with 110 ms exchanges (the slower, pre-fix rate, so
every margin above holds with room to spare), through split presses, a late
offer, single stalls, and stalls just under and just over the gap limit.

## Kept RAM

The app asks for an update through the mailbox at `SH01B_MAILBOX_ADDR`
(0x20000FF8): `SH01B_MAILBOX_MAGIC` and its complement, then a reset. Resets
keep RAM; after power-up it holds garbage, which matches neither word.
0x20000FF0–0x20000FF7 is unused. Neither the app's startup (`.data`, `.bss`,
stack) nor the bootloader's reaches the kept RAM (0x20000FF0–0x20000FFF): both
linker scripts end RAM at `SH01B_RAM_KEPT` and assert it. The bootloader
refuses an image whose initial stack pointer lies above `SH01B_RAM_KEPT`
(FAILED/HEADER).

## Memory map

| Range | Contents |
|---|---|
| 0x0000–0x17FF | bootloader (6 KB), written only through ISP |
| 0x1800–0x6DFF | application (vector table first, info at +0xC0) |
| 0x6E00–0x6FFF | app record: magic, length, CRC-32, commit word |
| 0x7000–0x7FFF | settings journal (unchanged) |

The bootloader uses no interrupts. Its vector table forwards every exception
except the initial SP and reset to the application's table at 0x1800 (the
HC32F005 headers declare no VTOR, so the design does not rely on one). An
exception taken in bootloader code (stacked PC below 0x1800), such as a fault
during an update, is not forwarded, since the app may be erased or half
written: the handler spins until the watchdog resets.

## Boot

1. Reset enters the bootloader. The heater pin is driven low first. The fan pin
   keeps its reset state (SWD, fan off) until update mode claims it, as in the
   app. The watchdog starts (3.28 s) and is fed in every loop.
2. If the mailbox holds `SH01B_MAILBOX_MAGIC` in word 0 and its complement in
   word 1, clear it and enter update mode.
3. Else, if the app record is committed and the CRC-32 over the app matches,
   start the app (MSP from 0x1800, jump to the reset vector at 0x1804). The
   CRC adds roughly 0.35 s to every boot at 4 MHz (estimate).
4. Else stay in update mode (recovery). The same approval applies.

Update mode first waits the app's 2.5 s grace before P27/P31 leave SWD for the
LCD and fan, then shows the prompt.

The display shows `UPd?` with M's LED lit while waiting, `U` and the percent
received while receiving, then `donE` or `FAIL`.

## Update flow

1. Home Assistant: install the **Dryer firmware** update. The bridge sends
   `SH01R_OP_ENTER_UPDATE`. The app refuses it while drying (BAD_STATE) and
   in a latched fault (FAULT), which the reboot would otherwise clear.
   Otherwise it acks OK, keeps answering until that ack has gone out in a
   status frame, writes the mailbox and resets.
2. The bootloader picks a session, shows `UPd?`, lights M's LED, and polls the
   bridge every `SH01B_POLL_IDLE_MS`: write a status frame (WAIT_CONFIRM),
   then read a reply frame. The bridge answers each status with a `HEADER`
   reply: the image's length and CRC-32.
3. Home Assistant's **Dryer update** status shows "hold M on the dryer for
   2 seconds (power key cancels)", without the cancel hint in recovery; the
   update card's summary appends that status and has no hint of its own. The person holds M. After
   `SH01B_HOLD_MS` of one continuous press, begun during this prompt after a
   release, the bootloader takes the `HEADER` of that exchange if its length is
   1..`SH01B_APP_MAX` (no version is sent, so downgrades are allowed). Without
   one the hold is spent and M has to be released and held again. It erases the app record page
   first, then the app pages it needs, and switches to RECEIVING.
4. Power or up instead: FAILED/ABORTED and back to the app. With no valid app
   they are ignored and M still approves. No approval within
   `SH01B_CONFIRM_TIMEOUT_MS`: FAILED/TIMEOUT.
5. RECEIVING: each status names `want_offset`. After every status the bridge
   loads a `DATA` reply, which the bootloader reads at its next exchange. If
   the reply already loaded carries `want_offset`, the bootloader is about to
   take it, so the bridge loads the following chunk; otherwise it loads
   `want_offset`. The bootloader writes a chunk only if its offset is the one
   it wants, and re-asks otherwise. So a chunk arrives on nearly every
   exchange, and a lost reply costs one. The display shows progress.
6. After the last chunk the bootloader computes the CRC-32 over the written
   flash. Match: check that it is a SmartSovol app (info magic at +0xC0,
   initial SP in RAM up to `SH01B_RAM_KEPT`, reset vector inside the image;
   else FAILED/HEADER, since a foreign image would reset-loop until ISP), write the app record (commit word last),
   report DONE for 1 s, start the app. Mismatch or flash error: FAILED.
7. FAILED or timeout: if a valid app remains, report FAILED for 1 s and start
   it; else go back to WAIT_CONFIRM and ask again.

Replies whose `session_echo` differs from the current session are ignored.
`ABORT` ends update mode (back to the app if valid). So does power or up
while a valid app remains, so someone at the dryer can cancel; in recovery,
and while receiving (the old app is already erased), they are ignored.

## Bridge

- The image is the application binary (`firmware/hc32/build/sovol_sh01_app.bin`),
  embedded into the ESPHome build at compile time from the component's
  `dryer_firmware_file` option (not `dryer_firmware`, which names the text
  sensor for the running version). Without the option the update entities
  don't exist. Updating the bridge over Wi-Fi therefore delivers the
  matching dryer firmware.
- Entities: update **Dryer firmware**; text sensor **Dryer update** (status).
  The bridge has no cancel: the power key at the dryer or the 2-minute
  approval timeout ends an update before M is held, and once flashing starts
  stopping would only leave the dryer in its bootloader. The bootloader still
  accepts `ABORT`; this bridge never sends it.
- The update entity only maps `DryerUpdate`, which stays the one state
  machine. Installed version: the app's status (the bundled version between
  DONE and the new app's first status). Latest: the bundled image. Installing
  while `DryerUpdate` runs (from the request until DONE or FAILED), with the
  percentage while sending. Install calls the same start as before. Its
  release summary tells the user to hold M and appends the
  **Dryer update** text.
- A newer bridge must keep working with older dryer firmware: the normal
  link stays protocol v2 (`protocol/sh01_remote.h`), and the update path
  needs only `ENTER_UPDATE` and the bootloader. A bridge release may bundle
  dryer firmware the dryer doesn't run yet; nothing changes on the dryer
  until someone installs it and holds M at the dryer.
- The bridge recognises bootloader frames by magic `0xB0` and answers them with
  reply frames; normal status frames (`0xD5`) resume when the app runs.
- While the bootloader waits (WAIT_CONFIRM) the reply is `HEADER`; while it
  receives, `DATA`; otherwise `NONE`.
- If contact is lost while sending and the app comes back reporting the bundled
  version, the bridge reports "done"; any other version keeps "lost contact".
- Boot protocol 2 (bootloader 2.0) replaced protocol 1's typed code with the
  M hold. The two don't mix: a bridge that hears a status frame of another
  protocol version doesn't answer it and fails the update with "dryer
  bootloader is another version, reflash it over USB"; the old bootloader
  times out back to its app. The status carries `boot_major.boot_minor`.

## First install

The bootloader goes on once over the USB adapter, together with the app and a
matching app record. That chip erase also clears the journal (saved settings
and any cycle to resume).

    cd firmware/hc32
    PATH=$(echo ~/.local/toolchains/*/bin):$PATH /usr/bin/make full
    cd ../../tools/isp
    .venv/bin/python flash_bin.py /dev/cu.usbserial-XXXX ../../firmware/hc32/build/sovol_sh01_full.bin

`make full` joins `sovol_sh01_boot.bin`, 0xFF padding, `sovol_sh01_app.bin` and
a committed record at 0x6E00 (`tools/make_full_image.py`), then runs the
bootloader's own record check on the result (`tests/check_full.c`) and fails
if it would not start the app. Take a backup first (`tools/isp/README.md`).
`flash_bin.py` refuses the bare app image: linked at 0x1800, it cannot run
from 0.

After that, the dryer updates from Home Assistant. Flashing only
`sovol_sh01_boot.bin` also works: the dryer then waits in recovery mode for an
update from the bridge.
