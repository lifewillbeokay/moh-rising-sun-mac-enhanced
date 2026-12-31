"""Enhanced input and benchmark checks without game data."""

import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

from scripts.smoke import (
    check_budget_transition, check_features, check_media, measure_deck,
    measure_speed, require_enhanced, require_pacing,
)


class EnhancedTests(unittest.TestCase):
    def test_fresh_campaign_budget(self):
        before = "[enhanced] t=75 budget=1.00\n"
        after = "[enhanced] t=76 budget=1.50\n"
        reset = "[runtime] Dispatcher is 0x1234\n"
        check_budget_transition(reset + before + after)
        for log in (before, after, before + reset + after, before + after.replace("budget", "missing")):
            with self.assertRaises(ValueError):
                check_budget_transition(log)

    def test_media_requires_all_planes_and_loading_art(self):
        lines = ["[media] unit=0 160x112 -> 960x672", "[media] unit=1 160x112 -> 960x672",
                 "[media] unit=2 320x224 -> 1920x1344", "[media] unit=0 640x448 -> 1920x1344"]
        check_media("\n".join(lines), 3)
        for line in lines:
            with self.assertRaises(ValueError):
                check_media("\n".join(item for item in lines if item != line), 3)
        with self.assertRaises(ValueError):
            check_media("\n".join(lines), 2)

    def test_feature_evidence(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            states = root / "StateSaves"
            states.mkdir()
            for slot in ("quick", "slot-1", "slot-2"):
                (states / f"GR8E69-{slot}.sav").write_bytes(b"GR8E69" + bytes(6) + b"RSD1" + bytes(1024))
            captures = []
            for name, w, h in (("gameplay", 16, 9), ("16x10", 16, 10), ("21x9", 21, 9),
                               ("paused", 16, 9)):
                path = root / f"enhanced-{name}.png"
                path.write_bytes(bytes(16) + w.to_bytes(4, "big") + h.to_bytes(4, "big"))
                captures.append(path)
            log = "[galaxypad-checkpoint] released_undo_bytes=1\n" * 4
            log += """[options] panel=1 prompts=1
[options] paused=1
[menu] paused=1 ratio=2 foot=0 playing=0
[menu] paused=0 ratio=2 foot=1 playing=1
[options] callback=1
[options] focus_guard=1
[options] popup=1
[options] start_restore=1
[options] orderly_quit=1
[enhanced] stopped frames=100
[options] quick_rewind=1
[options] slot_rewind=1 resumed=1
[features] flags=35 foot=1 wide=1 samples=2 ratio=2 yaw=-3.000
[features] flags=39 foot=1 wide=1 samples=2 ratio=2 yaw=-3.014
[features] flags=103 foot=1 wide=1 samples=4 ratio=2 yaw=-3.021
[features] flags=127 foot=1 wide=1 samples=2 ratio=1 yaw=-3.021
[features] flags=127 foot=1 wide=1 samples=2 ratio=3 yaw=-3.021"""
            check_features(log, root, captures)
            for marker in ("panel=1", "prompts=1", "callback=1", "focus_guard=1", "paused=1", "resumed=1",
                           "quick_rewind=1", "slot_rewind=1", "popup=1",
                           "start_restore=1", "orderly_quit=1", "flags=127", "samples=4",
                           "ratio=1", "ratio=3", "yaw=-3.014", "yaw=-3.021"):
                with self.subTest(marker=marker), self.assertRaises(ValueError):
                    check_features(log.replace(marker, marker.split("=")[0] + "=0"), root, captures)
            with self.assertRaises(ValueError):
                check_features(log + "\n[options] termination timeout", root, captures)
            with self.assertRaises(ValueError):
                check_features(log + "\n[pacing] update=2211 gap=1536ms cpu=41.3ms", root, captures)
            with self.assertRaises(ValueError):
                check_features(log, root, captures[:-1])
            with self.assertRaises(ValueError):
                check_features(log.replace("paused=1 ratio=2", "paused=1 ratio=0"), root, captures)
            captures[-1].write_bytes(bytes(16) + (4).to_bytes(4, "big") + (3).to_bytes(4, "big"))
            with self.assertRaises(ValueError):
                check_features(log, root, captures)
            captures[-1].write_bytes(captures[0].read_bytes())
            quick = states / "GR8E69-quick.sav"
            quick.write_bytes(quick.read_bytes().replace(b"RSD1", b"RSD2"))
            with self.assertRaises(ValueError):
                check_features(log, root, captures)
            quick.unlink()
            with self.assertRaises(ValueError):
                check_features(log, root, captures)

    def test_deck_guardrails(self):
        for start, end in ((1673, 1920), (2063, 2490), (9599, 9990), (619, 995)):
            lines = ["[enhanced] ARM64 rendering ranges active"]
            for n in range(start, end + 1):
                lines.extend([
                    f"[enhanced] t={n // 30} width=1920 budget=1.50",
                    f"[probe] mission=1 active=1 shell=0 logical={n} frames={n} "
                    f"us={n * 33333} ticks={n * 16200000} hz=486000000 "
                    "underruns=0 gaps50=2 gaps100=1",
                ])
            log = "\n".join(lines)
            metrics = measure_deck(log, 3)
            wide = log.replace("[probe]", "[features] wide=1 samples=1 ratio=2\n[probe]")
            self.assertEqual(metrics, measure_deck(wide, 3, wide_samples=1))
            for item in ("ratio=2", "samples=1", "wide=1"):
                with self.assertRaises(ValueError):
                    measure_deck(wide.replace(item, "invalid"), 3, wide_samples=1)
            self.assertEqual(metrics["late_updates"], 0)
            # A late update and a short catch-up can leave the average unchanged.
            slow = log
            for i in range(end - 20, end, 2):
                slow = slow.replace(f"ticks={i * 16200000}", f"ticks={i * 16200000 + 8100000}")
            late = measure_deck(slow, 3)
            self.assertEqual(late["late_updates"], 10)
            with self.assertRaises(ValueError):
                require_pacing(late)
            self.assertEqual(metrics, measure_deck("\n".join(lines[:1] + lines[3:]), 3))
            control = log.replace("budget=1.50", "budget=1.00")
            self.assertEqual(metrics, measure_deck(control.replace("ARM64", "static"), 3, True))
            self.assertEqual(metrics, measure_deck(control, 3, original_budget=True))
            with self.assertRaises(ValueError):
                measure_deck(control, 3)
            with self.assertRaises(ValueError):
                measure_deck(log, 3, True)
            require_pacing(metrics)
            self.assertAlmostEqual(metrics["fps"], 30, places=2)
            for broken in (log.replace("ARM64", "generic"), "\n".join(lines[:-2]),
                           log.replace(f"logical={end}", "logical=3"),
                           log.replace("width=1920", "width=640")):
                with self.assertRaises(ValueError):
                    measure_deck(broken, 3)
            with self.assertRaises(ValueError):
                require_pacing({**metrics, "gaps100": 1})

    def test_input(self):
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / "controls"
            src = Path(__file__).with_name("enhanced.cpp")
            subprocess.run(
                ["c++", "-std=c++17", "-Wall", "-Wextra", "-Werror", src, "-o", exe], check=True
            )
            subprocess.run([exe], check=True)

    @unittest.skipUnless(sys.platform == "darwin", "Requires AppKit")
    def test_controller_haptics_without_hardware(self):
        root = Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / "rumble"
            subprocess.run([
                "c++", "-std=c++20", "-fobjc-arc", "-Wall", "-Wextra", "-Werror",
                "-I", root / "runtime", root / "tests/rumble.mm", "-o", exe,
                "-framework", "Foundation", "-framework", "GameController", "-framework", "CoreHaptics",
            ], check=True)
            subprocess.run([exe], check=True)

    def test_audio_output_levels_and_buffering(self):
        root = Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / "audio_output"
            subprocess.run([
                "c++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-I", root / "runtime",
                root / "tests/audio_output.cpp", "-o", exe,
            ], check=True)
            subprocess.run([exe], check=True)

    @unittest.skipUnless(sys.platform == "darwin", "Requires Apple Spatial Mixer")
    def test_headphone_audio_without_hardware(self):
        root = Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / "spatial"
            subprocess.run([
                "c++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-I", root / "runtime",
                root / "tests/spatial_audio.cpp", root / "runtime/SpatialAudio.cpp",
                "-framework", "AudioToolbox", "-o", exe,
            ], check=True)
            subprocess.run([exe], check=True)

    @unittest.skipUnless(sys.platform == "darwin", "Requires AppKit")
    def test_renderer_preference_and_launch_overrides(self):
        root = Path(__file__).resolve().parents[1]
        env = {k: v for k, v in os.environ.items() if not k.startswith("RISING_SUN_")}
        with tempfile.TemporaryDirectory() as tmp:
            # Use a unique command name to isolate NSUserDefaults from the game.
            exe = Path(tmp) / f"renderer-{Path(tmp).name}"
            subprocess.run([
                "c++", "-std=c++20", "-fobjc-arc", "-Wall", "-Wextra", "-Werror",
                "-I", root / "runtime", root / "tests/renderer_options.mm",
                root / "runtime/SpatialAudio.cpp", "-o", exe, "-framework", "AudioToolbox", "-framework", "CoreMotion",
                "-framework", "AppKit", "-framework", "GameController", "-framework", "CoreGraphics",
                "-framework", "CoreHaptics",
                "-framework", "QuartzCore", "-framework", "Foundation",
            ], check=True)
            subprocess.run([exe, "direct"], env=env, check=True)
            for flag in ("RISING_SUN_EAGL", "RISING_SUN_NO_NATIVE_RENDERER", "RISING_SUN_NO_NATIVE_GEOMETRY"):
                with self.subTest(flag=flag):
                    subprocess.run([exe, "off"], env={**env, flag: "off" if flag == "RISING_SUN_EAGL" else "1"},
                                   check=True)

    def test_fixed_scale_counter_and_input(self):
        log = """[enhanced] window=1 gamepad=1 snapshot=1
[enhanced] t=15 width=640 counter=0 fps10=0 input=1
[enhanced] t=90 width=1920 counter=1 fps10=300 input=255 pad=63
[probe] t=90 pc=1234 mission=1 logical=860"""
        good = dict(
            fps=29.97, updates=29.98, rate_min=29.1, rate_max=30.8,
            gaps50=0, gaps100=0, frames=900,
        )
        require_enhanced(log, good, 3)
        for before, after in [
            ("window=1", "window=0"), ("gamepad=1", "gamepad=0"), ("width=640", "width=1920"),
            ("width=1920", "width=1280"), ("counter=1", "counter=0"), ("counter=0", "counter=1"),
            ("input=255", "input=219"), ("pad=63", "pad=47"),
            ("fps10=300", "fps10=0"), ("fps10=300", ""), ("mission=1", "mission=0"),
        ]:
            with self.subTest(before=before), self.assertRaises(ValueError):
                require_enhanced(log.replace(before, after), good, 3)
        for field in ("fps", "updates", "rate_min", "rate_max", "gaps50", "gaps100"):
            with self.subTest(field=field), self.assertRaises(ValueError):
                require_enhanced(log, {**good, field: 33 if field == "rate_max" else 27}, 3)

    def test_one_hitch_or_temporary_resolution_drop_fails_at_full_speed(self):
        log = [
            "[enhanced] window=1 gamepad=1 snapshot=1",
            "[enhanced] t=15 width=640 counter=0 fps10=0 input=1",
        ]
        for t in range(90, 121):
            log.append(f"[enhanced] t={t} width=2560 counter=1 fps10=300 input=255 pad=63")
            log.append(
                f"[probe] t={t} active=1 mission=1 shell=0 hz=486000000 "
                f"us={t * 1000000} ticks={t * 486000000} frames={30 * t} "
                f"logical={30 * t} audio={t * 48000} underruns=0 "
                f"gaps50={10 + (t > 100)} gaps100=5"
            )
        text = "\n".join(log)
        # Cumulative gap counters already include the loading screens.
        metrics = measure_speed(text)
        self.assertEqual((metrics["gaps50"], metrics["gaps100"]), (1, 0))
        require_enhanced(text, metrics, 4)
        with self.assertRaisesRegex(ValueError, "fixed render scale"):
            require_enhanced(text.replace("t=105 width=2560", "t=105 width=1920"), metrics, 4)
        hitch = text.replace("gaps50=11 gaps100=5", "gaps50=11 gaps100=6")
        with self.assertRaisesRegex(ValueError, "frame pacing"):
            require_enhanced(hitch, measure_speed(hitch), 4)

    def test_full_clock_cannot_hide_frame_loss(self):
        rows = []
        for t in range(61):
            lag = min(t - 20, 32 - t) * 3 if 20 < t < 32 else 0
            rows.append(
                f"[probe] t={t} active=1 mission=1 shell=0 hz=486000000 "
                f"us={t * 1000000} ticks={t * 486000000} frames={30 * t - lag} "
                f"logical={30 * t} audio={t * 48000} underruns=0"
            )
        metrics = measure_speed("\n".join(rows))
        self.assertEqual(metrics["speed"], 1)
        self.assertEqual(metrics["fps"], 30)
        self.assertLess(metrics["rate_min"], 28.5)
        with self.assertRaisesRegex(ValueError, "30 FPS"):
            require_enhanced("", metrics, 2)
