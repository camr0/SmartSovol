# Backup and raw flashing over the ROM bootloader

Needs the `third_party/sh01_flasher` submodule
(`git submodule update --init`). Wiring is in its README: adapter at 3.3 V,
TXD to SWDIO, RXD to SWDCK, RTS to NRST, dryer unplugged from mains.

On macOS or Linux, from this directory:

    python3 -m venv .venv && .venv/bin/pip install -r requirements.txt
    .venv/bin/python backup.py /dev/cu.usbserial-XXXX stock.bin      # read only
    .venv/bin/python flash_bin.py /dev/cu.usbserial-XXXX image.bin   # erase, write, verify

`backup.py` reads all 32 KiB twice, requires the two reads and the chip's own
16-bit sum to agree, writes `stock.bin` and `stock.hex`, and prints the SHA-256.
It never erases or writes, and it refuses to overwrite an existing file. Keep a
copy of the backup outside the repository (`*.bin` is git-ignored).
`flash_bin.py PORT stock.bin` restores it.

`backup.py` saves nothing if the data has no valid vector table (for example all
`FF` or `00`), and exits with status 2 if the chip's protection flag is set. How
the chip behaves when protected has not been tested. Do not erase a chip whose
backup failed.

Tests: `python3 -m unittest` (no hardware, no pyserial).

## Where the commands come from

The dispatch table of `m_flash.hc005` (base `0x20000000`, table at
`0x200006D4`). Read is `0x05`, handled at `0x200000C8`, and is the one frame
whose length field has no data behind it (`0x2000038E`).
[homemcu/hc32l110-serial-boot](https://github.com/homemcu/hc32l110-serial-boot)
reads flash with the same shim and subcommand. Subcommand `0x09` locks the chip.

The upstream `cli.py` and `gui.py` blank check ignores the result byte, so it
passes on a dirty page. `Programmer` here checks it.
