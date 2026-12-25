# SmartSovol

Network control of a Sovol SH01 filament dryer from Klipper/Mainsail (and Home Assistant),
using the dryer's own HC32F005 MCU plus an ESP32 as the network bridge.

## Status

Planning. See [docs/FINDINGS.md](docs/FINDINGS.md) for prior art and the board pin map.

## Layout

- `esphome/` — ESP32 network bridge (ESPHome component). See [esphome/README.md](esphome/README.md).
- `protocol/` — the dryer ↔ ESP32 wire format.
- `firmware/stock/` — stock Sovol images (from rcambrj/sovol-dryer-firmware). Sovol's code: do not redistribute.
- `third_party/Sovol_SH01mod/` — open-source (MIT) replacement firmware for the SH01's HC32F005. Our base.
- `third_party/sh01_flasher/` — pure-Python HC32F005 UART ISP flasher (works without the Windows vendor tool).
- `tools/isp/` — back up and flash the HC32F005 from a Mac. See [tools/isp/README.md](tools/isp/README.md).
- `docs/` — findings, design notes.
