# SH01 remote link protocol (v2)

Byte layouts and constants live in [`protocol/sh01_remote.h`](../protocol/sh01_remote.h); both firmwares include it. This file covers behaviour.

## Physical

- Shared I²C bus on the SH01 HUMID1 header (GND, SDA/P15, SCL/P14, 3.3 V). Board pull-ups 10 kΩ; the ESP32 must not enable its own pull-ups.
- HC32 is the only master (bit-banged, honours clock stretching). ESP32 is a slave at **0x2C**.
- The ESP32 is powered from 12 V through a buck converter, not from the header's 3.3 V. Grounds common.

## Exchange (every `SH01R_POLL_MS` = 1 s)

1. HC32 **writes** a 26-byte status frame to 0x2C.
2. HC32 **reads** a 10-byte command frame from 0x2C.

Both are plain transfers: no register address byte. When the HC32 addresses the ESP32 for a read, the ESP32 stretches SCL, loads the current command frame in its I2C interrupt and releases SCL (microseconds). If the interrupt is missed, the bridge's link task notices a stretch held for about 1 ms and frees it, but it only checks when it runs (every 10 ms or so), so a missed interrupt can outlast the HC32's wait and cost one exchange. The HC32 waits up to about 9 ms per clock edge (100 polls of about 90 µs). The HC32 clocks at about 9–17 kHz, its SCL high and low phases each at least 25 µs, well inside standard mode (estimated from the compiled code). Loading the frame ahead of time was tried and fails on the C3: the frame arrives shifted.

## Boot session

- The HC32 picks a 16-bit `boot_id` once per boot, never 0, at its first exchange: plate-ADC noise, the SysTick phase and the millisecond time of that exchange are mixed together. Every status frame carries it.
- Every command frame carries `boot_echo`, the `boot_id` from the last valid status frame the ESP32 received (0 before the first).
- The HC32 runs a command only if `boot_echo` equals its `boot_id`. So a command made before a reboot is never run after it, however many status frames are lost around the reboot.
- A changed `boot_id` tells the ESP32 the dryer rebooted. It counts it and withdraws any pending command as `unknown`: it may have run before the reboot.
- The id is not secret and not authentication. None of its sources is a strong random source, so two boots can share an id more often than 1 in 65536; that only matters if a command is pending across the reboot. Check on hardware that it varies between power cycles and resets.

## Commands and acks

- The ESP32 presents a NOP frame when idle, and offers no command before the first valid status. To send a command it increments `seq` and presents the new frame.
- The HC32 runs a frame when it is well-formed, `op != NOP`, `boot_echo` matches and `seq` differs from the last `seq` it processed.
- The result goes back in the next status frame as `ack_seq` / `ack_result`. Once the ESP32 sees `ack_seq == seq`, it goes back to presenting NOP with the same `seq`.
- If a command has no ack within 10 s, the ESP32 drops it, goes back to NOP and reports `unknown`: it may or may not have run. This stops stale commands from replaying later. A later status frame that acks that `seq`, before another command is sent, replaces `unknown` with the real result.
- The ESP32 calls the link offline after 10 s without a valid status frame, so one failed transfer (next status about 6 s later) doesn't.
- The HC32 ignores malformed frames (bad magic or CRC, or an all-0xFF empty FIFO).

## Safety rules (HC32 side, non-negotiable)

- Remote commands go through the same controller paths as the front-panel buttons, with the same limits. A remote command can never bypass a safety cutoff (NTC plate limit, 73 °C chamber cutoff, sensor-fault inhibit) or exceed a supported range.
- An absent or misbehaving ESP32 must have no effect on drying: no error code, no stall, and no delay to sensor reads beyond the bus time of one exchange. If the ESP32 NACKs, back off to retrying every 5 s.
- A link loss never stops or changes a running cycle.
- The remote exchange never runs during a sensor transaction. It's scheduled inside the existing sensor bus state machine.

## Supported values

Defined by the HC32 implementation and documented in `docs/REMOTE_HC32.md`: the temperature set, the run times and the fan steps. The HC32 answers anything else with `BAD_RANGE`.
