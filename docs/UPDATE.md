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
- One try per code. A wrong code shows a new one; after `SH01B_CODE_TRIES`
  wrong codes the update fails and the dryer returns to its app.
- The bootloader holds the approval logic and never writes its own pages, so no
  update and no app can remove the check. Installing or replacing the
  bootloader needs the USB adapter on J1 (ROM UART ISP).
- Guessing is slow, not impossible. A guess counts only after its code has been
  shown for 3 s, but a compromised bridge can send `ENTER_UPDATE` again after
  each `SH01B_CODE_TRIES` misses. One round of three guesses takes about 19 s
  (app boot and grace, bootloader grace, 3 × 3 s, report), so even odds of a
  hit need about 2300 rounds, roughly 12 hours, with a fresh code on the
  display every few seconds and no round while drying (estimate, not measured).
- Not covered: an approved image is trusted. If the ESP32 is already
  compromised when someone approves an update, it can supply its own image.
  Only signatures would close that; there is no room reserved for them.
- CRC-32 and CRC-16 detect transfer errors only. They are not security.

## Memory map

| Range | Contents |
|---|---|
| 0x0000–0x17FF | bootloader (6 KB), written only through ISP |
| 0x1800–0x6DFF | application (vector table first, info at +0xC0) |
| 0x6E00–0x6FFF | app record: magic, length, CRC-32, commit word |
| 0x7000–0x7FFF | settings journal (unchanged) |

The bootloader uses no interrupts. Its vector table forwards every exception
except the initial SP and reset to the application's table at 0x1800 (the
HC32F005 headers declare no VTOR, so the design does not rely on one).

## Boot

1. Reset enters the bootloader. The heater pin is driven low first. The fan pin
   keeps its reset state (SWD, fan off) until update mode claims it, as in the
   app. The watchdog starts (3.28 s) and is fed in every loop.
2. If the mailbox holds `SH01B_MAILBOX_MAGIC` in word 0 and its complement in
   word 1, clear it and enter update mode.
3. Else, if the app record is committed and the CRC-32 over the app matches,
   start the app (MSP from 0x1800, jump to the reset vector at 0x1804). The
   CRC adds roughly 0.35 s to every boot at 4 MHz (estimate).
4. Else stay in update mode (recovery). The same code approval applies.

Update mode first waits the app's 2.5 s grace before P27/P31 leave SWD for the
LCD and fan, then shows the code.

The display shows the four code digits while waiting, `U` and the percent
received while receiving, then `donE` or `FAIL`.

## Update flow

1. Home Assistant: press **Update dryer firmware**. The bridge sends
   `SH01R_OP_ENTER_UPDATE`. The app refuses it while drying (BAD_STATE).
   Otherwise it acks OK, keeps answering until that ack has gone out in a
   status frame, writes the mailbox and resets.
2. The bootloader picks a random session and a random 4-digit code, shows the
   code, and polls the bridge every `SH01B_POLL_IDLE_MS`: write a status frame,
   then read a reply frame.
3. Home Assistant shows "enter the code on the dryer". The person types it into
   **Dryer update code**. The bridge replies `CODE` with the code and the
   image header (length, CRC-32, version).
4. Wrong code: tries left drops, a new code is shown. Right code: the
   bootloader checks the header (length 1..`SH01B_APP_MAX`), erases the app
   record page first, then the app pages it needs, and switches to RECEIVING.
   A `CODE` reply is ignored if its code has been on the display for less than
   3 s, or if it repeats the guess just refused, so the bridge may keep
   offering one typed code until the status changes.
5. RECEIVING: each status names `want_offset`. After every status the bridge
   loads a `DATA` reply for that offset; the bootloader writes a chunk only if
   its offset is the one it wants, and re-asks otherwise. The display shows
   progress.
6. After the last chunk the bootloader computes the CRC-32 over the written
   flash. Match: check that it is a SmartSovol app (info magic at +0xC0, initial
   SP in RAM, reset vector inside the image; else FAILED/HEADER, since a foreign
   image would reset-loop until ISP), write the app record (commit word last),
   report DONE for 1 s, start the app. Mismatch or flash error: FAILED.
7. FAILED or timeout: if a valid app remains, report FAILED for 1 s and start
   it; else go back to WAIT_CODE with a new code and all tries.

Replies whose `session_echo` differs from the current session are ignored.
`ABORT` ends update mode (back to the app if valid).

## Bridge

- The image is the application binary (`firmware/hc32/build/sovol_sh01_app.bin`),
  embedded into the ESPHome build at compile time. Updating the bridge over
  ESPHome OTA therefore delivers the matching dryer firmware.
- Entities: button **Update dryer firmware**; text **Dryer update code**; text
  sensors **Dryer update** (status) and **Bundled dryer firmware** (version).
- The bridge recognises bootloader frames by magic `0xB0` and answers them with
  reply frames; normal status frames (`0xD5`) resume when the app runs.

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
