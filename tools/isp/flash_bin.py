#!/usr/bin/env python3
"""
Erase the chip, write a raw image at address 0, read it back and reboot.

    python flash_bin.py /dev/cu.usbserial-XXXX firmware.bin

Take a backup with backup.py first; the erase is not reversible.
"""
import argparse
import sys

from isp import IspError, Programmer, vector_table_error


def main() -> None:
    ap = argparse.ArgumentParser(description="Flash a raw .bin to a Sovol SH01 and verify it.")
    ap.add_argument("port", help="serial port, e.g. /dev/cu.usbserial-XXXX")
    ap.add_argument("image", help="raw binary linked at 0x00000000, at most 32 KiB "
                                  "(SmartSovol: firmware/hc32/build/sovol_sh01_full.bin)")
    args = ap.parse_args()

    with open(args.image, "rb") as f:
        image = f.read()
    problem = vector_table_error(image)
    if problem:
        sys.exit(f"refusing to flash {args.image}: {problem}")

    prog = Programmer(args.port)
    try:
        prog.connect()
        prog.erase_chip()
        prog.blank_check_full()
        print(f"Writing {len(image)} bytes...")
        prog.write_binary(0, image)
        print("Reading back...")
        written = prog.read_flash(0, len(image))
        if written != image:
            bad = next(i for i, (a, b) in enumerate(zip(written, image)) if a != b)
            sys.exit(f"error: verify failed at 0x{bad:04X}; not rebooting. Run this command again.")
        print("Verify OK")
        prog.reboot_to_app()
    except IspError as e:
        sys.exit(f"error: {e}")
    finally:
        prog.close()


if __name__ == "__main__":
    main()
