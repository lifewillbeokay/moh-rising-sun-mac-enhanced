#!/usr/bin/env python3
"""Prepare a local translation input. Game bytes never leave the user's machine."""

import argparse
import hashlib
import json
from pathlib import Path
import struct
from typing import BinaryIO

ROOT = Path(__file__).resolve().parents[1]
TARGET = json.loads((ROOT / "config/GR8E69.json").read_text())


class Reader:
    """Logical reads from a raw GameCube image or sparse CISO."""

    def __init__(self, stream: BinaryIO) -> None:
        self.file = stream
        self.size = stream.seek(0, 2)
        self.blocks: dict[int, int] | None = None
        stream.seek(0)
        header = stream.read(32768)
        if header[:4] == b"CISO":
            if len(header) != 32768 or not set(header[8:]) <= {0, 1}:
                raise ValueError("Malformed CISO block table")
            self.block = struct.unpack_from("<I", header, 4)[0]
            if self.block != 2**21:
                raise ValueError("Expected a 2 MiB GameCube CISO")
            self.blocks = {}
            offset = 32768
            for index, present in enumerate(header[8:]):
                if present:
                    self.blocks[index] = offset
                    offset += self.block
            if offset > self.size:
                raise ValueError("Truncated CISO")
            self.size = len(header[8:]) * self.block

    def read(self, offset: int, length: int) -> bytes:
        if offset < 0 or length < 0 or offset + length > self.size:
            raise ValueError("Read outside image")
        result = bytearray()
        while length:
            count, physical = length, offset
            if self.blocks is not None:
                index, within = divmod(offset, self.block)
                count = min(length, self.block - within)
                physical = self.blocks[index] + within if index in self.blocks else None
            if physical is None:
                result.extend(bytes(count))
            else:
                self.file.seek(physical)
                data = self.file.read(count)
                if len(data) != count:
                    raise ValueError("Short image read")
                result.extend(data)
            offset += count
            length -= count
        return bytes(result)


def inspect(image: Reader, number: int) -> tuple[bytes, dict[str, bytes]]:
    header = image.read(0, 0x440)
    expected = TARGET["disc_id"].encode() + bytes((number - 1, TARGET["revision"]))
    if header[:8] != expected or header[28:32] != bytes.fromhex("c2339f3d"):
        raise ValueError(f"Expected US GR8E69 Disc {number} revision 0")
    boot_offset, start, length = struct.unpack_from(">III", header, 0x420)
    if not 12 <= length <= 16 * 1024 * 1024:
        raise ValueError("Bad filesystem table size")
    fst = image.read(start, length)
    count = struct.unpack_from(">I", fst, 8)[0]
    if not 1 <= count <= length // 12:
        raise ValueError("Bad filesystem entry count")
    locations = {"boot.dol": (boot_offset, TARGET["files"]["boot.dol"][0])}
    # Only root-level, known names are needed. No path from a disc is written.
    index = 1
    while index < count:
        tag, offset, size = struct.unpack_from(">III", fst, index * 12)
        if tag >> 24:
            if tag >> 24 != 1 or not index < size <= count:
                raise ValueError("Malformed directory")
            index = size
            continue
        pos = count * 12 + (tag & 0xFFFFFF)
        name = fst[pos : fst.index(b"\0", pos)].decode("ascii")
        if name in TARGET["files"]:
            if name in locations:
                raise ValueError("Duplicate executable")
            locations[name] = offset, size
        index += 1
    binaries = {}
    for name, (size, digest) in TARGET["files"].items():
        if name not in locations or locations[name][1] != size:
            raise ValueError(f"Missing or incorrect {name} on Disc {number}")
        data = image.read(*locations[name])
        if hashlib.sha256(data).hexdigest() != digest:
            raise ValueError(f"Unrecognized {name} on Disc {number}")
        binaries[name] = data
    return header, binaries


