# SmartSovol ESPHome bridge

Puts a Sovol SH01 dryer (running the SmartSovol HC32 firmware) on the network
with an ESP32 and [ESPHome](https://esphome.io/): Home Assistant through the
native API, a web page and a REST API (your own build), and updates over Wi-Fi. The link to the dryer
is described in [../docs/PROTOCOL.md](../docs/PROTOCOL.md).

**Status: builds, host tests pass, and the web and REST side has run in QEMU.
The I2C link has never run on real hardware.**

## Wiring

Connect **three** wires to the HUMID1 header (pin order GND, SDA, SCL, 3.3 V),
and power the ESP32 separately:

| Dryer | ESP32 |
|---|---|
| HUMID1 GND | GND |
| HUMID1 SDA | SDA pin (table below) |
| HUMID1 SCL | SCL pin (table below) |
| HUMID1 3.3 V | **leave unconnected** |
| 12 V → buck converter set to 5 V | 5V (VIN) and GND |

- **Never power the ESP32 from the header's 3.3 V.** Wi-Fi draws more than it can give.
- Set the buck to 5.0 V with a multimeter **before** connecting the ESP32.
- Check the 12 V tap point and polarity with a multimeter. Unplug the dryer before opening it.
- Don't feed the ESP32 from the buck and USB at the same time (many boards tie the
  5V pin straight to USB). Flash over USB with the buck disconnected.
- Don't leave an unpowered ESP32 wired to SDA/SCL while the dryer runs: it can
  drag the bus down and break the humidity sensor.
- No extra pull-ups: the dryer board has 10 kΩ, and the firmware leaves the internal ones off.

| Board | `board` | `sda_pin` | `scl_pin` |
|---|---|---|---|
| ESP32-C3 Super Mini (default) | `esp32-c3-devkitm-1` | GPIO0 | GPIO1 |
| ESP32-S3 devkit | `esp32-s3-devkitc-1` | GPIO8 | GPIO9 |

The classic ESP32 (`esp32dev`) is not supported: its I2C slave can't stretch the
clock, which the bridge needs to hand the dryer a fresh command on each read.
On other pins, avoid strapping pins (C3: 2, 8, 9; S3: 0, 3, 45, 46).

## Install

There are two ways to put SmartSovol on the ESP32:

