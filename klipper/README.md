# Klipper / Moonraker / Mainsail

```
Mainsail ──► Klipper macro ──► Moonraker ──HTTP──► ESPHome bridge ──I²C──► dryer
```

No MQTT broker and no Home Assistant needed. Moonraker talks to the bridge's `web_server` REST API:

- **Macros** (`DRY_START`, `DRY_PLA`, `DRY_STOP`, ...) call the `[smartsovol]` Moonraker component. It sends the command, waits for the dryer's answer and prints it in the console, for example `Dryer: start 60C 6h fan 100%: ok` or `Dryer: stop: refused (busy)`.
- **Power toggle**: `[power sovol_dryer]` in Mainsail's power menu. It works without the component.
- **Readings**: `DRY_STATUS` prints them. The bridge's own web page shows them live.

The bridge's `web_server` must use **basic** auth (`auth: type: basic`). Moonraker's HTTP client does not do Digest. The prebuilt bridge image has no `web_server`, so Klipper needs a bridge you build yourself ([../esphome/README.md](../esphome/README.md)).

## 1. Component

On the Pi:

```sh
git clone https://github.com/camr0/SmartSovol.git ~/SmartSovol
~/SmartSovol/moonraker/install.sh
```

Set `MOONRAKER_PATH` if Moonraker is not in `~/moonraker`. The script links the component into Moonraker.

## 2. Moonraker

Copy [`moonraker-smartsovol.conf`](moonraker-smartsovol.conf) into `~/printer_data/config/` and add `[include moonraker-smartsovol.conf]` to `moonraker.conf`. Put the bridge's web login in `~/printer_data/moonraker.secrets`:

```ini
[smartsovol]
username: <web_server username>
password: <web_server password>
```

If the Pi can't resolve `smartsovol.local`, replace it with the bridge's IP everywhere in the snippet.

The snippet also turns on updates from Mainsail (`[update_manager smartsovol]`). They follow the tagged releases, so Mainsail has nothing to offer until the first `v*` tag exists. If you cloned somewhere other than `~/SmartSovol`, change its `path`.

## 3. Klipper

Copy [`smartsovol.cfg`](smartsovol.cfg) into `~/printer_data/config/` and add `[include smartsovol.cfg]` to `printer.cfg`. Restart Moonraker, then Klipper.

## Use

| Macro | Does |
|---|---|
| `DRY_START TEMP=50 HOURS=6 FAN=100` | Start a custom cycle (TEMP 40-70 step 5; HOURS 1 2 3 4 5 6 8 10 12 18 24 32 48 72 96; FAN 10-100 step 10) |
| `DRY_PLA`, `DRY_PETG`, `DRY_TPU`, `DRY_PCTG`, `DRY_ABS`, `DRY_ASA`, `DRY_PA` | The dryer firmware's own presets |
| `DRY_SET TEMP=55` / `FAN=70` / `MINUTES=90` | Change a running cycle |
| `DRY_STOP` | Stop |
| `DRY_STATUS` | Print state, temperature, humidity and time left |

A macro does not wait for the dryer. The answer arrives in the console a moment later, and a refused command does not stop a running print.

The console results assume that nobody else (Home Assistant, the web page) sends a dryer command or edits the Start settings at the same moment.

The power menu's "on" starts a cycle with the Start temperature, duration and fan the bridge currently holds (the last `DRY_START` values, or what was set on its web page). The toggle shows the dryer's real state about 3 seconds after you press it.

Test without Klipper:

```sh
curl -u USER:PASS http://smartsovol.local/text_sensor/State
curl -u USER:PASS -X POST -d '' http://smartsovol.local/switch/Drying/turn_off
```

## Tests

From the repository root, with a Moonraker checkout:

```sh
MOONRAKER_PATH=~/moonraker uv run --no-project --with pytest --with tornado \
    --with importlib_metadata python -m pytest moonraker/test_smartsovol.py
```
