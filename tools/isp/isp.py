"""
The RAM shim commands that third_party/sh01_flasher does not implement,
on top of its HC32Programmer. Importing this needs the submodule checked out.
"""
from __future__ import annotations
import os
import struct
import sys
from typing import Callable, Optional

FLASHER = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "third_party", "sh01_flasher")
sys.path.insert(0, FLASHER)

from hc32isp import HC32Programmer, IspError, checksum8, with_checksum  # noqa: E402
from hexpatch import write_ihex  # noqa: E402,F401  (re-exported for backup.py)

SHIM_PATH = os.path.join(FLASHER, "m_flash.hc005")
FLASH_SIZE = 0x8000
APP_INFO_OFFSET, APP_INFO_MAGIC = 0xC0, 0x57465353  # protocol/sh01_boot.h
READ_PAGE = 256
MAX_BLOCK = 512  # the shim's frame buffer holds 512 data bytes

# Subcommands (second byte of a 0x49 frame), from the shim's dispatch table at
# 0x200006D4. 0x09 locks the chip and is deliberately absent.
CMD_ERASE_CHIP = 0x02
CMD_WRITE = 0x04
CMD_READ = 0x05
CMD_SUM16 = 0x06
CMD_BLANK_CHECK = 0x07
CMD_PROTECT_STATUS = 0x08


def vector_table_error(image: bytes) -> Optional[str]:
    """Why `image` cannot be a bootable HC32F005 flash image, or None."""
    if not 8 <= len(image) <= FLASH_SIZE:
        return f"size is {len(image)} bytes, expected 8..{FLASH_SIZE}"
    if len(image) >= APP_INFO_OFFSET + 4 and \
            struct.unpack_from("<I", image, APP_INFO_OFFSET)[0] == APP_INFO_MAGIC:
        return "this is the app the bootloader starts at 0x1800; flash sovol_sh01_full.bin"
    stack, reset = struct.unpack_from("<II", image)
    if not (0x20000000 < stack <= 0x20001000 and stack % 4 == 0):
        return f"initial stack pointer 0x{stack:08X} is not in RAM"
    if not (reset & 1 and reset < len(image)):
        return f"reset vector 0x{reset:08X} does not point into the image"
    return None


class Programmer(HC32Programmer):
    """Every shim reply is checked for status and checksum."""

    def connect(self):
        """Open the port, enter the ROM bootloader and start the RAM shim."""
        with open(SHIM_PATH, "rb") as f:
            shim = f.read()
        self.open()
        self.reset_mcu()
        self.handshake()
        self.download_shim(shim)

    def _command(self, cmd: int, address: int = 0, length: int = 0, data: bytes = b""):
        """Send one shim frame; return (address, data) from the reply."""
        self._write(with_checksum(struct.pack("<BBIH", 0x49, cmd, address, length) + data))
        head = self._read(8)
        _, status, reply_address, reply_length = struct.unpack("<BBIH", head)
        what = f"command 0x{cmd:02X} at 0x{address:08X}"
        if head[0] != 0x49 or reply_length > MAX_BLOCK:
            raise IspError(f"{what}: bad reply header {head.hex()}")
        rest = self._read(reply_length + 1)
        if checksum8(head + rest[:-1]) != rest[-1]:
            raise IspError(f"{what}: reply checksum mismatch")
        if status != 0:
            raise IspError(f"{what}: shim status {status}")
        return reply_address, rest[:-1]

    def erase_chip(self):
        self.log("Erasing chip...")
        self._command(CMD_ERASE_CHIP)

    def blank_check_segment(self, address: int, page_size: int = 512):
        # The upstream method never looks at the result byte, so it cannot fail.
        first_dirty, result = self._command(CMD_BLANK_CHECK, address, 4, struct.pack("<I", page_size))
        if result != b"\x01":
            raise IspError(f"blank check failed at 0x{first_dirty:08X}")

    def write_page(self, address: int, data: bytes):
        self._command(CMD_WRITE, address, len(data), data)

    def read_flash(self, address: int, length: int, page_size: int = READ_PAGE,
                   progress: Optional[Callable[[int, int], None]] = None) -> bytes:
        if not 1 <= page_size <= MAX_BLOCK:
            raise ValueError(f"page_size must be 1..{MAX_BLOCK}")
        out = bytearray()
        while len(out) < length:
            start = address + len(out)
            want = min(page_size, length - len(out))
            echoed, data = self._command(CMD_READ, start, want)
            if echoed != start or len(data) != want:
                raise IspError(f"read at 0x{start:08X}: got {len(data)} bytes for 0x{echoed:08X}")
            out += data
            if progress:
                progress(len(out), length)
        return bytes(out)

    def sum16(self, address: int, length: int) -> int:
        """16-bit byte sum of a flash range, computed on the chip."""
        _, data = self._command(CMD_SUM16, address, 4, struct.pack("<I", length))
        return int.from_bytes(data, "little")

    def is_protected(self) -> bool:
        """True if the vendor tool's "encrypt" lock byte is set."""
        _, data = self._command(CMD_PROTECT_STATUS)
        return data != b"\x00"
