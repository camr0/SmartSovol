#!/usr/bin/env python3
"""
Save the dryer's whole 32 KiB flash. Never erases or writes.

    python backup.py /dev/cu.usbserial-XXXX stock.bin   # also writes stock.hex
"""
import argparse
import hashlib
import os
import sys

from isp import FLASH_SIZE, IspError, Programmer, vector_table_error, write_ihex


def main() -> None:
    ap = argparse.ArgumentParser(description="Back up a Sovol SH01's flash (read only).")
    ap.add_argument("port", help="serial port, e.g. /dev/cu.usbserial-XXXX")
    ap.add_argument("out", help="output .bin; an .hex is written next to it")
    args = ap.parse_args()

    hex_path = os.path.splitext(args.out)[0] + ".hex"
    if hex_path == args.out:
        sys.exit("OUT must be the .bin name, not .hex")
    for path in (args.out, hex_path):
        if os.path.exists(path):
            sys.exit(f"{path} already exists; refusing to overwrite a backup")

    prog = Programmer(args.port)
    try:
        prog.connect()
        protected = prog.is_protected()
        passes = []
        for number in (1, 2):
            print(f"Reading flash, pass {number} of 2 (about 40 s)...")
            passes.append(prog.read_flash(0, FLASH_SIZE))
        image = passes[0]
        if passes[1] != image:
            sys.exit("error: the two reads differ; nothing saved. Check wiring and retry.")
        if prog.sum16(0, FLASH_SIZE) != sum(image) & 0xFFFF:
            sys.exit("error: read data does not match the chip's own checksum; nothing saved.")
    except IspError as e:
        sys.exit(f"error: {e}")
    finally:
        prog.close()

    problem = vector_table_error(image)
    if problem:
        sys.exit(f"error: this does not look like firmware ({problem}); nothing saved.\n"
                 f"Protection flag: {'SET' if protected else 'clear'}. DO NOT erase the chip.")
    with open(args.out, "xb") as f:
        f.write(image)
    write_ihex(hex_path, image)
    print(f"Saved {args.out} and {hex_path} ({len(image)} bytes)")
    print(f"SHA-256 {hashlib.sha256(image).hexdigest()}")
    if protected:
        print("WARNING: the chip reports read protection. Do not trust this backup or erase\n"
              "the chip until you have checked the file.", file=sys.stderr)
        sys.exit(2)


if __name__ == "__main__":
    main()
