"""The boot check should reject a host window or a loader-only run."""

from pathlib import Path
import tempfile
import unittest

from scripts.smoke import check, check_profile


class EvidenceTests(unittest.TestCase):
    log = """[probe] active=1 frames=10
[probe] active=1 frames=100 draws=593 audio=276
[staticrecomp] shutdown: native=101
[staticrecomp] dispatch-site pc=800356a0 samples=4"""

    def test_requires_all_signals(self):
        sample = [Path(__file__)]
        self.assertEqual(check(self.log, sample), (101, 100))
        for before, after in [
            ("800356a0", "80500000"),
            ("native=101", "native=0"),
            ("draws=593", "draws=2"),
            ("audio=276", "audio=0"),
            ("active=1", "active=0"),
            ("frames=100", "frames=10"),
        ]:
            with self.subTest(before=before), self.assertRaises(ValueError):
                check(self.log.replace(before, after), sample)
        with self.assertRaises(ValueError):
            check(self.log, [])

    def test_disposable_card(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            card = root / "GC/USA/Card A"
            card.mkdir(parents=True)
            (card / "unrelated.gci").write_text("fixture")
            save = card / "69-GR8E-SAMPLE.gci"
            save.touch()
            with self.assertRaises(ValueError):
                check_profile(root)
            header = bytearray(64)
            header[:6] = b"GR8E69"
            header[57] = 1
            save.write_bytes(header + bytes(8191))
            with self.assertRaises(ValueError):
                check_profile(root)
            save.write_bytes(header + bytes(8192))
            check_profile(root)
