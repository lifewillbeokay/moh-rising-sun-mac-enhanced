"""Synthetic macOS sample call graphs and checkpoint markers."""

from collections import Counter
from pathlib import Path
import tempfile
import unittest
from unittest.mock import Mock, patch

from scripts import profile_cpu


class ProfileTests(unittest.TestCase):
    def test_only_cpu_gpu_self_samples(self):
        report = """Call graph:
    12 Thread_41: audio
    + 12 mixer  (in Game)
    12 Thread_42: CPU-GPU thread
    + 10 dispatch  (in Game) + 4
    + ! 6 write  (in Game)
    + ! : 2 dispatch  (in Game)
    + ! 1 ???  (in <unknown binary>)
    + 2 write  (in Game) + 20
    12 Thread_43: unrelated
    + 12 write  (in Game)
"""
        self.assertEqual(profile_cpu.self_samples(report),
                         Counter({"write": 6, "dispatch": 5, "???": 1}))

    def test_bad_graph_is_not_a_profile(self):
        title = "    8 Thread_4: CPU-GPU thread\n"
        for report in ("", "    8 Thread_4: GPU thread\n", title,
                       title + "    + 4 parent", title + "    + ! 8 missing",
                       title + "    + 8 parent\n    + ! 9 overflow",
                       title + "    + 8 valid\n    + bad"):
            with self.subTest(report=report), self.assertRaises(ValueError):
                profile_cpu.self_samples(report)

    @patch("scripts.profile_cpu.perf.subprocess.Popen")
    def test_failed_sampler_stops_only_its_replay(self, popen):
        with tempfile.TemporaryDirectory() as temp:
            directory = Path(temp)
            (directory / "discs.json").write_text('["dummy"]')
            process = popen.return_value.__enter__.return_value
            process.poll.return_value = None
            case = dict(start=150, end=300, input="neutral", disc=1,
                        settings=profile_cpu.perf.SETTINGS)
            observer = Mock(side_effect=ValueError("sampler failed"))
            with patch.object(profile_cpu.perf, "BUILD", directory):
                with self.assertRaisesRegex(ValueError, "sampler failed"):
                    profile_cpu.perf.launch(case, directory, "game", "test.sav", on_start=observer)
            observer.assert_called_once_with(process, directory, case)
            process.kill.assert_called_once_with()
            popen.return_value.__exit__.assert_called_once()

    @patch("scripts.profile_cpu.subprocess.run")
    def test_sample_only_own_replay_after_warmup(self, run):
        with tempfile.TemporaryDirectory() as temp:
            directory = Path(temp)
            log = directory / "boot.log"
            process = Mock(pid=123, poll=Mock(return_value=None))
            case = profile_cpu.perf.Window(start=150, end=300)
            log.write_text("[timing] update=1500 wall=33\n")
            process.poll.side_effect = [None, 0]
            with self.assertRaises(ValueError):
                profile_cpu.capture(process, directory, case)
            run.assert_not_called()
            log.write_text("[timing] update=150 wall=33\n")
            process.poll.side_effect = None
            profile_cpu.capture(process, directory, case)
            run.assert_called_once_with(
                ["/usr/bin/sample", "123", "4", "1", "-file", directory / "sample.txt"],
                check=True, timeout=34)
