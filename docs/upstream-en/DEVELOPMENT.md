> English translation of [docs/DEVELOPMENT_RU.md](../../firmware/hc32/docs/DEVELOPMENT_RU.md) from Sovol_SH01mod @ c88a029. The Russian original is authoritative.

# Development and verification

The current sources are 1.5.1, factory G24_V2.1 / HC32F005C6PA. The controls patch
has been built and tested on a PC, not yet flashed; [description](../../firmware/hc32/docs/PATCH_1_5_1_RU.md).
The confirmed stable baseline is 1.5.0 of 26.10.2026.
To flash a prebuilt image use [FLASHING.md](FLASHING.md),
for versions/packages see [TOOLS.md](TOOLS.md).

## Building from source

Windows PowerShell 5.1/7, Python 3.10+, Arm GNU GCC 15.3.1. The project does not require
the factory BIN: the application sources and the necessary DDL/CMSIS are included in Git.

```powershell
.\tools\fetch_tools.ps1
.\tools\build.ps1
.\tools\prepare_host_tests.ps1
.\tools\test.ps1
python -m unittest discover -s tests -p test_readback_tools.py
python .\tools\audit.py
```

The version is in `src/config.h`. Outputs go to `build/v1.5.1/`. The build does not access any COM port.
Compilers are installed locally in `toolchain/` and `.tools/`; PATH is not changed.
Archives and prepared tools can be checked without downloading/installing:

```powershell
.\tools\fetch_tools.ps1 -IncludeProgrammer -VerifyOnly
.\tools\prepare_host_tests.ps1 -VerifyOnly
```

## Checks

Nine C test suites compile the real code: actuators, controller, sensor,
dual_sensor, sensor_timing, bus, lcd, storage, resume. They cover all profiles, separate CUSt drafts,
cancellation and power failure on every page, 1–5 and 96 hours, the 5 s target view,
debounce/M/POWER 1.5 s, blinking/error viewing, all fan duty cycles,
the two-tone signal, interrupted Flash writes/erases, compatibility with old
records and controller recovery from the journal. sensor_timing models 1–25 ms
transfers, waiting after ACK, readiness NACK and CRC with a consumed response.

The Python suite checks the offline utility: full HEX/BIN, truncated files,
HEX gaps/duplicates, checksums, wrong application, padding, journal CRC,
the immutable area and comparison of two original copies.

The ARM audit checks the format/consistency of HEX/BIN/ELF, the vectors, the strong SysTick,
Flash/RAM, the version, profile names/parameters and both duration code orderings. This is a static audit; device acceptance is recorded
separately in STATUS_RU.md. CI repeats the build/tests/audit and requires the pinned
SHA-256 of HEX/BIN. When publishing, instructions/utilities are updated without changing the
confirmed binary.

## Flash and local data

The application is only below 0x7000. The journal is the last 4 KiB, eight sectors of 512
bytes, 25 records per sector. The linker, HEX check and audit enforce the boundary.
Page erase preserves the journal, chip erase deletes it. [Format](PERSISTENCE.md).

Unpacked tools, build, .repowise and hardware-local are excluded from Git.
Do not include physical dumps, factory backups or session logs in a release.
The distribution of a finished release contains the Git sources, the confirmed artifacts and the
pinned XHSC archive. The large compilers are downloaded separately and checked by SHA-256.

## Publishing

After owner acceptance, a clean commit and successful CI, the publisher runs
`python tools/package_release.py --owner-confirmed-on YYYY-MM-DD --ci-url URL`.
The package is created in `build/release/v<версия>/`: sources, a Windows ZIP with the prebuilt
image and the XHSC archive, separate artifacts/instructions, a manifest and SHA256SUMS.
The pinned firmware hashes, the audit sources and the contents of the release folder are checked.
Dumps and untracked files are not added. The SHA/contents check must be repeated
after uploading the attachments to GitHub. The acceptance of 1.5.0 is recorded in
[BASELINE_1_5_0_RU.md](../../firmware/hc32/docs/BASELINE_1_5_0_RU.md); the package corresponds to tag v1.5.0.
A 1.5.x patch requires separate verification of the changed code and owner acceptance.
Images of an accepted version are not silently replaced.
