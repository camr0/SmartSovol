# SmartSovol ESPHome bridge

Puts a Sovol SH01 dryer (running the SmartSovol HC32 firmware) on the network
with an ESP32 and [ESPHome](https://esphome.io/): Home Assistant through the
native API, a web page, a REST API, and updates over Wi-Fi. The link to the dryer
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
| ESP32-C3 Super Mini (default) | `esp32-c3-devkitm-1` | GPIO6 | GPIO7 |
| classic ESP32 devkit | `esp32dev` | GPIO21 | GPIO22 |
| ESP32-S3 devkit | `esp32-s3-devkitc-1` | GPIO8 | GPIO9 |

On other pins, avoid GPIO 6–11 on the classic ESP32 (flash) and strapping pins
(C3: 2, 8, 9).

## Set up and flash

You need ESPHome 2026.12.2 or newer (`pip install esphome`, or the ESPHome add-on).

```sh
cd esphome
cp secrets.example.yaml secrets.yaml    # then change every value
esphome run smartsovol.yaml             # first time over USB, later over Wi-Fi
```

For another board, edit the `substitutions` in `smartsovol.yaml`, or pass them:

```sh
esphome -s board esp32dev -s sda_pin GPIO21 -s scl_pin GPIO22 run smartsovol.yaml
```

Without a checkout (for example in the ESPHome add-on), copy `smartsovol.yaml`,
replace the `local` source with the `github://` one shown in it, and add the
secrets. The source clones the whole repository; the component needs
`protocol/sh01_remote.h` from it.

The component takes only the two pins:

```yaml
smartsovol:
  sda: GPIO6
  scl: GPIO7
```

It creates every entity itself. It uses I2C controller 0 as a slave, so it can't
be combined with ESPHome's `i2c:`.

## Wi-Fi

No network is built into the firmware. Use either:

- **Phone:** join the Wi-Fi network `SmartSovol-Setup` (password: `ap_password`),
  and pick your network on the page that opens (or browse to `192.168.4.1`).
- **USB:** with the board plugged into your computer, use
  [improv-wifi.com](https://www.improv-wifi.com/) in Chrome or Edge.

The setup network also appears whenever the saved network can't be reached. The
board restarts after 15 minutes without Wi-Fi; that doesn't affect the dryer.

## Home Assistant

Home Assistant discovers `smartsovol` under *Settings → Devices & services*. Add
it and enter `api_encryption_key`. No MQTT broker is needed.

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
| State | text sensor | `off` `standby` `drying` `finished` `fault`, or `offline` |
| Last command | text sensor | `<n> <op> <outcome>`, see below |
| Chamber temperature, Humidity | sensor | unknown when the dryer has no reading |
| Total time, Error code, Plate NTC | sensor | minutes; E-code; raw ADC mean |
| Dryer online, Heater, Fan running | binary sensor | |
| Dryer firmware | text sensor | `<major>.<minor>` |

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

The text is empty until the first attempt.

## REST API

Every request needs HTTP basic auth (`web_username`, `web_password`). Entities are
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

- Anyone with the web password, the API key or the OTA password can start the
  heater or replace the firmware. The dryer's own safety cutoffs still apply.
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
pio test -d esphome/test      # from the repo root: host tests (link state machine, command log)
```

`components/smartsovol/` holds the component. `dryer_link` and `command_log` have
no framework dependencies; `dryer_bus.cpp` explains the I2C slave.

## Still to verify on hardware

- The I2C slave with the HC32 as master: that each read returns a valid frame,
  including right after the status write, and that commands are acked.
- That disabling clock stretching on C3/S3 behaves (the preload relies on the TX FIFO alone).
- TX FIFO reset on the classic ESP32.
- That the bus stays healthy for the AHT20 while the ESP32 boots, reboots and updates,
  and during flash writes (profile changes, OTA).
- The setup network, improv, mDNS, OTA and Home Assistant adoption.
