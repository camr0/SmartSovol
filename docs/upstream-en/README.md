> English translation of [README.md](../../firmware/hc32/README.md) from Sovol_SH01mod @ c88a029. The Russian original is authoritative.

# Sovol_SH01mod 1.5.1

Working firmware for the **SOVOL / COMGROW SH01** filament dryer, factory board **G24_V2.1**,
**HC32F005C6PA** microcontroller. Code in C, built with Arm GNU GCC. No MCU replacement is needed.

**The current sources are 1.5.1: a fix to menu controls, flashed and verified byte for byte on
28.10.2026; the owner's check of the controls is pending.** [What changed](../../firmware/hc32/docs/PATCH_1_5_1_RU.md).
The stable release 1.5.0 was confirmed by the owner on 26.10.2026.
[Download release 1.5.0](https://github.com/reziarlleh/Sovol_SH01mod/releases/tag/v1.5.0) ·
[Confirmed baseline](../../firmware/hc32/docs/BASELINE_1_5_0_RU.md).
[1.5.1 controls](USER_GUIDE.md) · [Profiles](PROFILES_1_5.md) ·
[Flashing](FLASHING.md).

## Features

- Temperature 40–70 °C in 5 °C steps.
- Profiles in the order **CUSt, AbS, ASA, HIPS, PA12, PCtG, PEtG, PLA, TPU**.
- M opens the list at CUSt, ▲ scrolls; a short M press in the list keeps the selection,
  M held for 1.5 seconds starts the preset. Preset fan speed is 100%.
- CUSt: M held for 1.5 seconds opens the editor; short M presses cycle
  **TEMP → TIME → FAN → TEMP**, ▲ changes values. M held for 1.5 seconds starts
  drying from any parameter. A short POWER press cancels the menu/draft without applying it.
- CUSt time: 1, 2, 3, 4, 5, 6, 8, 10, 12, 18, 24, 32, 48, 72, 96 hours.
- CUSt fan 10–100% in 10% steps. Browsing and the draft neither change nor
  pause the current drying run; a timeout discards the draft without auto-starting.
- ▲ on the main screen shows the target temperature for 5 seconds.
- An external I²C SHT4x in the chamber is the primary temperature and humidity sensor;
  the built-in AHT20 is used after a confirmed failure of the primary.
- The screen shows only the active sensor; temperature/humidity and remaining time
  alternate automatically every 4 seconds.
- Auto-resume after a power failure during drying, including fan speed.
- **POWER held for 1.5 seconds** cancels the cycle, resets temperature/time to **40 °C / 6 h**,
  and turns off the screen, backlight, LEDs, sound, fan and heater.
  After power returns, the device stays off.
- Errors: POWER blinks, a single two-tone signal sounds when the error appears; a short POWER press
  shows/scrolls the codes for 5 seconds. An error does not permanently cover the normal screen.
- Independent protection via the heater NTC, plus overheat monitoring on the active chamber sensor.

Contents and verification of the new menu: [1.5.0 profiles](PROFILES_1_5.md);
[status and further plans](ROADMAP.md).

## Recommended modifications

[5015 Blower Upgrade by AdvenDrew](https://thangs.com/designer/AdvenDrew/3d-model/5015%20Blower%20Upgrade%20for%202-Spool%20Filament%20Dryer%20%28SOVOL%2FComgrow%29-1093262)
is an option for improving air circulation with a 12-volt 5015 blower.
It is recommended to place the external SHT4x in the chamber, so that regulation and readings
reflect the air next to the spools. [Description and wiring](MODIFICATIONS.md).

## Getting started

For the confirmed stable image, download `Sovol_SH01mod_v1.5.0_windows.zip` from the release and unpack it.
The archive contains HEX/BIN, sources, instructions and utilities. No compiler is needed to flash the
prebuilt HEX. From the unpacked folder in PowerShell:

```powershell
.\tools\fetch_tools.ps1 -ProgrammerOnly
```

Then follow the [flashing instructions](FLASHING.md): check the MCU,
the FT232 connection and 3.3 V power. A normal update preserves the settings journal.
GitHub CLI and a GitHub login are not needed to download the public package.

The current main sources build 1.5.1. To build:

```powershell
.\tools\fetch_tools.ps1
.\tools\build.ps1
.\tools\prepare_host_tests.ps1
.\tools\test.ps1
python -m unittest discover -s tests -p test_readback_tools.py
python .\tools\audit.py
```

Outputs: `build/v1.5.1/sovol_sh01mod_v1_5_1.{hex,bin,elf,map}`.
The patch has been flashed and verified byte for byte; the owner's check is pending. The accepted image
and release 1.5.0 are preserved. The instructions in the stable Windows ZIP apply to its version, 1.5.0.

## Documentation

| Document | Contents |
|---|---|
| [1.5.1 controls](USER_GUIDE.md) | New M/POWER roles and the 1.5 s hold |
| [Patch 1.5.1](../../firmware/hc32/docs/PATCH_1_5_1_RU.md) | Changes, checks and SHA-256 of the built image |
| [1.5.0 profiles](PROFILES_1_5.md) | Approved menu, parameters and checks of the new version |
| [Flashing](FLASHING.md) | FT232, first backup, writing, Upload/readback, verification |
| [Schematic and pinout](HARDWARE.md) | MCU, LCD, buttons, loads, I²C and sensors |
| [Recommended modifications](MODIFICATIONS.md) | 5015 ventilation and primary sensor in the chamber |
| [Tools](TOOLS.md) | Versions, downloading, purpose of the scripts |
| [Development](DEVELOPMENT.md) | Build, tests, memory, CI |
| [1.5.0 working baseline](../../firmware/hc32/docs/BASELINE_1_5_0_RU.md) | Owner acceptance, version contents and SHA-256 |
| [Status](../../firmware/hc32/docs/STATUS_RU.md) / [changelog](../../firmware/hc32/CHANGELOG.md) | Checks and development history |
| [Roadmap](ROADMAP.md) / [sources](../../firmware/hc32/docs/SOURCES_RU.md) | Future features and external projects |
| [Filaments and drying](FILAMENT_DRYING_RESEARCH.md) | 44 types/groups, filtering by 70 °C, rationale for profile selection |

Original code is [MIT](../../firmware/hc32/LICENSE.txt); the XHSC DDL and Arm CMSIS files retain their
own licenses and notices. Physical board dumps, personal logs and old local
experiments are not included in the publication.
