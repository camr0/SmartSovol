# Remote firmware update

Updates the dryer's HC32 firmware over the I2C link to the ESP32 bridge. A
person at the dryer approves each update by typing, in Home Assistant, a random
code shown only on the dryer's display.

Wire format and constants: `protocol/sh01_boot.h`.

## Security model

- The approval code proves the person in Home Assistant can see the dryer. The
  bootloader generates it and shows it only on the LCD; it never goes over I2C
  from the dryer. A remote attacker, including one who controls the ESP32 or
  Home Assistant, can't approve an update.
- One try per code. A wrong code shows a new one. `SH01B_CODE_TRIES` wrong
  codes are allowed per power cycle, not per session: ABORT, a timeout or a
  reset does not give tries back. The last one fails the update and locks
  updates out until the dryer is power-cycled (see Lockout).
- The bootloader holds the approval logic and never writes its own pages, so
  an unapproved update can't remove the check. Approved images are trusted:
  an app has full Flash access and could replace the bootloader. Otherwise,
  installing or replacing the bootloader needs the USB adapter on J1 (ROM UART
  ISP).
- Guessing needs the power switch. A guess counts only after its code has
  been shown for 3 s, and each power cycle allows `SH01B_CODE_TRIES` (3)
  guesses in all, however they are spread over sessions. At 1 in 10,000 each,
  even odds of a hit need about 2300 power cycles, each one done by someone at
  the dryer who sees `LoC` on its display. Not covered: if the dryer's power
  runs through a switch the attacker controls, such as a smart plug in the
  same Home Assistant, each power cycle takes about 20 s (cold boot, graces,
  3 × 3 s) and even odds take roughly 13 hours (estimate, not measured).
- Not covered: an approved image is trusted. If the ESP32 is already
  compromised when someone approves an update, it can supply its own image.
  Only signatures would close that; there is no room reserved for them.
- The code comes from noise, as the part has no random-number generator: the
  core clock cycles across ticks of the watchdog counter, which runs on its own
  ~10 kHz RC oscillator, plus plate-ADC readings when they succeed, folded into
  a pool during the 2.5 s grace and stirred again at every bus exchange. The
  grace only checks that a source is alive (the watchdog timing or the ADC
  varies at all); if neither does, the bootloader shows `Ent`, issues no code
  and reports FAILED/`SH01B_FAIL_ENTROPY`. With a valid app it then starts the
  app; in recovery it lets the watchdog reset it and samples again. The
  session and the codes hash the pool differently; a session still reveals up
  to 16 bits of pool state, so codes rely on the rest of the pool plus fresh
  samples. How much entropy this yields was not measured.
- CRC-32 and CRC-16 detect transfer errors only. They are not security.

## Lockout

The bootloader counts wrong codes in kept RAM at `SH01B_MISSES_ADDR`: the count
and its complement. It adds each miss before it shows the next code, so an
ABORT, a timeout, a reset or a new session cannot undo it. Each session offers
the tries left (`SH01B_CODE_TRIES` minus the count). At `SH01B_CODE_TRIES` the
update fails with `SH01B_FAIL_CODE` and updates stay locked out. Resets
(watchdog, app reset, the bootloader starting the app) keep RAM, so the count
stays; a power cycle clears it. After power-up RAM holds garbage, which reads
as no misses unless the complement matches. Unplug the dryer for a few
seconds: how long this RAM keeps its contents without power was not measured.

While locked:

- The app answers `ENTER_UPDATE` with `SH01R_RES_LOCKED` and does not reboot.
- The bootloader starts a valid app and ignores the mailbox otherwise.
- With no valid app (recovery) the bootloader shows `LoC`, issues no code and
  reports FAILED/`SH01B_FAIL_CODE` to the bridge until power-cycled. Heater and
  fan stay off and the watchdog is fed.

Neither the app's startup (`.data`, `.bss`, stack) nor the bootloader's reaches
the kept RAM (0x20000FF0–0x20000FFF: misses, then the mailbox): both linker
scripts end RAM at `SH01B_RAM_KEPT` and assert it. The bootloader refuses an
image whose initial stack pointer lies above `SH01B_RAM_KEPT` (FAILED/HEADER).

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
2. If updates are locked out, skip to 3. Else, if the mailbox holds
   `SH01B_MAILBOX_MAGIC` in word 0 and its complement in word 1, clear it and
   enter update mode.
