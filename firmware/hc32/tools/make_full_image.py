#!/usr/bin/env python3
"""Join bootloader and app into one image for the first install over ISP.

    make_full_image.py sovol_sh01_boot.bin sovol_sh01_app.bin sovol_sh01_full.bin

Layout (docs/UPDATE.md): bootloader at 0, 0xFF up to SH01B_APP_BASE, the app,
0xFF up to SH01B_RECORD_BASE, then the committed app record. Addresses and
magics come from protocol/sh01_boot.h.
"""
import re
import struct
import sys
import zlib
from pathlib import Path

HEADER = Path(__file__).resolve().parents[3] / "protocol" / "sh01_boot.h"


def constants():
    found = re.findall(r"#define\s+(SH01B_\w+)\s+(0x[0-9A-Fa-f]+|\d+)u\b", HEADER.read_text())
    return {name: int(value, 0) for name, value in found}


def main() -> None:
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    c = constants()
    boot = Path(sys.argv[1]).read_bytes()
    app = Path(sys.argv[2]).read_bytes()
    if len(boot) > c["SH01B_APP_BASE"]:
        sys.exit(f"bootloader is {len(boot)} bytes, limit {c['SH01B_APP_BASE']}")
    if not 0 < len(app) <= c["SH01B_APP_MAX"]:
        sys.exit(f"app is {len(app)} bytes, limit {c['SH01B_APP_MAX']}")
    info = c["SH01B_INFO_OFFSET"]
    if struct.unpack_from("<I", app, info)[0] != c["SH01B_INFO_MAGIC"]:
        sys.exit(f"{sys.argv[2]} has no app info at +0x{info:X}: not linked for the bootloader")
    record = struct.pack("<4I", c["SH01B_RECORD_MAGIC"], len(app), zlib.crc32(app),
                         c["SH01B_RECORD_MAGIC"] ^ 0xFFFFFFFF)
    image = (boot.ljust(c["SH01B_APP_BASE"], b"\xff") + app).ljust(c["SH01B_RECORD_BASE"], b"\xff")
    image += record
    Path(sys.argv[3]).write_bytes(image)
    print(f"{sys.argv[3]}: {len(image)} bytes (boot {len(boot)}, app {len(app)}, "
          f"CRC-32 0x{zlib.crc32(app):08X})")


if __name__ == "__main__":
    main()
