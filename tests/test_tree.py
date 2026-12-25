import unittest

from scripts.check_tree import ROOT, audit


class TreeTests(unittest.TestCase):
    def test_only_approved_app_icon(self):
        path = "apple/RisingSun.icns"
        icon = (ROOT / path).read_bytes()
        self.assertEqual(icon[:4], b"icns")
        self.assertEqual(int.from_bytes(icon[4:8], "big"), len(icon))
        audit(path, "100644", icon)
        for name, mode, data in [
            (path, "100644", icon + b"extra"),
            (path, "100755", icon),
            (path, "120000", icon),
            ("apple/Other.icns", "100644", icon),
        ]:
            with self.subTest(name=name, mode=mode), self.assertRaises(ValueError):
                audit(name, mode, data)

    def test_text_only(self):
        audit("apple/Main.mm", "100644", b"int main() {}")
        for name, mode, data in [
            ("game.iso", "100644", b"disc"),
            (".build/translation/generated/generated.h", "100644", b"source"),
            ("runtime/Game.cpp", "100644", b"\x00"),
            ("runtime/Game.cpp", "100644", b"a" * 131073),
            ("docs/link.md", "120000", b"target"),
            ("docs/link.md", "100644", b"version https://git-lfs.github.com/spec/v1"),
        ]:
            with self.subTest(name=name), self.assertRaises(ValueError):
                audit(name, mode, data)
