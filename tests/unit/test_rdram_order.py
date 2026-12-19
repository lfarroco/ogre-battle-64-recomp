"""Byte order of the RDRAM dump writers, as `tools/rdram.py` reads them.

Measured in session 226 on the army name "Blue Knights" at 0x80196A78:

| writer                                   | file bytes at 0x196A78 | order |
|------------------------------------------|------------------------|-------|
| `OGRE_RAM_KEY` full image (ram_key.cpp)  | 42 6C 75 65 ("Blue")   | ROM   |
| console `dump` (write_rdram_image)       | 65 75 6C 42 ("eulB")   | host  |
| console `snap` .bin (write_rdram_image)  | 65 75 6C 42            | host  |
| `OGRE_DUMP_RDRAM` exit dump (fwrite)     | 65 75 6C 42            | host  |

`tools/rdram.py` detects the order from `jr $ra` in the code region and
normalises a host-order image, so every writer reads the same guest word.
These fixtures build both layouts and require the same answers.
"""

from __future__ import annotations

import importlib.util
import os
import tempfile
import unittest
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parents[2]
SPEC = importlib.util.spec_from_file_location("rdram", ROOT / "tools" / "rdram.py")
rdram = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(rdram)

SIZE = 0x200000
NAME_OFF = 0x196A78
NAME = b"Blue Knights"


def rom_order_image() -> bytes:
    """A ROM-order image: code with `jr $ra`, and the army name at 0x80196A78."""
    data = bytearray(SIZE)
    for i in range(0x1000, 0x40000, 0x40):
        data[i:i + 4] = bytes.fromhex("03E00008")
    data[NAME_OFF:NAME_OFF + len(NAME)] = NAME
    return bytes(data)


def host_order_image() -> bytes:
    """The same memory as a little-endian host writes it (each word reversed)."""
    return rdram.swap_words(rom_order_image())


class DumpOrder(unittest.TestCase):
    def _dump(self, data: bytes):
        fd, path = tempfile.mkstemp(suffix=".bin")
        with os.fdopen(fd, "wb") as f:
            f.write(data)
        self.addCleanup(os.remove, path)
        return rdram.Dump(path)

    def test_ram_key_image_is_rom_order(self):
        with mock.patch.dict(os.environ, {}, clear=False):
            os.environ.pop("OGRE_RDRAM_ORDER", None)
            d = self._dump(rom_order_image())
        self.assertEqual(d.order, "rom")
        self.assertEqual(d.word(0x80196A78), 0x426C7565)
        self.assertEqual(d.raw(0x80196A78, len(NAME)), NAME)

    def test_console_and_exit_dumps_are_host_order(self):
        with mock.patch.dict(os.environ, {}, clear=False):
            os.environ.pop("OGRE_RDRAM_ORDER", None)
            d = self._dump(host_order_image())
        self.assertEqual(d.order, "host")
        self.assertEqual(d.word(0x80196A78), 0x426C7565)
        self.assertEqual(d.half(0x80196A78), 0x426C)
        self.assertEqual(d.byte(0x80196A78), 0x42)
        self.assertEqual(d.raw(0x80196A78, len(NAME)), NAME)

    def test_override(self):
        with mock.patch.dict(os.environ, {"OGRE_RDRAM_ORDER": "rom"}):
            d = self._dump(host_order_image())
            self.assertEqual(d.order, "rom")
            self.assertEqual(d.word(0x80196A78), 0x65756C42)

    def test_swap_is_an_involution(self):
        data = rom_order_image()
        self.assertEqual(rdram.swap_words(rdram.swap_words(data)), data)


if __name__ == "__main__":
    unittest.main()
