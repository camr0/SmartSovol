"""Run from this directory: python -m unittest  (no hardware, no pyserial needed)"""
import contextlib
import io
import os
import struct
import sys
import tempfile
import types
import unittest
from unittest import mock

sys.modules.setdefault("serial", types.SimpleNamespace(
    Serial=None, EIGHTBITS=8, PARITY_NONE="N", STOPBITS_ONE=1))

import backup
import flash_bin
import isp
import hc32isp  # from the submodule, on sys.path once isp is imported
from hexpatch import parse_ihex

STOCK = struct.pack("<II", 0x20001000, 0xC1) + bytes(range(256)) * 4


class FakeChip:
    """Serial port with a ROM bootloader and RAM shim behind it, per the shim disassembly."""

    def __init__(self, flash=STOCK, protected=False, flaky=False, bad_write=False):
        self.flash = bytearray(flash.ljust(isp.FLASH_SIZE, b"\xff"))
        self.protected, self.flaky, self.bad_write = protected, flaky, bad_write
        self.commands, self.rx, self.boot_steps, self.is_open = [], bytearray(), 0, False

    def open(self):
        self.is_open = True

    def close(self):
        self.is_open = False

    def reset_input_buffer(self):
        self.rx.clear()

    def reset_output_buffer(self):
        pass

    def read(self, n):
        out, self.rx[:] = bytes(self.rx[:n]), self.rx[n:]
        return out

    def write(self, data):
        if data.startswith(b"\x18\xff"):
            self.boot_steps = 0
            self.rx += b"\x11"
        elif self.boot_steps < 3:  # shim header, shim body, start
            self.rx += bytes(11) if self.boot_steps == 2 else b"\x01"
            self.boot_steps += 1
        else:
            self.frame(data)

    def frame(self, frame):
        _, cmd, address, length = struct.unpack_from("<BBIH", frame)
        assert frame[-1] == sum(frame[:-1]) & 0xFF
        assert len(frame) == 9 + (0 if cmd == 5 else length)
        data, out, end = frame[8:-1], b"", address
        self.commands.append(cmd)
        if cmd == 2:
            self.flash[:] = b"\xff" * len(self.flash)
        elif cmd == 4:
            self.flash[address:address + length] = data
            if self.bad_write:
                self.flash[address] ^= 1
        elif cmd == 5:
            out = bytes(self.flash[address:address + length])
            if self.flaky and address == 0 and self.commands.count(5) > 1:
                out = bytes([out[0] ^ 1]) + out[1:]
        elif cmd in (6, 7):
            part = self.flash[address:address + struct.unpack("<I", data)[0]]
            blank = part == b"\xff" * len(part)
            out = struct.pack("<H", sum(part) & 0xFFFF) if cmd == 6 else bytes([blank])
        elif cmd == 8:
            out = bytes([self.protected])
        reply = struct.pack("<BBIH", 0x49, 0, end, len(out)) + out
        self.rx += reply + bytes([sum(reply) & 0xFF])


def run(tool, chip, *args):
    """Run a CLI against the fake chip; return its exit status (None = success)."""
    with mock.patch.object(hc32isp.serial, "Serial", lambda: chip), \
            mock.patch.object(hc32isp.time, "sleep"), \
            mock.patch.object(sys, "argv", ["tool", "PORT", *args]), \
            contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()):
        try:
            tool.main()
        except SystemExit as e:
            return e.code
    return None


class Tools(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.path = lambda name: os.path.join(directory.name, name)

    def test_backup_saves_full_flash_without_erasing_or_writing(self):
        chip = FakeChip()
        self.assertIsNone(run(backup, chip, self.path("stock.bin")))
        with open(self.path("stock.bin"), "rb") as f:
            saved = f.read()
        self.assertEqual(saved, bytes(chip.flash))
        self.assertEqual(parse_ihex(self.path("stock.hex")), saved)
        self.assertEqual(set(chip.commands), {5, 6, 8})
        self.assertIn("already exists", run(backup, FakeChip(), self.path("stock.bin")))

    def test_backup_refuses_untrustworthy_reads(self):
        cases = {
            "reads differ": FakeChip(flaky=True),
            "masked as blank": FakeChip(flash=b""),
            "masked as zeros": FakeChip(flash=bytes(isp.FLASH_SIZE), protected=True),
        }
        for name, chip in cases.items():
            with self.subTest(name):
                self.assertTrue(run(backup, chip, self.path(name + ".bin")))
                self.assertFalse(os.path.exists(self.path(name + ".bin")))

    def test_backup_of_protected_chip_exits_nonzero(self):
        self.assertEqual(run(backup, FakeChip(protected=True), self.path("p.bin")), 2)

    def test_flash_bin(self):
        image = STOCK[:8] + b"new firmware" * 20
        app = image[:0xC0] + struct.pack("<I", isp.APP_INFO_MAGIC) + image[0xC4:]
        cases = [
            # name, image, chip, succeeds, erased
            ("good", image, FakeChip(), True, True),
            ("verify mismatch", image, FakeChip(bad_write=True), False, True),
            ("too big", image.ljust(isp.FLASH_SIZE + 1, b"\0"), FakeChip(), False, False),
            ("not firmware", b":020000040000FA\n", FakeChip(), False, False),
            ("app without bootloader", app, FakeChip(), False, False),
        ]
        for name, data, chip, succeeds, erased in cases:
            with self.subTest(name):
                with open(self.path(name), "wb") as f:
                    f.write(data)
                self.assertEqual(run(flash_bin, chip, self.path(name)) is None, succeeds)
                self.assertEqual(2 in chip.commands, erased)
                if succeeds:
                    self.assertEqual(chip.flash[:len(data)], data)

    def test_blank_check_reports_a_dirty_page(self):
        prog = isp.Programmer.__new__(isp.Programmer)
        prog.ser, prog.ser.boot_steps = FakeChip(), 3
        with self.assertRaises(isp.IspError):
            prog.blank_check_segment(0)


if __name__ == "__main__":
    unittest.main()
