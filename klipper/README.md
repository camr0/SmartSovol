# Klipper / Moonraker / Mainsail

```
Mainsail ──► Moonraker ──HTTP──► ESP32 bridge ──I²C──► dryer MCU
 (macros)       │                    ▲
                └──MQTT──► broker ───┘   ◄── Home Assistant (optional)
```

- **Power toggle**: Moonraker's `[power sovol_dryer]` calls the bridge's HTTP API. Works without MQTT.
- **Macros** (`DRY_START`, `DRY_PLA`, `DRY_STOP`, `DRY_SET`, …): Klipper can't make HTTP calls, but Moonraker can publish MQTT on its behalf (`publish_mqtt_topic`). So the macros need a broker.
- **Readings**: a Moonraker `[sensor]` subscribed to the bridge's state topic. Moonraker records the history. Recent Mainsail versions list Moonraker sensors; if yours doesn't, the bridge's web page and Home Assistant still show them.

## 1. Broker on the Pi (Mosquitto)

```sh
sudo apt install mosquitto mosquitto-clients
sudo mosquitto_passwd -c /etc/mosquitto/passwd moonraker
sudo mosquitto_passwd    /etc/mosquitto/passwd smartsovol
sudo mosquitto_passwd    /etc/mosquitto/passwd homeassistant   # optional
sudo tee /etc/mosquitto/conf.d/smartsovol.conf >/dev/null <<'EOF'
listener 1883
allow_anonymous false
password_file /etc/mosquitto/passwd
EOF
sudo systemctl restart mosquitto
```

If you already run a broker (for example the Home Assistant add-on), use that and skip this.

## 2. Bridge

In the bridge's web page (`http://smartsovol.local/`), set the MQTT host to the Pi's IP, user `smartsovol` and its password, in one save (changing the broker clears a previously stored login). Set an OTA password while you're there.

## 3. Moonraker

Copy [`moonraker-smartsovol.conf`](moonraker-smartsovol.conf) into `~/printer_data/config/` and add `[include moonraker-smartsovol.conf]` to `moonraker.conf`. Put the broker password in `~/printer_data/moonraker.secrets`:

```ini
[mqtt]
password = <moonraker user's password>
```

If you already have an `[mqtt]` section, keep yours and drop the one from the snippet.

## 4. Klipper

Copy [`smartsovol.cfg`](smartsovol.cfg) into `~/printer_data/config/` and add `[include smartsovol.cfg]` to `printer.cfg`. Restart Moonraker and Klipper.

## Use

| Macro | Does |
|---|---|
| `DRY_START TEMP=50 HOURS=6 FAN=100` | Start a custom cycle (TEMP 40–70 step 5; HOURS 1 2 3 4 5 6 8 10 12 18 24 32 48 72 96; FAN 10–100 step 10) |
| `DRY_PLA`, `DRY_PETG`, `DRY_TPU`, `DRY_PCTG`, `DRY_ABS`, `DRY_ASA`, `DRY_PA` | The dryer firmware's own presets |
| `DRY_SET TEMP=55` / `FAN=70` / `MINUTES=90` | Change a running cycle |
| `DRY_STOP` | Stop |

The macros publish without the retain flag; the bridge ignores retained commands, so don't add `-r` / `retain` when publishing your own.

MQTT is fire-and-forget: the macro can't see the dryer's answer. Check the result on the bridge's web page, in the `smartsovol/result` topic (`mosquitto_sub -t 'smartsovol/#' -u moonraker -P …`), or in the sensor readings.

Test without Klipper:

```sh
mosquitto_pub -u moonraker -P '…' -t smartsovol/cmd/start -m '{"temp_c":45,"minutes":360,"fan_pct":100}'
mosquitto_sub -u moonraker -P '…' -t 'smartsovol/#' -v
```
