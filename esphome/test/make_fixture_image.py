#!/usr/bin/env python3
"""Writes a stand-in HC32 app binary for builds and tests without the real one.

Random bytes with a valid sh01b_app_info_t at 0xC0 (protocol/sh01_boot.h).
  python3 esphome/test/make_fixture_image.py OUT [--size N] [--version 1.1]
"""

import argparse
import random
import struct

INFO_OFFSET = 0xC0
INFO_MAGIC = 0x57465353  # "SSFW"

parser = argparse.ArgumentParser()
parser.add_argument("out")
parser.add_argument("--size", type=int, default=20000, help="bytes, up to 0x5600")
parser.add_argument("--version", default="1.1", help="major.minor")
args = parser.parse_args()

major, minor = (int(v) for v in args.version.split("."))
data = bytearray(random.Random(args.size).randbytes(args.size))
data[INFO_OFFSET : INFO_OFFSET + 8] = struct.pack("<IBBxx", INFO_MAGIC, major, minor)
with open(args.out, "wb") as f:
    f.write(data)
