> English translation of [docs/ROADMAP_RU.md](../../firmware/hc32/docs/ROADMAP_RU.md) from Sovol_SH01mod @ c88a029. The Russian original is authoritative.

# Development status and support

## Current final functionality

**1.5.0** was confirmed by the owner on 26.10.2026 and is accepted as the stable baseline.
[Contents and SHA-256](../../firmware/hc32/docs/BASELINE_1_5_0_RU.md), [controls](USER_GUIDE.md),
[release v1.5.0](https://github.com/reziarlleh/Sovol_SH01mod/releases/tag/v1.5.0).
Previous versions remain in the history and releases.

Ready: temperature 40–70 °C, durations 1–96 h from the selected list,
fan 10–100%, profiles CUSt/AbS/ASA/HIPS/PA12/PCtG/PEtG/PLA/TPU,
auto-resume, external SHT4x with AHT20 backup, independent NTC,
screen alternation, target view, diagnostics and POWER with reset/saving of OFF.

The menu and numeric profile parameters have been approved and implemented.
The [research on 44 types/groups](FILAMENT_DRYING_RESEARCH.md) remains a reference;
the chamber limit is 70 °C, special compositions use CUSt.

## Patch 1.5.1

On 27.10.2026 the owner requested a change to the controls: short M presses cycle
through the CUSt parameters and do not close the profile list; holding M starts from any
parameter. A short POWER press in a menu cancels the selection/draft; on the main screen
it keeps its diagnostics function. The common M/POWER hold was shortened to 1.5 s.
[1.5.1](../../firmware/hc32/docs/PATCH_1_5_1_RU.md) was flashed and verified byte for byte on 28.10.2026;
the owner's check of the new controls remains.
The stable release remains 1.5.0.

## Support

At the owner's direct instruction, the current development phase is complete. New features
and expansion of the profile list are not currently planned. If bugs are found,
separate **1.5.x** patches will be prepared with a description of the problem, the necessary checks
and owner acceptance. The confirmed 1.5.0 image is not silently replaced.

## Previously proposed ideas

- Store the last short-lived error and the sensor source for diagnostics.
- Monitor the expected temperature rise while the heater is on;
  choose thresholds based on actual warm-up. Reference idea:
  [Marlin thermal protection](https://marlinfw.org/docs/features/thermal_protection.html).

These ideas have not been implemented or approved and are not an active work plan.