- **Prebuilt image**, from the web installer at
  <https://camr0.github.io/SmartSovol/> (Chrome or Edge on a computer, board on
  USB). It installs the latest release, asks for your Wi-Fi, and from then on
  Home Assistant offers each new release as an update. Built from
  `smartsovol-release.yaml`. It has no web page or REST API, so it doesn't work
  with Klipper; see [Prebuilt image](#prebuilt-image) for why.
- **Your own build** from `smartsovol.yaml`, with your own secrets. It has
  everything, including the web page and REST API, and you update it yourself.

The three configs share `packages/smartsovol.yaml`, so they differ only in
security, updates and where the component comes from:

| File | Used by | Updates |
|---|---|---|
| `smartsovol.yaml` | you, with a checkout | you build and install them |
| `smartsovol-release.yaml` | the release workflow only | Home Assistant offers each GitHub release |
| `smartsovol-adopt.yaml`, `smartsovol-adopt-s3.yaml` | the ESPHome dashboard's *Take control* of a prebuilt bridge | you move its git tag |

Never install the prebuilt image over your own build: it would then update
itself from GitHub with generic settings and drop yours.

### Your own build

You need ESPHome 2026.12.2 or newer (`pip install esphome`, or the ESPHome add-on).

The bridge carries the dryer's firmware (see [Dryer firmware updates](#dryer-firmware-updates)),
so build the HC32 application first. It needs the Arm GNU toolchain under
`~/.local/toolchains`; on macOS use `/usr/bin/make`:

```sh
make -C firmware/hc32 app               # from the repo root: build/sovol_sh01_app.bin
cd esphome
cp secrets.example.yaml secrets.yaml    # then change every value
esphome run smartsovol.yaml             # first time over USB, later over Wi-Fi
```

To build the bridge without dryer firmware, delete the `dryer_firmware_file`
lines from `smartsovol.yaml`.

For another board, edit the `substitutions` in `smartsovol.yaml`, or pass them:

```sh
esphome -s board esp32-s3-devkitc-1 -s sda_pin GPIO8 -s scl_pin GPIO9 run smartsovol.yaml
```

Without a checkout (for example in the ESPHome add-on), start from a config
that includes `smartsovol-adopt.yaml` from a release tag, as *Take control*
does (below), and add `web_server` with a login if you want the web page and
REST API (copy that block from `smartsovol.yaml`). The component source clones
the whole repository; the component needs `protocol/sh01_remote.h` from it.

The component takes the two pins and, optionally, the dryer firmware to offer
(a path relative to the YAML file, or an `https://` URL, downloaded at build
time and cached):

```yaml
smartsovol:
  sda: GPIO0
  scl: GPIO1
  dryer_firmware_file: ../firmware/hc32/build/sovol_sh01_app.bin
```

It creates every entity itself. The build fails with a message if the firmware
file is missing, larger than 22016 bytes, or isn't a SmartSovol application
(no `SSFW` info at offset 0xC0). It uses I2C controller 0 as a slave, so it can't
be combined with ESPHome's `i2c:`.

### Take control of a prebuilt bridge

The ESPHome dashboard lists a prebuilt bridge as discovered. *Take control*
writes a config that includes `smartsovol-adopt.yaml` (`smartsovol-adopt-s3.yaml`
on an ESP32-S3) from the release tag,
with a new API key and your Wi-Fi secrets. Add `ap_password` to the
dashboard's secrets, then install over USB once: the prebuilt image accepts
only updates signed with the release key. After that the dashboard updates it
over Wi-Fi, and it no longer takes updates from GitHub; to move to a newer
release, change the tag in the `packages:` line. Home Assistant then asks for
the new key; it is in the config the dashboard wrote.

### Prebuilt image

One image goes to everyone, so it can't contain a password of yours. ESPHome
can't change the web page's login or the OTA password at runtime, but it can
take the API key at runtime. So:

- **Home Assistant API: encrypted, with a key Home Assistant sets.** The image
  has no key. When you add the bridge, Home Assistant generates a random key
  and stores it on the device, sent inside an encrypted session, so someone
  listening on the network can't read it. Until then anyone on your network
  who connects first could control the dryer or set their own key, so add it
  promptly: the bridge accepts a device without a key only for 30 minutes
  after each power-up, then refuses connections until it is power-cycled
  (unplug the dryer for a few seconds). To move it to another Home Assistant,
  delete it from the old one first, or erase it over USB.
- **Updates: signed, from GitHub only.** The bridge checks
  `https://camr0.github.io/SmartSovol/manifest.json` every 6 hours over TLS and
  installs a release only when you press **Install** in Home Assistant. The
  image's MD5 is checked, and ESP-IDF refuses any image not signed with the
  project's RSA-3072 release key, whichever way it arrives. There is no OTA
  port. The only other way to upload firmware over Wi-Fi is the setup
  network's page, and only while that network is up (see below). Anyone who
  holds the release key can sign images. It is a secret of this repository's
  `release` environment, which admits only `v*` tags, so only a tag build
  signs with it; a manual run of the release workflow signs with a throwaway
  key. Setup: [Release setup](../README.md#release-setup).
- **No going back over Wi-Fi.** The bridge refuses a signed image older than
  the one it runs (`enable_ota_downgrade_protection`), so nobody can put back
  an old release with a fixed bug. Reinstalling the same release still works.
  To roll back, flash the older release's `smartsovol-<version>-<chip>.factory.bin`
  from its GitHub release over USB, for example with
  [ESPHome Web](https://web.esphome.io/).
- **No web page and no REST API.** ESPHome compiles the web login into the
  firmware, so a public image would give every bridge the same password, or
  none. Without them Klipper/Moonraker can't reach the bridge: use your own build
  for that.
- **The setup network `SmartSovol-Setup` is open.** It comes up only when the
  saved network can't be reached. Its page sets Wi-Fi and also takes a
  firmware upload, which the bridge installs only if the release key signed it
  and it is not older than the running release. Anyone in range then can point
  the bridge at another network, which takes it offline; they can't control it
  without the API key.
- Wi-Fi credentials and the API key are stored unencrypted on the ESP32, and
  anyone with the board on USB can replace its firmware.

[`provisioning:`](https://esphome.io/components/provisioning/), `api:
encryption:` without a key, and `signed_ota_verification:` are ESPHome
2026.12 features; Home Assistant sets the key from its ESPHome integration.

## Wi-Fi

No network is built into the firmware. Use one of:

- **Web installer:** it asks for your Wi-Fi right after installing.
- **Phone:** join the Wi-Fi network `SmartSovol-Setup` (password: `ap_password`
  on your own build; none on the prebuilt image), and pick your network on the
  page that opens (or browse to `192.168.4.1`).
- **USB:** with the board plugged into your computer, use
  [improv-wifi.com](https://www.improv-wifi.com/) in Chrome or Edge.

The setup network also appears whenever the saved network can't be reached. The
board restarts after 15 minutes without Wi-Fi; that doesn't affect the dryer.
On the prebuilt image, if Home Assistant hasn't added the bridge within 30
minutes of power-up, Wi-Fi setup also stops until the next power-up.

## Home Assistant

Home Assistant discovers `smartsovol` (prebuilt: `smartsovol-` and six hex
digits) under *Settings → Devices & services*. Add it; your own build asks for
`api_encryption_key`, the prebuilt one gets its key from Home Assistant. No MQTT
broker is needed.

The prebuilt image adds a **Bridge firmware** update: installed = this image's
release, latest = the newest GitHub release. Install it, and the bridge
downloads and installs the new release, then restarts; the dryer keeps running
meanwhile. The new release may bring new dryer firmware, which shows up as the
**Dryer firmware** update (see [Dryer firmware updates](#dryer-firmware-updates)).

## Entities

| Entity | Type | Notes |
|---|---|---|
| Drying | switch | on = the dryer is drying. Turning it on sends START with the start profile, also while drying (it replaces the cycle). Off sends STOP |
| Start temperature | number | 40–70 °C, step 5. Start profile, stored on the ESP32, sends nothing |
| Start duration | select | `1 h` `2 h` `3 h` `4 h` `5 h` `6 h` `8 h` `10 h` `12 h` `18 h` `24 h` `32 h` `48 h` `72 h` `96 h`. Start profile |
| Start fan | number | 10–100 %, step 10. Start profile |
| Target temperature | number | the dryer's setting, 40–70 °C. Works while drying |
| Fan speed | number | the dryer's setting, 10–100 %. Works while drying |
| Remaining time | number | 1–5760 min. Works while drying |
| State | text sensor | `off` `standby` `drying` `finished` `fault`, `updating`, or `offline` |
| Last command | text sensor | `<n> <op> <outcome>`, see below |
| Chamber temperature, Humidity | sensor | unknown when the dryer has no reading |
| Total time, Error code, Plate NTC | sensor | minutes; E-code; raw ADC mean |
| Dryer online, Heater, Fan running | binary sensor | |
| Dryer firmware | text sensor | `<major>.<minor>` |
| Dryer firmware | update | installed = the dryer's firmware, latest = the one this bridge carries. Unknown until the bridge has heard the dryer. Install always asks the dryer, and a refusal shows in its notes and in `Dryer update`; see below. Only with `dryer_firmware_file`, like the three below |
| Dryer update code | text | the 4-digit code the dryer shows. Under *Configuration* |
| Cancel dryer update | button | under *Configuration* |
| Dryer update | text sensor | progress, see below. Under *Diagnostic*, disabled by default: the update's notes and progress bar show the same |

The dryer is **offline** after 10 s without a status frame. Values then become
unknown, but `Drying` keeps its last state: losing the link doesn't stop a cycle.
Check `State` or `Dryer online`.

The start profile defaults to 50 °C, 6 h, 100 %. It is written to flash up to a
minute after a change, so a power cut within that minute loses the change.

A start profile the dryer doesn't support (for example 52 °C) can be set, but
turning `Drying` on then sends nothing and reports `bad_range`.

### Last command

`n` counts command attempts since the ESP32 booted, including refused ones. `op`
is `start`, `stop`, `set_temp`, `set_fan` or `set_remaining`.

| outcome | meaning |
|---|---|
| `pending` | sent, waiting for the dryer (up to 10 s) |
| `ok` | done |
| `bad_range` | value not supported |
| `bad_state` | not allowed now, e.g. changing the fan while not drying |
| `bad_op` | the dryer firmware doesn't know the command |
| `fault` | a fault inhibits heating; clear it at the dryer |
| `unknown` | no answer, so it may or may not have run. A late answer replaces it |
| `offline` | refused: no status from the dryer |
| `busy` | refused: another command is still pending |
| `updating` | refused: the dryer is being updated |
| `locked` | update refused: too many wrong codes; power-cycle the dryer |

The text is empty until the first attempt.

## Dryer firmware updates

The bridge carries one HC32 application build. Updating the bridge over Wi-Fi
therefore brings new dryer firmware with it; it is installed only when you ask.
When the dryer runs a different version, Home Assistant shows an update for
**SmartSovol dryer firmware** next to its other updates. The design is in [../docs/UPDATE.md](../docs/UPDATE.md).
The dryer needs the SmartSovol bootloader, installed once over USB
(`make full`, see that document).

1. Stop drying. Press **Install** on the **Dryer firmware** update. It shows
   installing, and `Dryer update` (also shown in the update's notes) says
   `waiting for dryer`; the dryer restarts into its bootloader and shows a
   4-digit code. `State` reads `updating`.
2. `Dryer update` says `enter the code shown on the dryer (3 tries left)`. Type
   the code into **Dryer update code** (under *Configuration* on the device
   page). The code proves that whoever approves
   the update can see the dryer; it never leaves the dryer.
3. A wrong code costs a try and the dryer shows a new one. Pressing any key
   on the dryer cancels the update and returns to the old firmware. You can type a code
   as soon as it appears; the bridge holds it until the dryer has shown it for
   3 s. After 2 minutes without the right one the dryer goes back to its old
   firmware. After 3 wrong codes it does too, and refuses further updates until
   it is power-cycled: unplug it for a few seconds.
4. `flashing NN%` while the image is written (about two minutes; the update
   shows the same percentage), then `done, now <version>`, and the dryer starts
   the new firmware. The update then shows the new version as installed.

| Dryer update | meaning |
|---|---|
| `idle` | nothing asked since the bridge started |
| `waiting for dryer` | asked; the dryer is restarting into its bootloader |
| `enter the code shown on the dryer (N tries left)` | type the code |
| `wrong code, enter the code shown on the dryer (N tries left)` | a new code is shown |
| `flashing NN%` | writing |
| `done, now 1.1` | installed and verified |
| `refused: dryer is drying` | stop the cycle first. Also: `dryer offline`, `dryer has a fault`, `dryer firmware can't update`, `another command is pending` |
| `refused: too many wrong codes, power-cycle the dryer to try again` | locked out after 3 wrong codes |
| `failed: <reason>` | `wrong code too many times, power-cycle the dryer to try again`, `timed out`, `dryer rejected the image`, `flash error`, `image check (CRC) failed`, `cancelled`, `dryer could not make a random code`, `dryer did not enter update mode`, `lost contact with the dryer` |

After a failure the dryer runs its old firmware if that is still intact;
otherwise it stays in its bootloader and shows a new code, so an update can be
retried at any time. After 3 wrong codes it shows `LoC` instead and issues no
code until it is power-cycled. `Ent` (`dryer could not make a random code`)
means its noise check failed at boot; it issues no code until it restarts.
The 3 wrong codes count per power cycle, so cancelling or waiting does not
give tries back.

**Cancel dryer update** ends an update at any point, also while the dryer is
still restarting into its bootloader. Before the code is accepted the dryer
keeps its old firmware; while flashing, the old firmware is already erased and
the dryer waits in its bootloader with a new code. While the dryer is in its bootloader, the other commands
are refused with `updating` and its readings are unknown.

If the bridge restarts mid-update, it picks up where the dryer is: enter the
code if one is shown, or it continues sending the image.

## REST API

Your own build only. Every request needs HTTP basic auth (`web_username`, `web_password`). Entities are
addressed by **name**, case-sensitive, with spaces as `%20`.

| Read (GET) |
|---|
| `/switch/Drying` |
| `/number/Start%20temperature` |
| `/select/Start%20duration` |
| `/number/Start%20fan` |
| `/number/Target%20temperature` |
| `/number/Fan%20speed` |
| `/number/Remaining%20time` |
| `/text_sensor/State` |
| `/text_sensor/Last%20command` |
| `/text_sensor/Dryer%20firmware` |
| `/text_sensor/Dryer%20update` |
| `/update/Dryer%20firmware` |
| `/text/Dryer%20update%20code` |
| `/sensor/Chamber%20temperature` |
| `/sensor/Humidity` |
| `/sensor/Total%20time` |
| `/sensor/Error%20code` |
| `/sensor/Plate%20NTC` |
| `/binary_sensor/Dryer%20online` |
| `/binary_sensor/Heater` |
| `/binary_sensor/Fan%20running` |

| Write (POST) |
|---|
| `/switch/Drying/turn_on` |
| `/switch/Drying/turn_off` |
| `/switch/Drying/toggle` |
| `/number/Start%20temperature/set?value=55` |
| `/select/Start%20duration/set?option=6%20h` |
| `/number/Start%20fan/set?value=80` |
| `/number/Target%20temperature/set?value=60` |
| `/number/Fan%20speed/set?value=70` |
| `/number/Remaining%20time/set?value=90` |
| `/update/Dryer%20firmware/install` (only when an update is available) |
| `/text/Dryer%20update%20code/set?value=1234` |
| `/button/Cancel%20dryer%20update/press` |

```sh
H=http://smartsovol.local
A=admin:your-web-password

curl -u $A $H/text_sensor/State
# {"id":"text_sensor/State","value":"drying","state":"drying"}

curl -u $A -d '' "$H/number/Start%20temperature/set?value=55"
curl -u $A -d '' "$H/select/Start%20duration/set?option=4%20h"
curl -u $A -d '' $H/switch/Drying/turn_on
curl -u $A $H/text_sensor/Last%20command
# {"id":"text_sensor/Last command","value":"1 start ok","state":"1 start ok"}
```

- **A POST needs a `Content-Length`.** Use `curl -d ''`; `curl -X POST` alone gets `411`.
- **`200` only means the request was accepted.** The command runs afterwards. Read
  `Last command` first, send the POST, then poll until `n` has gone up and the
  outcome isn't `pending`.
- A number outside its range, or an option that doesn't exist, also gets `200`. It
  is dropped and doesn't count as an attempt. A running-cycle value inside the range but off the
  step is sent to the dryer, which answers `bad_range`.
- `401`: wrong or missing login. `403`: cross-origin browser request. `404`: no
  such entity or action.
- Readings: `value` is a number, or `null` for a sensor and `"NaN"` for a number
  when unknown; numbers report `value` as a string (`"55"`).

## Security

This is about your own build; the prebuilt image is under [Prebuilt image](#prebuilt-image).

- Anyone with the web password, the API key or the OTA password can start the
  heater or replace the bridge firmware. The dryer's own safety cutoffs still apply.
- Replacing the dryer firmware also needs the code shown on the dryer's display.
  [../docs/UPDATE.md](../docs/UPDATE.md) says what that does and doesn't protect.
- The web server is plain HTTP with basic auth: the password can be read by
  anyone who can watch your network. **Don't expose the bridge to the internet.**
- Browsers' cross-origin requests are refused.
- The setup network is protected only by `ap_password`, and its Wi-Fi page has no
  login. While it is up, anyone with `ap_password` can change the Wi-Fi settings,
  and anyone with `ap_password` and the web login can upload firmware from the
  browser. It also comes up whenever the saved network can't be reached, so set
  strong values for both.
- The secrets and your Wi-Fi password are stored unencrypted on the ESP32. Don't
  share a built firmware file.

## Development

```sh
pio test -d esphome/test      # from the repo root: host tests (link, command log, update against the real bootloader core)
```

`components/smartsovol/` holds the component. `dryer_link`, `dryer_update` and
`command_log` have no framework dependencies; `dryer_bus.cpp` explains the I2C slave.

To build without the HC32 toolchain, use a stand-in image (random bytes with a
valid info block; never install it on a dryer):

```sh
python3 esphome/test/make_fixture_image.py esphome/test/fixture_app.bin
cd esphome && esphome -s dryer_firmware_file test/fixture_app.bin compile smartsovol.yaml
```

## Still to verify on hardware

- The S3 (only the C3 has been tested on a dryer).
- That the bus stays healthy for the AHT20 while the ESP32 boots, reboots and updates,
  and during flash writes (profile changes, OTA).
- The whole dryer firmware update: the bootloader's 2 ms polls, the 28-byte
  replies, and that each reply is loaded before the dryer's next read. A
  typed code stays in the reply until the dryer's status shows it was taken;
  the dryer ignores the repeats (shown under 3 s, or the guess just refused).
- The bootloader's noise source: that the watchdog counter can be read and its
  timing varies, so updates don't fail with `Ent`.
- The fault handler in the bootloader (checked only under qemu), the panel
  keys in update mode, and that the kept RAM survives a reset.
