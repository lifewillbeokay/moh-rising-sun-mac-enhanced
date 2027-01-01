"""Build each native test binary once per suite, in an isolated directory."""

from __future__ import annotations

import os
import subprocess
import sys
import tempfile
import unittest
from collections.abc import Callable
from pathlib import Path
from typing import ClassVar

ROOT = Path(__file__).resolve().parents[1]
DOLPHIN = ROOT / ".build/deps/ModernGekko/vendor/dolphin"
CORE = DOLPHIN / "Source/Core"
MODULE = ROOT / ".build/module/gGR8E69_recomp.dylib"
METAL = ("-framework", "Metal", "-framework", "Foundation")
requires_metal = unittest.skipUnless(
    sys.platform == "darwin" and (CORE / "VideoBackends/Metal/MRCHelpers.h").is_file(),
    "Requires macOS and the bootstrapped Metal headers",
)


def build(exe: Path, source: str, *flags: str | Path, standard: int = 17) -> None:
    subprocess.run(["c++", f"-std=c++{standard}", "-Wall", "-Wextra", "-Werror",
                    "-I", ROOT / "runtime", ROOT / "tests" / source, *flags, "-o", exe], check=True)


def fixture(test: unittest.TestCase, source: str, *flags: str | Path, standard: int = 17) -> Path:
    """Build a single-test fixture with isolated NSUserDefaults."""
    temp = tempfile.TemporaryDirectory()
    test.addCleanup(temp.cleanup)
    exe = Path(temp.name) / f"{Path(source).stem}-{Path(temp.name).name}"
    build(exe, source, *flags, standard=standard)
    return exe


def translated(exe: Path, source: str, *flags: str | Path) -> None:
    if not MODULE.is_file():
        raise unittest.SkipTest("Build the game module to check translated routines")
    build(exe, source, *flags, "-DCHECK_GAME_MODULE", "-I", CORE / "Core/PowerPC/StaticRecomp",
          "-I", DOLPHIN / "GXRuntime/include")


class NativeFixture(unittest.TestCase):
    source: ClassVar[str]
    standard: ClassVar[int] = 17
    flags: ClassVar[tuple[str | Path, ...]] = ()
    module_flags: ClassVar[tuple[str, ...]] = ()
    exe: ClassVar[Path]

    @classmethod
    def setUpClass(cls) -> None:
        temp = tempfile.TemporaryDirectory()
        cls.addClassCleanup(temp.cleanup)
        cls.exe = Path(temp.name) / Path(cls.source).stem
        build(cls.exe, cls.source, *cls.flags, standard=cls.standard)

    def exercise(self, *args: str, **options: str) -> None:
        subprocess.run([self.exe, *args], env={**os.environ, **options}, check=True)

    def check_module(self) -> None:
        binary = self.exe.with_name("translated")
        translated(binary, self.source, *self.flags, *self.module_flags)
        subprocess.run([binary, MODULE], check=True)


class MetalFixture(NativeFixture):
    standard = 20
    flags = (*METAL, "-I", CORE)
    timeout: ClassVar[int | None] = None

    def invoke(self, *args: str, **options: str) -> subprocess.CompletedProcess[bytes]:
        env = {k: v for k, v in os.environ.items() if not k.startswith("RISING_SUN_")}
        return subprocess.run([self.exe, *args], env={**env, **options}, timeout=self.timeout)

    def exercise(self, *args: str, **options: str) -> None:
        result = self.invoke(*args, **options)
        if result.returncode == 77:
            self.skipTest("No compatible Metal device")
        result.check_returncode()


def case(*args: str, **options: str) -> Callable[[NativeFixture], None]:
    """Bind an explicit test name to a single fixture invocation."""
    def run(self: NativeFixture) -> None:
        self.exercise(*args, **options)
    return run
