> English translation of [docs/FLASHING_RU.md](../../firmware/hc32/docs/FLASHING_RU.md) from Sovol_SH01mod @ c88a029. The Russian original is authoritative.

# Flashing via FT232

Instructions for the factory board **G24_V2.1 / HC32F005C6PA**. The ROM bootloader uses
UART on the pins labelled SWDIO/SWDCK; here this is not the SWD protocol.
Stable, hardware-confirmed release:
[v1.5.0](https://github.com/reziarlleh/Sovol_SH01mod/releases/tag/v1.5.0).
The version was flashed, verified byte for byte and confirmed by the owner on 26.10.2026.
The examples below apply to the stable **1.5.0** package. The current main
sources build **1.5.1**, flashed and verified byte for byte on 28.10.2026; [patch contents](../../firmware/hc32/docs/PATCH_1_5_1_RU.md).
For it, explicitly select `build/v1.5.1/sovol_sh01mod_v1_5_1.hex`. Without
-HexFile the script always takes the version from the current config.h.

## Package and wiring

Unpack `Sovol_SH01mod_v1.5.0_windows.zip` into an ordinary writable folder.
It contains the sources, the project tools and a prebuilt image in `build/v1.5.0/`.
No compiler is needed to flash the prebuilt HEX. In PowerShell from the project folder:

```powershell
.\tools\fetch_tools.ps1 -ProgrammerOnly
```

The download is public; no GitHub login or gh is needed. Select the actual **USB Serial
Port** of the FT232 in Device Manager; COM4 below is an example, a Bluetooth COM port will not work.
If the FT232 is missing: [FTDI VCP driver](https://ftdichip.com/drivers/vcp-drivers/).

Before connecting the FT232, physically disconnect the stock 12 V. The board is powered from
the FT232 at 3.3 V; the TX/DTR output levels must also be 3.3 V.

| FT232 | Board header |
|---|---|
| 3.3 V | 3V3 |
| GND | GND |
| TX | SWDIO / P27 |
| RX | SWDCK / P31 |
| DTR | NRST / RESETB |

The assignments were checked on this board variant; cross-check: [HARDWARE.md](HARDWARE.md).

## Before replacing the factory firmware for the very first time

Once, save the factory Flash with two independent full reads:

```powershell
.\tools\open_programmer.ps1 -ComPort COM4 -Readback
```

In the GUI check HC32L110x6xx/HC32F005x6xx, 115200, the FT232 COM port and FlashSize **32K**.
The **Hex File field is empty**, the operation checkboxes are unchecked. Press **Upload** and save
the result to `hardware-local/factory-1.hex`. Repeat the read into `factory-2.hex`.

In XHSC V2.23, **Upload reads MCU → PC**. With an empty Hex File, all 32 KiB are read.
Red messages about an empty/invalid HEX before the full-read line relate to
range selection; the operation should finish with a successful read, then a save.
**Execute** performs the selected Erase/Program/Verify; that is a different button.

```powershell
python .\tools\verify_readback.py .\hardware-local\factory-1.hex --compare-copy .\hardware-local\factory-2.hex --report .\hardware-local\factory-check.json
```

The check requires two complete, matching images with no gap filling.
Keep them locally, separate from releases. A normal update does not require a new factory
backup: the previously saved original remains the original.

## Writing

Close the GUI before running the CLI so that the COM port is free. You can first check the
configuration without connecting to the port:

```powershell
.\tools\flash.ps1 -ComPort COM4 -DryRun
```

Then write the prebuilt image:

```powershell
.\tools\flash.ps1 -ComPort COM4
```

By default, the HEX of the version in `src/config.h` is used. To select explicitly:

```powershell
.\tools\flash.ps1 -ComPort COM4 -HexFile .\build\v1.5.0\sovol_sh01mod_v1_5_0.hex
```

**Page Erase**, Blank Check, Program and Verify are applied. The journal `0x7000..0x7FFF`
is not part of the image and is not erased. Do not use Chip Erase for a normal update.

| Version | Bytes | Pages | Expected Verify |
|---|---:|---:|---|
| 1.4.1, confirmed | 13132 | 26 | 0x787F |
| 1.5.0, stable, confirmed | 13400 | 27 | 0xAB35 |
| 1.5.1, flashed and verified byte for byte | 13424 | 27 | 0xB8AE |

For 1.5.0 the checksum 0xAB35 was also obtained during physical flashing on 26.10.2026;
an independent full read then confirmed the image byte for byte. For 1.5.1, Verify
0xB8AE and an independent full read were confirmed on 28.10.2026. The owner's check of the
controls is still pending; the stable release remains 1.5.0.
The script requires a fresh Program success and Verify match with the correct checksum;
an exit code of 0 alone is not enough. The session is saved in `hardware-local/isp-sessions/`.

If you need a visible programmer instead of the CLI:

```powershell
.\tools\open_programmer.ps1 -ComPort COM4
```

The write configuration is prepared, but the action is performed by the user with the
Execute button. Do not run the GUI and CLI at the same time. Use this launcher
so that the working folder and Config.xml are writable.

## Independent verification read after writing

```powershell
.\tools\open_programmer.ps1 -ComPort COM4 -Readback
```

Press Upload and save the new full image as `hardware-local/after-1.5.0.hex`.
This is a check of the write result, not a repeat factory backup.

```powershell
python .\tools\verify_readback.py .\hardware-local\after-1.5.0.hex --application .\build\v1.5.0\sovol_sh01mod_v1_5_0.hex --report .\hardware-local\after-1.5.0-check.json
```

The utility checks coverage of all 32768 bytes, that the application matches, FF in the tail
of the last page, and the CRC/validity of journal records. HEX and raw BIN are supported.
The report is created as a new file. If you have a previous full read, add
`--previous путь-к-предыдущему.hex`: the area outside the application/journal will be compared.
The journal does not have to match an old snapshot: it changes during drying.

Close the programmer, disconnect the FT232, and only then apply the stock 12 V.
If RUN is saved, the cycle will continue after the sensor check. A manual POWER hold of
2 seconds in 1.5.0 (1.5 seconds in 1.5.1) cancels the cycle, restores 40 °C/6 h
and keeps OFF after power is removed.
Controls and errors: [USER_GUIDE.md](USER_GUIDE.md).

On a connection error, check the USB Serial Port, common ground, TX/RX, DTR/NRST,
3.3 V, and that no other process has the COM port open. Before retrying the write,
save the log of the failed session and find the cause; do not change the MCU profile at random.