3. Else, if the app record is committed and the CRC-32 over the app matches,
   start the app (MSP from 0x1800, jump to the reset vector at 0x1804). The
   CRC adds roughly 0.35 s to every boot at 4 MHz (estimate).
4. Else stay in update mode (recovery). The same code approval applies; under
   a lockout no code is shown.

Update mode first waits the app's 2.5 s grace before P27/P31 leave SWD for the
LCD and fan, then shows the code.

The display shows the four code digits while waiting, `U` and the percent
received while receiving, then `donE` or `FAIL`, or `LoC` after the last
wrong code, or `Ent` when the noise check failed.

## Update flow

1. Home Assistant: install the **Dryer firmware** update. The bridge sends
   `SH01R_OP_ENTER_UPDATE`. The app refuses it while drying (BAD_STATE) and
   in a latched fault (FAULT), which the reboot would otherwise clear.
   Otherwise it acks OK, keeps answering until that ack has gone out in a
   status frame, writes the mailbox and resets.
2. The bootloader picks a random session and a random 4-digit code, shows the
   code, and polls the bridge every `SH01B_POLL_IDLE_MS`: write a status frame,
   then read a reply frame.
3. Home Assistant shows "enter the code on the dryer". The person types it into
   **Dryer update code**. The bridge replies `CODE` with the code and the
   image header (length, CRC-32, version).
4. Wrong code: the miss is counted, tries left drops, a new code is shown.
   Right code: the bootloader checks the length (1..`SH01B_APP_MAX`; the
   version is not checked, so downgrades are allowed), erases the app record
   page first, then the app pages it needs, and switches to RECEIVING.
   A `CODE` reply is ignored if its code has been on the display for less than
   3 s, or if it repeats the guess just refused, so the bridge keeps offering
   one typed code until the status changes. Out of tries: FAILED/CODE and the
   lockout.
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
   it; else go back to WAIT_CODE with a new code and the tries left, unless
   locked out.

Replies whose `session_echo` differs from the current session are ignored.
`ABORT` ends update mode (back to the app if valid). So does any panel key
while a valid app remains, so someone at the dryer can cancel; in recovery,
and while receiving (the old app is already erased), keys are ignored.

## Bridge

- The image is the application binary (`firmware/hc32/build/sovol_sh01_app.bin`),
  embedded into the ESPHome build at compile time from the component's
  `dryer_firmware_file` option (not `dryer_firmware`, which names the text
  sensor for the running version). Without the option the update entities
  don't exist. Updating the bridge over Wi-Fi therefore delivers the
  matching dryer firmware.
- Entities: update **Dryer firmware**; text **Dryer update code**; button
  **Cancel dryer update**; text sensor **Dryer update** (status). Cancel sends
  `ABORT` to the bootloader, or, if it has not shown up yet, to the session
  that does.
- The update entity only maps `DryerUpdate`, which stays the one state
  machine. Installed version: the app's status (the bundled version between
  DONE and the new app's first status). Latest: the bundled image. Installing
  while `DryerUpdate` runs (from the request until DONE or FAILED), with the
  percentage while sending. Install calls the same start as before. Its
  release summary tells the user to type the code and appends the
  **Dryer update** text.
- A newer bridge must keep working with older dryer firmware: the normal
  link stays protocol v2 (`protocol/sh01_remote.h`), and the update path
  needs only `ENTER_UPDATE` and the bootloader. A bridge release may bundle
  dryer firmware the dryer doesn't run yet; nothing changes on the dryer
  until someone installs it and types the code.
- The bridge recognises bootloader frames by magic `0xB0` and answers them with
  reply frames; normal status frames (`0xD5`) resume when the app runs.
- A typed code stays in the reply until a status shows tries left changed or
  WAIT_CODE ended; then the reply falls back to NONE (or DATA).
- `SH01R_RES_LOCKED` reads "refused: too many wrong codes, power-cycle the dryer
  to try again"; FAILED/CODE says the same after "wrong code too many times".
- If contact is lost while sending and the app comes back reporting the bundled
  version, the bridge reports "done"; any other version keeps "lost contact".
- Bootloader 1.1 adds the lockout; 1.2 makes it a budget per power cycle.
  Its status carries `boot_major.boot_minor`.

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
