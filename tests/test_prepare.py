"""Asset-free tests of the build's input checks and code map."""

import hashlib
import io
import os
from pathlib import Path
import struct
import tempfile
import unittest
from unittest.mock import patch

from scripts import prepare

ROOT = Path(__file__).resolve().parents[1]


class DiscTests(unittest.TestCase):
    def test_missing_first_disc(self):
        with tempfile.TemporaryDirectory() as tmp, self.assertRaisesRegex(ValueError, "Missing Disc 1"):
            prepare.prepare([], Path(tmp))

    @staticmethod
    def image(number=1):
        raw = bytearray(0x3000)
        raw[:8] = b"GR8E69" + bytes((number - 1, 0))
        raw[28:32] = bytes.fromhex("c2339f3d")
        contents = {"boot.dol": b"loader", "main": b"example"}
        raw[0x1800:0x1806] = contents["boot.dol"]
        raw[0x2200:0x2207] = contents["main"]
        # Include a directory with a same-name decoy before the root file.
        table = (
            struct.pack(">III", 0x1000000, 0, 4)
            + struct.pack(">III", 0x1000000, 0, 3)
            + struct.pack(">III", 4, 0, 7)
            + struct.pack(">III", 4, 0x2200, 7)
            + b"dir\0main\0"
        )
        struct.pack_into(">III", raw, 0x420, 0x1800, 0x800, len(table))
        raw[0x800 : 0x800 + len(table)] = table
        pins = {k: [len(v), hashlib.sha256(v).hexdigest()] for k, v in contents.items()}
        return raw, pins

    def test_verify_root_files_and_order(self):
        for number in (1, 2):
            raw, pins = self.image(number)
            with patch.dict(prepare.TARGET, files=pins):
                reader = prepare.Reader(io.BytesIO(raw))
                _, files = prepare.inspect(reader, number)
                self.assertEqual(files, {"boot.dol": b"loader", "main": b"example"})
                with self.assertRaisesRegex(ValueError, "Expected US"):
                    prepare.inspect(reader, 3 - number)
                raw[7] = 1
                with self.assertRaisesRegex(ValueError, "revision"):
                    prepare.inspect(prepare.Reader(io.BytesIO(raw)), number)

    def test_tampered_executable(self):
        raw, pins = self.image()
        raw[0x2200] ^= 1
        with patch.dict(prepare.TARGET, files=pins):
            with self.assertRaisesRegex(ValueError, "Unrecognized main"):
                prepare.inspect(prepare.Reader(io.BytesIO(raw)), 1)

    def test_invalid_directories_and_bounds(self):
        raw, _ = self.image()
        struct.pack_into(">I", raw, 0x800 + 12 + 8, 1)
        reader = prepare.Reader(io.BytesIO(raw))
        with self.assertRaisesRegex(ValueError, "Malformed directory"):
            prepare.inspect(reader, 1)
        for offset, size in [(-1, 1), (0, -1), (len(raw), 1)]:
            with self.assertRaises(ValueError):
                reader.read(offset, size)

    def test_sparse_crossing(self):
        block = 2**21
        header = (b"CISO" + struct.pack("<I", block) + bytes((1, 0, 1))).ljust(32768, b"\0")
        with self.assertRaisesRegex(ValueError, "Truncated"):
            prepare.Reader(io.BytesIO(header))
        reader = prepare.Reader(io.BytesIO(header + b"a" * block + b"b" * block))
        self.assertEqual(reader.read(block - 1, block + 2), b"a" + bytes(block) + b"b")


class CodeMapTests(unittest.TestCase):
    def setUp(self):
        self.boot = bytearray(0x108)
        struct.pack_into(">I", self.boot, 0xE0, 0x80500000)
        for base, pair in [(0, (256, 260)), (72, (0x80500000, 0x805003A0)), (144, (4, 4))]:
            struct.pack_into(">II", self.boot, base, *pair)
        self.boot[256:] = b"loaddriv"
        self.game = bytearray(0x10C)
        struct.pack_into(">I", self.game, 32, 64)
        struct.pack_into(">HH", self.game, 46, 40, 3)
        for i, address in enumerate([0x80035300, 0x800356A0, 0x802C1680]):
            flags = 6 if i < 2 else 2
            struct.pack_into(">6I", self.game, 64 + 40 * i, 0, 1, flags, address, 256 + 4 * i, 4)
        self.game[256:] = b"inittexthide"

    def test_pack_only_executable_sections(self):
        output = prepare.translation_input(self.boot, self.game)
        fields = struct.unpack_from(">57I", output)
        self.assertEqual(fields[-1], 0x80500000)
        self.assertEqual(fields[18:22], (0x80035300, 0x800356A0, 0x80500000, 0x805003A0))
        self.assertEqual(fields[36:40], (4, 4, 4, 4))
        self.assertEqual(
            [output[pos : pos + 4] for pos in fields[:4]], [b"init", b"text", b"load", b"driv"]
        )
        self.assertNotIn(b"hide", output)

    def test_matching_input_requires_identical_code(self):
        rebuilt = {0x80035300: b"init", 0x800356A0: b"text" + bytes(28)}
        self.assertEqual(
            prepare.translation_input(self.boot, self.game, rebuilt),
            prepare.translation_input(self.boot, self.game),
        )
        rebuilt[0x80035300] = b"oops"
        with self.assertRaisesRegex(ValueError, "differs"):
            prepare.translation_input(self.boot, self.game, rebuilt)


@unittest.skipUnless(os.getenv("RISING_SUN_DISC1"), "Set RISING_SUN_DISC1 for disc checks")
class LocalDiscTests(unittest.TestCase):
    def test_personal_images(self):
        paths = [Path(os.environ["RISING_SUN_DISC1"])]
        if image := os.getenv("RISING_SUN_DISC2"):
            paths.append(Path(image))
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            prepare.prepare(paths, root)
            data = (root / "translate.dol").read_bytes()
            self.assertEqual(hashlib.sha256(data).hexdigest(), prepare.TARGET["translation_sha256"])
            if dol := os.getenv("RISING_SUN_REBUILT"):
                prepare.prepare(paths, root, Path(dol))
                self.assertEqual((root / "translate.dol").read_bytes(), data)
