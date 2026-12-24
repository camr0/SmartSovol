# SmartSovol ESP32 bridge

Puts a Sovol SH01 dryer (running the SmartSovol HC32 firmware) on the network:
HTTP API and web page, Moonraker/Mainsail power device, MQTT with Home Assistant
discovery. The link to the dryer is described in [../docs/PROTOCOL.md](../docs/PROTOCOL.md).

**Status: builds and unit tests pass. Nothing has run on real hardware yet.**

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
- No extra pull-ups: the dryer board has 10 kΩ, and the firmware disables the internal ones.

| Env | Board | SDA | SCL |
|---|---|---:|---:|
| `esp32c3` | ESP32-C3 Super Mini (primary) | GPIO6 | GPIO7 |
| `esp32dev` | classic ESP32 devkit | GPIO21 | GPIO22 |
| `esp32s3` | ESP32-S3 devkit | GPIO8 | GPIO9 |

To use other pins change `PIN_SDA` / `PIN_SCL` in `platformio.ini`. Avoid GPIO 6–11
on the classic ESP32 (flash) and strapping pins (C3: 2, 8, 9).

## Build and flash

```sh
cd esp32
pio run                                  # all three boards
pio run -e esp32c3 -t upload             # USB
pio device monitor -e esp32c3
pio test -e native                       # unit tests, on the computer
pio run -e esp32c3 -t upload --upload-port smartsovol.local   # over Wi-Fi (OTA)
```

