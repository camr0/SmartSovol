# Changelog

Each release has two versions. **SmartSovol** (the bridge, the git tag `vX.Y.Z`)
changes with every release. The **dryer firmware** it carries keeps its own
version (`SMARTSOVOL_FW_MAJOR`/`MINOR` in `firmware/hc32/src/config.h`) and
changes only when the dryer's code does. Every heading names both;
`tools/release/release.py` checks them against the code and turns the newest
entry into the release notes.

A bridge release always works with older dryer firmware: the normal link stays
protocol v2, and new dryer firmware is installed only when someone approves it
at the dryer.

## 0.1.2, dryer firmware 1.2

Bridge only; the dryer firmware is unchanged.

- Start temperature, Start fan and Start duration move from Controls to
  Configuration in Home Assistant. They set what **Drying** starts with;
  Controls now holds only the live settings.
- The **Cancel dryer update** button is gone. Before M is held, the power key
  on the dryer cancels (or wait 2 minutes); once flashing starts, an update
  should run to the end.

## 0.1.1, dryer firmware 1.2

A test release for the update path. Nothing changes in how the bridge or the
dryer behaves.

- Dryer firmware 1.2 is 1.1 with a new version number, so Home Assistant offers
  a dryer update to try the whole flow: install **Bridge firmware** 0.1.1, then
  **Dryer firmware** 1.2, and hold M on the dryer.

## 0.1.0, dryer firmware 1.1

First release.

- ESP32 bridge on ESPHome 2026.12.2: the dryer in Home Assistant (drying on/off,
  start profile, target temperature, fan, remaining time, readings), plus a web
  page and REST API on your own build.
- Prebuilt image for the ESP32-C3 (and, untested on a dryer, the ESP32-S3) with a
  browser installer. Home Assistant offers each new release as a **Bridge
  firmware** update; images are signed with the project's release key.
- Dryer firmware updates over Wi-Fi: Home Assistant shows **Dryer firmware**
  when the bridge carries a newer version. Installing it needs someone at the
  dryer to hold its M key until flashing starts (about 2 seconds).
- Dryer firmware 1.1 with bootloader 2.0, based on Sovol_SH01mod 1.5.1: remote
  control over I2C, and updates from the bridge approved at the dryer. The first install
  goes over USB (`sovol_sh01_full.bin`).
- Klipper/Moonraker component with `DRY_*` macros and a power toggle, updated
  from Mainsail.