def from_reconstruction(path: Path) -> dict[int, bytes]:
    """Use the matching project's verified, locally linked code if requested."""
    expected_size, digest = TARGET["reconstruction"]
    data = path.read_bytes()
    if len(data) != expected_size or hashlib.sha256(data).hexdigest() != digest:
        raise ValueError("Expected the byte-identical GR8E69 reconstructed DOL")
    table = struct.unpack_from(">57I", data)
    return {table[i + 18]: data[table[i] : table[i] + table[i + 36]] for i in range(7) if table[i]}


def translation_input(boot: bytes | bytearray, game: bytes | bytearray,
                      rebuilt: dict[int, bytes] | None = None) -> bytearray:
    """Pack non-overlapping text for DolRecomp. This DOL is never booted."""
    blocks = []
    for i in range(7):
        off, addr, size = (
            struct.unpack_from(">I", boot, base + 4 * i)[0] for base in (0, 0x48, 0x90)
        )
        if size:
            blocks.append((addr, boot[off : off + size]))
    # The hash-pinned main ELF has two allocated executable sections.
    table = struct.unpack_from(">I", game, 32)[0]
    stride, count = struct.unpack_from(">HH", game, 46)
    for i in range(count):
        _, kind, flags, addr, off, size = struct.unpack_from(">6I", game, table + stride * i)
        if kind == 1 and flags & 6 == 6 and size:
            code = game[off : off + size]
            if rebuilt is not None:
                # The DOL aligns each section to 32 bytes. Only the ELF extent
                # contains guest code. Never translate the linker padding.
                linked = rebuilt.get(addr, b"")[:size]
                if linked != code:
                    raise ValueError(f"Rebuilt section differs at {addr:#x}")
                code = linked
            blocks.append((addr, code))
    dol = bytearray(256)
    previous = 0
    blocks.sort()
    if [addr for addr, _ in blocks] != [0x80035300, 0x800356A0, 0x80500000, 0x805003A0]:
        raise ValueError("Unexpected executable map")
    for i, (address, code) in enumerate(blocks):
        if address < previous or not code or len(code) % 4:
            raise ValueError("Overlapping or misaligned code")
        dol.extend(bytes(-len(dol) % 32))
        for base, value in ((0, len(dol)), (0x48, address), (0x90, len(code))):
            struct.pack_into(">I", dol, base + 4 * i, value)
        previous = address + len(code)
        dol.extend(code)
    dol[0xE0:0xE4] = boot[0xE0:0xE4]
    return dol


def prepare(paths: list[Path], build: Path, rebuilt: Path | None = None) -> None:
    binaries: dict[str, bytes] | None = None
    for number, path in enumerate(paths, 1):
        with path.open("rb") as f:
            _, checked = inspect(Reader(f), number)
        if binaries is None:
            binaries = checked
        elif checked != binaries:
            raise ValueError("Discs have different executables")
        print(f"Disc {number} verified, four pinned executables")
    if binaries is None:
        raise ValueError("Missing Disc 1")
    linked = from_reconstruction(rebuilt) if rebuilt else None
    packed = translation_input(binaries["boot.dol"], binaries["MOH3RDVD.ELF"], linked)
    if hashlib.sha256(packed).hexdigest() != TARGET["translation_sha256"]:
        raise ValueError("Unexpected translation input")
    print("Boot and main game text verified" + (" against the matching build" if linked else ""))
    build.mkdir(parents=True, exist_ok=True)
    output = build / "translate.dol"
    if not output.exists() or output.read_bytes() != packed:
        output.write_bytes(packed)
    (build / "discs.json").write_text(json.dumps([str(p.resolve()) for p in paths]))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rebuilt", type=Path, help="Optional matching project's rebuilt.dol")
    parser.add_argument("disc1", type=Path)
    parser.add_argument("disc2", type=Path, nargs="?")
    args = parser.parse_args()
    try:
        prepare([p for p in (args.disc1, args.disc2) if p], ROOT / ".build", args.rebuilt)
    except (OSError, ValueError, struct.error) as error:
        parser.error(str(error))
