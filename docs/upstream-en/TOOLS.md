> English translation of [docs/TOOLS_RU.md](../../firmware/hc32/docs/TOOLS_RU.md) from Sovol_SH01mod @ c88a029. The Russian original is authoritative.

# Tools and utilities

Flashing a finished release requires Windows 10/11, PowerShell 5.1 or 7, and an FT232 with
3.3 V power and logic levels. Python 3.10+ is needed for the independent readback check.
Building additionally requires Arm GCC; the C tests require Clang. Git is needed for cloning;
GitHub CLI is used by the publisher but is not required by a user of the public release.

## Pinned packages

| Tool | Version / purpose | Download |
|---|---|---|
| Arm GNU Toolchain | 15.3.Rel1, GCC 15.3.1, Cortex-M0+ | `tools/fetch_tools.ps1` |
| LLVM-MinGW | 20261020 UCRT x86_64, Clang 23.1.4, C tests | `tools/prepare_host_tests.ps1` |
| XHSC MCU Programmer | V2.23, ROM ISP over FT232 | `tools/fetch_tools.ps1 -ProgrammerOnly` |
| HC32F005 DDL | Rev2.0.0, the required peripheral sources | Already in `vendor/` |
| Arm CMSIS | 5.9.0, core headers | Already in `vendor/` |

The compilers are pinned for reproducibility of the confirmed HEX/BIN; installing them
does not change the system PATH. The programmer is downloaded from a public attachment of the project.
If needed, the FT232 driver is installed separately from the
[official FTDI VCP page](https://ftdichip.com/drivers/vcp-drivers/).

| Package | Size, bytes | SHA-256 |
|---|---:|---|
| arm-gnu-toolchain-15.3.rel1-mingw-w64-i686-arm-none-eabi.zip | 292045003 | `f1941b026f7a5383cf69ad09640dd4ef3e1479d612fd77c2c24cd820cf5c279d` |
| llvm-mingw-20261020-ucrt-x86_64.zip | 190612575 | `fd5462b7f5d93b2ff981fcd3f9c7e427e47f3203c64ea91c27bcc444eebd74cd` |
| XHSC_ISP_V2.23.zip | 729856 | `2f729500a72fce0e6eacf5be018c2489419bd2cc0623c02a196837bb441501ae` |

XHSC.exe itself is additionally checked before writing:
`c20ca3d4c321e78d2d8059281e2f133821cab0627aaa39ad2021389f3941ff30`.

## Scripts

| File | Action |
|---|---|
| `fetch_tools.ps1` | ARM; `-IncludeProgrammer` adds XHSC, `-ProgrammerOnly` downloads only XHSC; `-VerifyOnly` checks already downloaded archives |
| `prepare_host_tests.ps1` | Download, check and prepare Clang; `-VerifyOnly` checks the archive and the installed contents |
| `build.ps1` | Build HEX/BIN/ELF/MAP into the folder for the version from config.h |
| `test.ps1` | Nine C test suites with a peripheral model |
| `audit.py` | Static audit of the built HEX/BIN/ELF/MAP, vectors and journal boundary |
| `check_hex_storage.ps1` | HEX syntax/checksums and prohibition of writing into the journal |
| `flash.ps1` | Page erase/blank/program/verify via the pinned XHSC; `-DryRun` does not open COM |
| `open_programmer.ps1` | Opens the configured GUI in a separate session with the correct working folder; `-Readback` prepares a read of the whole Flash, `-PrepareOnly` does not open the GUI/COM |
| `package_release.py` | Publisher package from a clean Git: tracked files only, pinned firmware/tool and SHA-256 |
| `verify_readback.py` | Independent check of read-back HEX/BIN, byte-for-byte match of the application, padding and journal CRC; does not use COM |

`open_programmer.ps1` does not press Upload or Execute. The working folder is set explicitly,
so that XHSC saves Config.xml next to its session copy rather than in the system
launch folder. MCU/speed are fixed: family HC32L110x6xx/HC32F005x6xx,
index 33, baud 115200/index 3; Flash 32 KiB, 512-byte pages.

Keep all sessions, readbacks and board reports in the ignored `hardware-local/`.
Detailed steps: [FLASHING.md](FLASHING.md).
