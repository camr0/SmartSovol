# SmartSovol

SmartSovol puts the Sovol SH01 filament dryer on your network. The dryer keeps
its own board and microcontroller, which run open replacement firmware. An
ESP32 wired inside connects it to Home Assistant, and to Klipper/Mainsail if
you build the bridge yourself. You can start and stop drying, change
temperature, fan and time, and watch temperature and humidity from anywhere
on your network. The panel keeps working as before, and new firmware for
both the ESP32 and the dryer arrives as updates in Home Assistant.

- Drying on/off, start profile (40–70 °C, 1–96 h, fan 10–100 %), and live
  changes to a running cycle
- Chamber temperature, humidity, heater, fan, time left and error codes
- Home Assistant through ESPHome's native API, no MQTT broker
- Klipper macros (`DRY_PLA`, `DRY_START TEMP=55 HOURS=4`, ...) and a Mainsail
  power toggle
- Updates over Wi-Fi for the bridge and the dryer. A new dryer firmware installs
  only after someone at the dryer types the code its display shows.

**Status: early.** The bridge and the dryer firmware build and pass their host
tests. Some hardware paths are still unverified, including the whole dryer
update on a real dryer and the ESP32-S3; see
[Still to verify on hardware](esphome/README.md#still-to-verify-on-hardware).

## What you need

- A Sovol SH01 (also sold as Comgrow) with the G24_V2.1 board and an HC32F005
  microcontroller ([pin map](docs/FINDINGS.md#board-pin-map-g24_v21--hc32f005c6pa-tssop20))
- An ESP32-C3 Super Mini (or an ESP32-S3 devkit, not yet tried on a dryer). The
  classic ESP32 doesn't work.
- A 12 V to 5 V buck converter to power the ESP32 from the dryer, and three
  wires to the dryer's HUMID1 header
- Once, for the first dryer flash: a 3.3 V USB-serial adapter (FT232 or similar)
- Home Assistant, or Klipper with Moonraker

## How it works

```mermaid
flowchart LR
  HA[Home Assistant] -- ESPHome native API --> ESP[ESP32 bridge]
  K[Klipper / Moonraker] -- REST, own build only --> ESP
  ESP -- I2C on the HUMID1 header --> HC[Dryer board HC32F005]
  HC --> H[Heater, fan, display, sensors]
  GH[GitHub release] -. update manifest on GitHub Pages .-> ESP
```

The dryer's microcontroller runs SmartSovol's dryer firmware, based on
[Sovol_SH01mod](https://github.com/reziarlleh/Sovol_SH01mod). It still does
all the heating and safety work. It talks to the ESP32 over the I2C bus it
already uses for its humidity sensor ([protocol](docs/PROTOCOL.md)). The ESP32
runs [ESPHome](https://esphome.io/) with the `smartsovol` component, and
carries a copy of the dryer firmware so it can update the dryer
([update design](docs/UPDATE.md)).

## Install

1. **Flash the dryer once over USB.** Back up the stock firmware, then write
   `sovol_sh01_full.bin` from a release (bootloader and firmware). See
   [tools/isp](tools/isp/README.md) and [First install](docs/UPDATE.md#first-install).
   After this, the dryer takes updates from the bridge.
2. **Install the bridge on the ESP32.** Either way works:
   - **Prebuilt:** open the web installer at <https://camr0.github.io/SmartSovol/>
     in Chrome or Edge, plug in the ESP32, press *Install SmartSovol* and enter
     your Wi-Fi. Home Assistant then offers every new release as an update. The
     prebuilt image has no web page or REST API, so it doesn't work with Klipper.
   - **Build it yourself** with ESPHome and your own passwords, which gives you
     everything, including the web page and REST API:
     [esphome/README.md](esphome/README.md#your-own-build).
3. **Wire it up:** three wires to HUMID1 and power from the buck converter.
   Never power the ESP32 from the header's 3.3 V.
   [Wiring](esphome/README.md#wiring).

### Home Assistant

Home Assistant discovers the bridge under *Settings → Devices & services*.
Add it, and the dryer's controls and readings appear. The prebuilt bridge gets
its encryption key from Home Assistant when you add it.
[Entities and details](esphome/README.md#entities).

### Klipper and Mainsail

With a bridge you built yourself, Klipper macros start and stop the dryer, and
Mainsail gets a power toggle. Moonraker talks to the bridge's REST API and
updates the SmartSovol component from Mainsail. See [klipper/README.md](klipper/README.md).

## Updates

Each release is a git tag `vX.Y.Z` with two version numbers: **SmartSovol**
(the bridge image) and the **dryer firmware** it carries, for example
"SmartSovol 0.1.0, dryer firmware 1.1". The dryer firmware's number changes
only when its code changes. [CHANGELOG.md](CHANGELOG.md) lists both.

1. A release puts a new signed bridge image and the web installer on GitHub
   Pages, and attaches the images and dryer firmware to the
   [GitHub release](https://github.com/camr0/SmartSovol/releases).
2. Within 6 hours Home Assistant shows **Bridge firmware** as an update. Install
   it: the bridge downloads the image, checks its signature and restarts. The
   dryer keeps drying meanwhile.
3. If the new bridge carries newer dryer firmware, **Dryer firmware** shows as
   an update. Stop drying and press Install. The dryer restarts into update
   mode and shows a 4-digit code: type it into **Dryer update code**, under
   *Configuration* on the device page. The update writes in about two minutes,
   and the dryer starts the new firmware.

A newer bridge always works with older dryer firmware, so installing the
dryer update is up to you. A bridge you build yourself never updates from
GitHub. Rebuild it from a newer tag and it brings that release's dryer
firmware.

## Safety

- The dryer firmware still owns the heater. It keeps its own limits: 40–70 °C,
  an independent heater-plate NTC cutoff, and an overheat check on the chamber
  sensor. The bridge can only send commands the firmware accepts.
- Losing the network or the bridge doesn't stop a running cycle. The dryer
  finishes on its own timer. Stop it from the panel if you can't reach it.
- Updating the dryer needs the code on its display, generated by the dryer and
  never sent over the wire, so nobody can approve an update remotely. After 3
  wrong codes the dryer refuses updates until you unplug it for a few seconds.
  Updates are refused while drying. [Security model](docs/UPDATE.md#security-model).
- Unplug the dryer from mains before opening it. Check the 12 V tap and set the
  buck converter to 5.0 V with a multimeter before connecting the ESP32.
- Anyone who can reach the bridge with its key or password can start the heater.
  Don't expose it to the internet. The prebuilt image's security model is in
  [esphome/README.md](esphome/README.md#prebuilt-image).

## Repository

| Path | What |
|---|---|
| [`esphome/`](esphome/README.md) | ESP32 bridge: the `smartsovol` component, your-own-build, release and adoption configs |
| [`firmware/hc32/`](firmware/hc32/) | Dryer firmware and bootloader (Sovol_SH01mod base, docs in Russian) |
| [`protocol/`](protocol/) | The dryer ↔ ESP32 wire format, shared by both sides |
| [`klipper/`](klipper/README.md), [`moonraker/`](moonraker/) | Klipper macros and the Moonraker component |
| [`tools/isp/`](tools/isp/README.md) | Back up and flash the HC32 over USB from macOS or Linux |
| [`tools/release/`](tools/release/release.py), [`installer/`](installer/index.html) | Release checks, update manifest, web installer page |
| [`docs/`](docs/) | Findings, protocol, update design |

Every pull request builds and tests the dryer firmware, the bridge (both
configs), the Moonraker component and the tools
([CI](.github/workflows/ci.yml)). A `vX.Y.Z` tag publishes a release
([release workflow](.github/workflows/release.yml)).

## Release setup

Once, by the repository owner:

1. **Signing key.** Create it outside the checkout, with
   `openssl genrsa -out ~/smartsovol-ota-signing-key.pem 3072`, and keep an
   offline backup: without it, every prebuilt bridge needs a USB reflash.
2. **`release` environment.** In *Settings → Environments*, create `release`.
   Under *Deployment branches and tags*, choose *Selected branches and tags*
   and add the tag rule `v*`. Add the key there as the environment secret
   `OTA_SIGNING_KEY`, not as a repository secret. Only the tag build's
   *Bridge image* job can then read it. Manual runs of the release workflow,
   from any branch, are dry runs that sign with a throwaway key.
3. **Pages.** Set *Settings → Pages → Source* to *GitHub Actions*. GitHub
   creates the `github-pages` environment, which admits only the default
   branch. Add the tag rule `v*` to it as well, or the deploy fails. The
   release workflow checks this and says so. Pages needs the repository to be
   public on the free plan.
4. **Tag ruleset.** In *Settings → Rules → Rulesets*, add a tag ruleset for
   `v*` that restricts creations, updates and deletions to you. Anyone who
   can push such a tag runs a build that reads the key. Do this before anyone
   else gets write access.

To release, set `smartsovol_version` in `esphome/packages/smartsovol.yaml`,
add its `CHANGELOG.md` entry, run `python3 tools/release/release.py check`,
and push the tag `vX.Y.Z`. To refresh a release after fixing a setting,
re-run its workflow.

## Credits

- [reziarlleh/Sovol_SH01mod](https://github.com/reziarlleh/Sovol_SH01mod), the
  open replacement firmware for the SH01's HC32F005 (MIT). SmartSovol's dryer
  firmware is built on it, vendored in `firmware/hc32/`.
- [k9ksu/sh01_flasher](https://github.com/k9ksu/sh01_flasher) by Brian Krenzin
  (MIT), the Python HC32F005 UART flasher behind `tools/isp`, included as a
  submodule.
- Prior art: [rcambrj/sovol-dryer-firmware](https://github.com/rcambrj/sovol-dryer-firmware)
  (stock firmware dumps) and [justinh-rahb/DragonWheeze](https://github.com/justinh-rahb/DragonWheeze)
  (an ESP32 add-on that leaves the stock firmware alone). See [docs/FINDINGS.md](docs/FINDINGS.md).
- [ESPHome](https://esphome.io/) and [ESP Web Tools](https://esphome.github.io/esp-web-tools/).

## License

SmartSovol is licensed under the GNU General Public License v3.0
([`LICENSE`](LICENSE)), except for these parts, which keep their own licenses:

- `firmware/hc32/`: MIT, from Sovol_SH01mod (`firmware/hc32/LICENSE.txt`).
  It stays MIT because it links XHSC's driver library, whose terms the GPL
  doesn't allow. `protocol/`, which the dryer firmware includes, is MIT too,
  under the same terms.
- `firmware/hc32/vendor/CMSIS_5/`: Apache 2.0
- `firmware/hc32/vendor/HC32F005_DDL_Rev2.0.0/`: Xiaohua Semiconductor's
  driver library, under XHSC's own terms (see its file headers)
- `third_party/sh01_flasher/`: MIT
