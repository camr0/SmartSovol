#!/usr/bin/env python3
"""Release helpers for .github/workflows/release.yml. Standard library only.

  release.py check [--tag vX.Y.Z]   versions agree; prints the SmartSovol version
  release.py notes                  release notes for that version, from CHANGELOG.md
  release.py site OUT --build CHIP FACTORY OTA [--build ...]
                                    OUT/manifest.json and OUT/firmware/*, for the
                                    web installer and the bridges' update check

One release carries two versions: SmartSovol (the git tag, the ESP image's
project version, in esphome/packages/smartsovol.yaml) and the dryer firmware it
bundles (SMARTSOVOL_FW_MAJOR/MINOR in firmware/hc32/src/config.h). CHANGELOG.md
names both in each heading: "## 0.1.0, dryer firmware 1.1".
"""

import argparse
import hashlib
import json
import re
import shutil
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
PACKAGE = ROOT / "esphome/packages/smartsovol.yaml"
CONFIG_H = ROOT / "firmware/hc32/src/config.h"
CHANGELOG = ROOT / "CHANGELOG.md"
REPO_URL = "https://github.com/camr0/SmartSovol"
HEADING = re.compile(r"^## (\d+\.\d+\.\d+), dryer firmware (\d+\.\d+)$", re.M)


class ReleaseError(Exception):
    pass


def bridge_version():
    match = re.search(r'^\s*smartsovol_version:\s*"(\d+\.\d+\.\d+)"\s*$', PACKAGE.read_text(), re.M)
    if not match:
        raise ReleaseError(f'{PACKAGE.relative_to(ROOT)}: no smartsovol_version: "X.Y.Z"')
    return match.group(1)


def dryer_version():
    text = CONFIG_H.read_text()
    parts = [re.search(rf"^#define SMARTSOVOL_FW_{p} (\d+)$", text, re.M) for p in ("MAJOR", "MINOR")]
    if not all(parts):
        raise ReleaseError(f"{CONFIG_H.relative_to(ROOT)}: no SMARTSOVOL_FW_MAJOR/MINOR")
    return ".".join(m.group(1) for m in parts)


def changelog_section(version):
    """(dryer version named in the heading, body) of the newest entry, which must be version."""
    text = CHANGELOG.read_text()
    headings = list(HEADING.finditer(text))
    if not headings:
        raise ReleaseError('CHANGELOG.md: no "## X.Y.Z, dryer firmware A.B" heading')
    top = headings[0]
    if top.group(1) != version:
        raise ReleaseError(f"CHANGELOG.md: newest entry is {top.group(1)}, not {version}")
    end = headings[1].start() if len(headings) > 1 else len(text)
    return top.group(2), text[top.end():end].strip()


def check(tag=None):
    version = bridge_version()
    if tag is not None and tag != f"v{version}":
        raise ReleaseError(f"tag {tag} doesn't match smartsovol_version {version} (expected v{version})")
    named, _ = changelog_section(version)
    if named != dryer_version():
        raise ReleaseError(f"CHANGELOG.md names dryer firmware {named}, config.h builds {dryer_version()}")
    return version


def title(version):
    return f"SmartSovol {version}, dryer firmware {dryer_version()}"


def notes(version):
    _, body = changelog_section(version)
    return f"""**{title(version)}**

{body}

## Install or update

- **Home Assistant, prebuilt bridge:** the update appears under *Settings → Updates* as
  **Bridge firmware**. If this release brings new dryer firmware, **Dryer firmware** follows
  once the bridge has updated; installing it needs
  someone at the dryer to hold M until flashing starts.
- **New bridge:** use the web installer at https://camr0.github.io/SmartSovol/.
- **Your own build:** check out `v{version}` and build `esphome/smartsovol.yaml`.
- **First dryer flash over USB:** `sovol_sh01_full.bin` (bootloader and firmware), see
  [tools/isp](https://github.com/camr0/SmartSovol/tree/v{version}/tools/isp).
- **Klipper/Moonraker:** update SmartSovol from Mainsail.
"""


def md5(path):
    return hashlib.md5(path.read_bytes()).hexdigest()


def site(out, builds, version):
    """builds: [(chip family, factory bin, ota bin)]. One manifest serves both ESP Web
    Tools (parts) and ESPHome's http_request update (ota), matched by chipFamily."""
    firmware = out / "firmware"
    firmware.mkdir(parents=True, exist_ok=True)
    entries = []
    for chip, factory, ota in builds:
        stem = f"smartsovol-{version}-{chip.lower()}"
        names = {}
        for kind, src in (("factory", Path(factory)), ("ota", Path(ota))):
            if not src.is_file():
                raise ReleaseError(f"{src}: not a file")
            names[kind] = f"firmware/{stem}.{kind}.bin"
            shutil.copyfile(src, out / names[kind])
        entries.append({
            "chipFamily": chip,
            "parts": [{"path": names["factory"], "offset": 0}],
            "ota": {
                "path": names["ota"],
                "md5": md5(out / names["ota"]),
                "summary": title(version),
                "release_url": f"{REPO_URL}/releases/tag/v{version}",
            },
        })
    manifest = {
        "name": "SmartSovol",
        "version": version,
        "home_assistant_domain": "esphome",
        "new_install_prompt_erase": True,
        "builds": entries,
    }
    (out / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")
    return manifest


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = parser.add_subparsers(dest="command", required=True)
    p_check = sub.add_parser("check")
    p_check.add_argument("--tag")
    sub.add_parser("notes")
    p_site = sub.add_parser("site")
    p_site.add_argument("out", type=Path)
    p_site.add_argument("--build", nargs=3, action="append", required=True,
                        metavar=("CHIP", "FACTORY", "OTA"), help="e.g. ESP32-C3 factory.bin ota.bin")
    args = parser.parse_args(argv)
    try:
        version = check(getattr(args, "tag", None))
        if args.command == "check":
            print(version)
        elif args.command == "notes":
            print(notes(version), end="")
        else:
            site(args.out, args.build, version)
    except ReleaseError as err:
        print(f"error: {err}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