With an OTA password set, add `--auth=PASSWORD` through `upload_flags` in
`platformio.ini` for that env (don't commit it).

The `esp32s3` env logs to the UART port. On an S3 board with only native USB, add
the two `ARDUINO_USB_*` flags used by `esp32c3`.

## First boot

1. Open the serial monitor. At every boot the bridge prints the password of its
   setup network.
2. Join the Wi-Fi network **SmartSovol-Setup** with that password; the captive
   portal opens (or browse to `192.168.4.1`). Choose your network.
3. Open `http://smartsovol.local/`.
4. Under *Settings*, set the start profile, hostname, MQTT broker and OTA password.
   Network changes restart the bridge. They are stored in flash (NVS).

The setup portal opens only:

- when no Wi-Fi network is saved;
- when you ask with the BOOT button (GPIO9 on the C3, GPIO0 on `esp32dev` and
  `esp32s3`; build flag `PIN_BOOT`): power up, then **within 2 s press it and hold
  for 3 s**. Don't hold it while powering up, that starts the ROM bootloader;
- after *Forget Wi-Fi* in the web page.

It closes and the bridge restarts after 3 minutes. If the saved network is
unreachable the bridge keeps retrying (10 s, doubling up to 60 s) and never opens
the portal by itself; the web page and MQTT start once it connects. So a mistyped
Wi-Fi password that got saved needs the button. The portal has no firmware upload.

### Setup network password

Set your own (8–63 characters) in `platformio.ini`, without committing it:

```ini
build_flags =
    ...
    '-DSETUP_AP_PASSWORD="your-long-password"'
```

Without it, the bridge makes a random 12-character password with its hardware
random-number generator on first boot and keeps it in flash (NVS). It stays the
same across reboots, *Forget Wi-Fi* and firmware updates, and is printed on the
serial monitor at every boot. Erasing the whole flash makes a new one.

**There is no login.** Anyone on your network can start the dryer. Don't expose
the bridge to the internet. The dryer's own safety cutoffs apply to every command.

Against hostile web pages (cross-site requests, DNS rebinding):

- Every request must be addressed to `<hostname>.local`, `<hostname>` or the
  bridge's IP address (optionally with `:80`). Any other `Host`, including a name
  your router's DNS adds such as `smartsovol.lan`, gets `403`.
- Every POST needs `Content-Type: application/json`, even without a body, or it
  gets `415`. A cross-origin `Origin` gets `403`.

## HTTP API

POST bodies are JSON. Every POST needs `Content-Type: application/json`.

Command endpoints wait up to 3 s for the dryer's ack and answer
`{"result":"…","pending":false}`:

| `result` | HTTP | Meaning |
|---|---:|---|
| `ok` | 200 | done |
| `bad_range` | 400 | value the dryer doesn't support (start profiles are refused by the bridge) |
| `bad_state` | 409 | e.g. `set` while not drying |
| `fault` | 409 | a fault inhibits heating; clear it at the dryer |
| `busy` | 409 | another command is still in flight |
| `bad_op` | 502 | the dryer firmware doesn't know the command |
| `unknown` | 504 | no ack, so it may or may not have run. With `"pending":true` it is still being offered (up to 10 s). `last_command` is updated if an ack arrives, even late |
| `offline` | 503 | no status from the dryer for 10 s |

Supported values (defined by the dryer firmware, not the bridge): temperature
40–70 °C in steps of 5; fan 10–100 % in steps of 10; start time 1, 2, 3, 4, 5,
6, 8, 10, 12, 18, 24, 32, 48, 72 or 96 h (in minutes); remaining time 1–5760 min.
The bridge checks `/api/start` and the saved start profile against these sets.

```sh
H=http://smartsovol.local
J='Content-Type: application/json'

curl $H/api/status
curl -X POST $H/api/start -H "$J" -d '{"temp_c":55,"minutes":360,"fan_pct":100}'
curl -X POST $H/api/start -H "$J"  # no body or missing fields: the start profile
curl -X POST $H/api/stop -H "$J"
curl -X POST $H/api/set -H "$J" -d '{"temp_c":60}'          # exactly one field
curl -X POST $H/api/set -H "$J" -d '{"fan_pct":70}'
curl -X POST $H/api/set -H "$J" -d '{"remaining_min":90}'

curl $H/api/power                  # {"state":"on"|"off"}; on = drying; 503 if offline
curl -X POST $H/api/power/on -H "$J"   # starts the profile (default 50 °C, 6 h, 100 %);
                                   # does nothing if already drying
curl -X POST $H/api/power/off -H "$J"  # stops

curl $H/api/settings               # passwords are never returned
curl -X POST $H/api/settings -H "$J" -d '{"temp_c":45,"minutes":240,"fan_pct":80}'
curl -X POST $H/api/settings -H "$J" -d '{"mqtt_host":"192.168.1.10","mqtt_port":1883}'
curl -X POST $H/api/wifi/reset -H "$J"
```

Settings keys: `hostname`, `mqtt_host`, `mqtt_port`, `mqtt_user`, `mqtt_pass`,
`ota_pass`, `temp_c`, `minutes`, `fan_pct`. Send `""` to clear a string. An
unsupported start profile gets `400`.

Changing `mqtt_host` or `mqtt_port` clears the stored `mqtt_user` and `mqtt_pass`
unless the same request supplies them, so the old broker's login is never sent to
the new one.

If flash (NVS) refuses a write the answer is `500` with `"saved": false` and the
bridge does not restart. It keeps running on the old settings, but some of the new
values may already be stored: check them after the next restart.

`GET /api/status`:

```json
{
  "online": true,
  "link": {"age_ms": 412, "frames_ok": 1234, "frames_bad": 0, "dryer_reboots": 0, "uptime_s": 1300, "rssi": -58},
  "dryer": {
    "state": "drying", "chamber_c": 49.8, "humidity_pct": 21.4, "ntc_adc": 1602.0,
    "target_c": 50, "fan_pct": 100, "remaining_min": 312, "total_min": 360,
    "heater_on": true, "fan_on": true, "sensor": "aht20", "resumed": false,
    "error_code": 0, "profile": null, "fw": "1.0"
  },
  "last_command": {"id": 3, "op": "start", "result": "ok", "age_ms": 4100}
}
```

`state` is `off`, `standby`, `drying`, `finished` or `fault`. `dryer` is `null`
until the first status frame; after that it keeps the last values, so check `online`.

## Moonraker / Mainsail

In `moonraker.conf`:

```ini
[power sovol_dryer]
type: http
on_url: http://smartsovol.local/api/power/on
off_url: http://smartsovol.local/api/power/off
status_url: http://smartsovol.local/api/power
request_template:
  {% if command != "status" %}
    {% do http_request.set_method("POST") %}
    {% do http_request.add_header("Content-Type", "application/json") %}
    {% do http_request.set_body("{}") %}
  {% endif %}
  {% do http_request.send() %}
response_template:
  {% set resp = http_request.last_response().json() %}
  {resp["state"]}
```

If the Moonraker host can't resolve `.local` names, use the bridge's IP address.

## MQTT / Home Assistant

Set the broker in the web page. Entities appear through MQTT discovery: chamber
temperature, humidity, remaining time, state; numbers for target temperature, fan
and remaining time; start and stop buttons.

`<base>` is the hostname (`smartsovol`).

| Topic | Direction | Payload |
|---|---|---|
| `<base>/availability` | out, retained | `online` / `offline` (offline when the dryer or bridge is gone) |
| `<base>/state` | out, retained | the `dryer` object above |
| `<base>/result` | out | `{"op":"start","result":"ok"}` |
| `<base>/cmd/start` | in | `PRESS` for the start profile (an empty payload is refused), or `{"temp_c":55,"minutes":240,"fan_pct":100}` |
| `<base>/cmd/stop` | in | anything |
| `<base>/set/temp_c`, `/set/fan_pct`, `/set/remaining_min` | in | a number |

The target/fan/remaining numbers only work while drying (`bad_state` otherwise).
**Retained commands are ignored.** A broker sends a retained message when the
bridge subscribes, flagged as retained, and the bridge drops every such message on
a command topic. (A retained message published while the bridge is connected
arrives unflagged and runs once, like any other; the stored copy is ignored from
then on.) The bridge doesn't delete them from the broker. A `result` of `unknown`
is followed by the real result if a late ack arrives.

## Still to verify on hardware

- The I2C slave with the HC32 as master: that each read returns a valid frame,
  including right after the status write. Watch `frames_bad` and that commands ack.
- That disabling clock stretching on C3/S3 behaves (the preload relies on the TX FIFO alone).
- TX FIFO reset on the classic ESP32, which has a history of leaving stale bytes.
- That the bus stays healthy for the AHT20 while the ESP32 boots, reboots and updates.
- Wi-Fi portal (including the BOOT button and that `/update` and `/u` answer 404),
  reconnect after a router outage, mDNS, OTA, MQTT/Home Assistant discovery,
  retained-command rejection and the Moonraker config.
