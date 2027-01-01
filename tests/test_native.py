"""Check Enhanced CPU shortcuts, optionally against the locally built game module."""

import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

if __package__:
    from .native_fixture import MODULE, NativeFixture, case, translated
else:
    from native_fixture import MODULE, NativeFixture, case, translated


class NativeTests(NativeFixture):
    source = "native.cpp"
    flags = ("-O3",)

    test_system_time_interrupt_boundaries_and_overflow = case("time")
    test_camera_position_axes_stack_and_paired_registers = case("camera")
    test_memory_fill_yields_and_store_limits = case("fill")
    test_engine_action_chain_and_disconnected_controller = case("action")
    test_engine_trigger_positions_and_dynamic_handoff = case("position")
    test_fallback_keeps_guest_state_and_memory_untouched = case("guards")
    test_translated_state_and_ram = NativeFixture.check_module


if __name__ == "__main__":
    if sys.argv[1:] == ["--benchmark"]:
        if not MODULE.is_file():
            sys.exit("Build the game module to run the benchmark")
        with tempfile.TemporaryDirectory() as temp:
            exe = Path(temp) / "native"
            translated(exe, NativeTests.source, *NativeTests.flags)
            subprocess.run([exe, MODULE, "--benchmark"], check=True)
    else:
        unittest.main()
