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

1. Reset enters the bootloader. Heater and fan outputs are driven off first.
2. If the mailbox holds `SH01B_MAILBOX_MAGIC`, clear it and enter update mode.
3. Else, if the app record is committed and the CRC-32 over the app matches,
   start the app (MSP from 0x1800, jump to the reset vector at 0x1804).
4. Else stay in update mode (recovery). The same code approval applies.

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
5. RECEIVING: each status names `want_offset`. After every status the bridge
   loads a `DATA` reply for that offset; the bootloader writes a chunk only if
   its offset is the one it wants, and re-asks otherwise. The display shows
   progress.
6. After the last chunk the bootloader computes the CRC-32 over the written
   flash. Match: write the app record (commit word last), report DONE for a few
   exchanges, start the app. Mismatch or flash error: FAILED.
7. FAILED or timeout: if a valid app remains, report FAILED for a few
   exchanges and start it; else go back to WAIT_CODE with a new code.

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
matching app record: `make full` builds `build/sovol_sh01_full.bin`, and
`tools/isp/flash_bin.py` writes it. That chip erase also clears the journal.
