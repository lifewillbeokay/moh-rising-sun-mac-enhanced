"""Reject incomplete or misleading native 60 replay evidence."""

import unittest
from scripts import benchmark_native60 as bench


def log(native):
    lines = ["[test-audio] muted=1"]
    for field in range(1, 421):
        tick = field if native else field // 2
        lines.append(f"[native-field] field={field} update={tick} wall={round(field * 1e6 * 1001 / 60000)} "
                     f"native={int(native)} won=0")
        if not native and field % 2:
            continue
        x, y, look, _, fire = bench.commands("action", field - 1)
        sticks = x << 24 | y << 16 | look << 8
        lines.extend([
            f"[scenario] update={tick} shots=12 ammo=4 mountedShot=0 level=1 map=1 fov=100 timer={field}",
            f"[campaign] update={tick} valid=1 ratio=2 pressure={150 if fire else 0} sticks={sticks} buttons=0 x=0 y=0 z=0 "
            "yaw=0 pitch=0 living=3 friendly=1",
            f"[timing] update={tick} cpu=8000",
            f"[eagl-frame] update={tick} serial={tick}",
            f"[eagl-play] update={tick} views=0 errors=0 packet_errors=0",
            f"[eagl-raster] update={tick} width=1280 samples=2",
        ])
    return "\n".join(lines)


class Native60BenchmarkTests(unittest.TestCase):
    def test_two_rates_one_elapsed_interval(self):
        a, b = [bench.measure(log(native), 1, "action", native, 4) for native in (False, True)]
        self.assertEqual([a["fps"], b["fps"]], [29.97, 59.94])
        self.assertEqual(b["real_frames"], 360)
        self.assertEqual(b["shown"], 0)
        self.assertEqual(b["widths"], {1280: 360})
        self.assertEqual(bench.compare(a, b), [])
        for key in ("shots", "ammo", "mounted", "won", "living", "friendly", "yaw", "pitch", "aim_yaw", "aim_pitch", "fields"):
            value = b[key]
            assert isinstance(value, int), key
            self.assertIn("timer" if key == "fields" else key,
                          bench.compare(a, dict(b, **{key: value + 50})))
        self.assertIn("end", bench.compare(a, dict(b, end=(1, 0, 0))))

    def test_display_requires_one_distinct_timestamp_per_frame(self):
        records = [f"[shown] update={i} us={i * 16683} middle=0" for i in range(61, 421)]
        def complete(lines):
            return bench.measure(log(True) + "\n" + "\n".join(lines), 1, "action", True, 4)["complete"]
        self.assertTrue(complete(records))
        self.assertFalse(complete(records[:-1]))
        self.assertFalse(complete(records + records[-1:]))
        self.assertFalse(complete(records[:-1] + [records[-2].replace("update=419", "update=420")]))
        self.assertFalse(complete(records[:-1] + [records[-1].replace("middle=0", "middle=1")]))

    def test_presentation_timing_reorders_callbacks_and_marks_holes(self):
        text = """[shown] update=4 us=65000 middle=0
[shown] update=1 us=10000 middle=0
[shown] update=2 us=26000 middle=0
[native-offer] update=1 us=1000
[native-offer] update=2 us=15000
[native-offer] update=4 us=66000"""
        partial = bench.presentation(text, 0, 4)
        self.assertFalse(partial["complete"])
        self.assertEqual(partial["gaps25"], 1)
        self.assertEqual(partial["adjacent_gaps25"], 0)
        self.assertEqual(partial["interval_p95_ms"], 16)
        self.assertEqual(partial["submit_samples"], 2)
        self.assertEqual(partial["submit_p50_ms"], 9)
        self.assertEqual(partial["submit_p95_ms"], 11)
        full = text + "\n[shown] update=3 us=36000 middle=0"
        self.assertTrue(bench.presentation(full, 0, 4)["complete"])
        self.assertEqual(bench.presentation(full, 0, 4)["interval_p95_ms"], 29)
        self.assertFalse(bench.presentation(full.replace("36000", "25000"), 0, 4)["complete"])
        self.assertFalse(bench.presentation(full.replace("36000", "0"), 0, 4)["complete"])

    def test_pacing_review_requires_real_coverage_and_matching_offers(self):
        offers = [f"[native-offer] update={i} us={16667*i-1000} paced=1" for i in range(1, 101)]
        shown = [f"[shown] update={i} us={16667*i} middle=0" for i in range(1, 101)]

        def review(lines):
            sample = bench.presentation("\n".join(lines + shown), 0, 100)
            return bench.pacing_issues(dict(sample, real_frames=100))

        self.assertEqual(review(offers), [])
        unpaced = [s.replace("paced=1", "paced=0") for s in offers]
        self.assertIn("insufficient paced frames", review(unpaced))
        self.assertEqual(review(unpaced[:2] + offers[2:]), [])
        self.assertIn("incomplete submission timing", review(offers[1:]))
        self.assertIn("incomplete submission timing", review(offers + offers[:1]))
        self.assertIn("incomplete submission timing", review([offers[0].replace("15667", "17000")] + offers[1:]))
        shown = [f"[shown] update={i} us={33333*i} middle=0" for i in range(1, 101)]
        self.assertIn("display pacing", review(offers))

    def test_platform_alignment_requires_the_same_level_timer(self):
        a = bench.measure(log(False), 1, "action", False, 4)
        b = bench.measure(log(True), 1, "action", True, 4)
        b["end"] = (1, 0, 0)
        self.assertIn("end", bench.compare(a, b))
        self.assertEqual(b["clocks"], {"start": bench.FIRST, "end": bench.LAST})
        b["clocks"] = {"start": bench.FIRST, "end": bench.LAST + 1}
        self.assertNotIn("end", bench.compare(a, b))
        self.assertEqual(b["previous"], {"start": (0, 0, 0), "end": (0, 0, 0)})
        b["previous"] = {"start": (0, 0, 0), "end": (1, 0, 0)}
        self.assertIn("end", bench.compare(a, b))

    def test_handoff_requires_win_and_native_timing_release(self):
        fields = [dict(field=i, native=int(i < 670), won=int(i >= 670)) for i in range(1, 780)]
        self.assertEqual(bench.check_handoff(fields, True), 670)
        with self.assertRaises(ValueError):
            bench.check_handoff(fields[:700], True)
        with self.assertRaises(ValueError):
            bench.check_handoff(fields[:650], True)
        with self.assertRaises(ValueError):
            bench.check_handoff(fields[:675] + fields[676:], True)
        fields[670]["native"] = 1
        with self.assertRaises(ValueError):
            bench.check_handoff(fields, True)

    def test_invalid_or_incomplete_evidence(self):
        original = log(True)
        for key, replacement in (("muted=1", "muted=0"), ("field=105 ", "field=104 "),
                                 ("native=1", "native=0"), ("serial=200", "serial=199"),
                                 ("views=0", "views=1"), ("samples=2", "samples=1"),
                                 ("pressure=150", "pressure=0"), ("sticks=256 ", "sticks=65280 "), ("errors=0", "errors=1"),
                                 ("valid=1", "valid=0"), ("level=1", "level=2")):
            with self.subTest(key=key), self.assertRaises(ValueError):
                bench.measure(original.replace(key, replacement), 1, "action", True, 4)
