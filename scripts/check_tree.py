#!/usr/bin/env python3
"""Check the Git index, including force-added files, before publishing."""

import hashlib
from pathlib import Path
import re
import subprocess

ROOT = Path(__file__).resolve().parents[1]
# The original Enhanced artwork is the only binary allowed in the repository.
ICON_SHA256 = "3518e35eab8c5e28e38049802bf87750dabd658e075fe032a8688abf12f44c14"
SOURCE = re.compile(
    r"(?:README\.md|AGENTS\.md|LICENSE|\.gitignore|"
    r"tests/(?:media|motion|geometry|materials|skinning|scene|eagl|eagl_transport|eagl_scene|renderer_options|rumble)\.mm|"
    r"tests/(?:worker|enhanced|spatial_audio|audio_output|batch|dispatch|native|native60|native60_systems|native60_weapons|native60_flow|"
    r"navigation|behavior|progression|scoring|soldier_capacity|scenery|body_tracking|props|prop_geometry|prop_movement|prop_projectiles|probes|cover_clearance)\.cpp|"
    r"tests/(?:GameFixture|GuestModule|SceneryFixture|PropGeometryFixture|FallenFixture|eagl_objects|fresh_look)\.hpp|"
    r"docs/[\w-]+\.md|scripts/[\w-]+\.(?:py|sh)|"
    r"tests/(?:test_[\w-]+|native_fixture)\.py|"
    r"config/GR8E69\.json|apple/(?:(?:Classic|Batch|Dispatch|Geometry|Skinning|Eagl)\.cmake|ControllerHaptics\.hpp|Info\.plist|(?:Main|Enhanced|Eagl|EaglScene)\.mm)|"
    r"runtime/[\w-]+\.(?:cpp|hpp))"
)


def git(*args: str) -> bytes:
    return subprocess.check_output(["git", *args], cwd=ROOT)


def audit(name: str, mode: str, data: bytes) -> None:
    if name == "apple/RisingSun.icns":
        if mode != "100644" or hashlib.sha256(data).hexdigest() != ICON_SHA256:
            raise ValueError(f"Unapproved app icon: {name}")
        return
    if mode not in ("100644", "100755") or not SOURCE.fullmatch(name):
        raise ValueError(f"Unapproved file type or path: {name}")
    if len(data) > 128 * 1024 or b"\0" in data:
        raise ValueError(f"Binary or oversized input: {name}")
    text = data.decode("utf-8")
    if "/" + "Users/" in text or text.startswith("version https://git-lfs."):
        raise ValueError(f"Personal paths or LFS pointer: {name}")


def main() -> None:
    entries = git("ls-files", "-s", "-z").split(b"\0")
    count = 0
    for entry in filter(None, entries):
        header, path = entry.decode().split("\t", 1)
        mode, oid, stage = header.split()
        if stage != "0":
            raise ValueError(f"Unmerged entry: {path}")
        audit(path, mode, git("cat-file", "blob", oid))
        count += 1
    if not count:
        raise ValueError("Nothing tracked")
    print(f"Verified {count} project files. Review the diff for game content.")


if __name__ == "__main__":
    main()
