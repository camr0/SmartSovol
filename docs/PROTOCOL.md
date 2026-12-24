# SH01 remote link protocol (v1)

Byte layouts and constants live in [`protocol/sh01_remote.h`](../protocol/sh01_remote.h); both firmwares include it. This file covers behaviour.

## Physical

- Shared I²C bus on the SH01 HUMID1 header (GND, SDA/P15, SCL/P14, 3.3 V). Board pull-ups 10 kΩ; the ESP32 must not enable its own pull-ups.
- HC32 is the only master (bit-banged, honours clock stretching). ESP32 is a slave at **0x2C**.
- The ESP32 is powered from 12 V through a buck converter, not from the header's 3.3 V. Grounds common.

## Exchange (every `SH01R_POLL_MS` = 1 s)

1. HC32 **writes** a 24-byte status frame to 0x2C.
2. HC32 **reads** an 8-byte command frame from 0x2C.

Both are plain transfers: no register address byte. The ESP32 keeps the current command frame preloaded in its slave TX buffer at all times, so it never has to compute a reply inside the read. That way the link doesn't depend on clock stretching working.

## Commands and acks

- The ESP32 presents a NOP frame when idle. To send a command it increments `seq` and presents the new frame.
- The HC32 runs a frame when it is well-formed, `op != NOP` and `seq` differs from the last `seq` it processed.
- The HC32 never runs the frame read in its first completed exchange after boot: the ESP32 loaded it before it could know about the reboot, so it may already have run. It has processed none at that point, so from the second exchange the first non-NOP frame runs.
- The result goes back in the next status frame as `ack_seq` / `ack_result`. Once the ESP32 sees `ack_seq == seq`, it goes back to presenting NOP with the same `seq`.
- If a command has no ack within 10 s, the ESP32 drops it, goes back to NOP and reports `unknown`: it may or may not have run. This stops stale commands from replaying later. A later status frame that acks that `seq`, before another command is sent, replaces `unknown` with the real result.
- An HC32 reboot shows as `ack_result` returning to `NONE`. The ESP32 counts it and withdraws any pending command as `unknown`. A reboot before the HC32's first ack can't be detected this way; the pending command is then offered again and runs from the second exchange.
- The ESP32 calls the link offline after 10 s without a valid status frame, so one failed transfer (next status about 6 s later) doesn't.
- The HC32 ignores malformed frames (bad magic or CRC, or an all-0xFF empty FIFO).

## Safety rules (HC32 side, non-negotiable)

- Remote commands go through the same controller paths as the front-panel buttons, with the same limits. A remote command can never bypass a safety cutoff (NTC plate limit, 73 °C chamber cutoff, sensor-fault inhibit) or exceed a supported range.
- An absent or misbehaving ESP32 must have no effect on drying: no error code, no stall, and no delay to sensor reads beyond the bus time of one exchange. If the ESP32 NACKs, back off to retrying every 5 s.
- A link loss never stops or changes a running cycle.
- The remote exchange never runs during a sensor transaction. It's scheduled inside the existing sensor bus state machine.

## Supported values

Defined by the HC32 implementation and documented in `docs/REMOTE_HC32.md`: the temperature set, the run times and the fan steps. The HC32 answers anything else with `BAD_RANGE`.
