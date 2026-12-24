import unittest

from scripts.check_tree import audit


class TreeTests(unittest.TestCase):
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
