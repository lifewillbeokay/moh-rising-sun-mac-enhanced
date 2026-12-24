"""Synthetic clock traces for the campaign benchmark."""

import unittest

from scripts.smoke import measure_speed, require_full_speed


def trace(speed=1.0, duration=45, fps=30):
    lines = []
    for second in range(duration + 1):
        ticks = round(second * speed * 486_000_000)
        lines.append(
            f"[probe] active=1 mission=1 shell=0 us={second * 1_000_000} ticks={ticks} "
            f"hz=486000000 frames={second * fps} logical={second * 30} "
            f"audio={second * 48000} underruns=0"
        )
    return lines


class SpeedTests(unittest.TestCase):
    def test_measures_guest_time_independently_of_output_rate(self):
        for fps in (24, 30, 60):
            metrics = measure_speed("\n".join(trace(fps=fps)))
            require_full_speed(metrics)
            self.assertEqual(metrics["fps"], fps)
            self.assertEqual(metrics["updates"], 30)
            self.assertEqual(metrics["speed"], 1)
        for speed in (0.68, 1.5):
            metrics = measure_speed("\n".join(trace(speed)))
            with self.assertRaises(ValueError):
                require_full_speed(metrics)

    def test_no_credit_for_shell_pause_or_stalled_game(self):
        log = "\n".join(trace())
        for before, after in [
            ("shell=0", "shell=1"),
            ("mission=1", "mission=0"),
            ("active=1", "active=0"),
            ("hz=486000000", "hz=729000000"),
            ("logical=", "logical=42 stale="),
            ("frames=", "frames=42 stale="),
            ("audio=", "audio=0 stale="),
        ]:
            with self.subTest(before=before), self.assertRaises(ValueError):
                measure_speed(log.replace(before, after))

    def test_queued_samples_cannot_share_one_cpu_instant(self):
        rows = trace()
        rows[18] = rows[17].replace("us=17000000", "us=17000018")
        with self.assertRaisesRegex(ValueError, "Discontinuous"):
            measure_speed("\n".join(rows))

    def test_does_not_stitch_short_runs_or_hide_slow_windows(self):
        rows = trace()
        rows[20] = rows[20].replace("mission=1", "mission=0")
        with self.assertRaises(ValueError):
            measure_speed("\n".join(rows))
        rows = trace()
        # Simulate a real slowdown followed by catch-up to a perfect mean.
        for t in range(11, 21):
            lag = min(t - 10, 21 - t) * 48_600_000
            rows[t] = rows[t].replace(f"ticks={t*486_000_000}", f"ticks={t*486_000_000-lag}")
        metrics = measure_speed("\n".join(rows))
        self.assertEqual(metrics["speed"], 1)
        self.assertAlmostEqual(metrics["lowest"], 0.9)
        with self.assertRaises(ValueError):
            require_full_speed(metrics)
