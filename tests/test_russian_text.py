from pathlib import Path
import struct
from tempfile import TemporaryDirectory
import unittest
import zlib

from tools import russian_text as ru


class RussianTextTest(unittest.TestCase):
    def test_match_ids_then_unique_text_and_keep_ambiguous_strings(self):
        original = {"a": "Start", "b": "Yes", "c": "Open", "d": "Back"}
        english = {"1": "yes", "2": "Open", "3": "Open"}
        russian = {"a": "Старт", "1": "Да", "2": "Открыть", "3": "Открыто"}
        values, missing = ru.translate(original, english, russian, {"d": "Назад"})
        self.assertEqual(values, {"a": "Старт", "b": "Да", "c": "Open", "d": "Назад"})
        self.assertEqual(missing, ["c"])

    def test_reject_placeholder_loss_and_unknown_ids(self):
        for extra in ({"a": "Старт %s"}, {"a": "#BUTTON#"}, {"b": "Старт"}):
            with self.assertRaises(ValueError):
                ru.translate({"a": "#BUTTON# %s"}, {}, {}, extra)

    def test_reject_wrong_disc_before_creating_output(self):
        with TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "lockit").mkdir()
            (root / ru.LAN).write_bytes(b"other")
            with self.assertRaises(ValueError):
                ru.stage(root, root, root / "output", {})
            self.assertFalse((root / "output").exists())

    def test_relocate_repeated_font_blocks_and_preserve_other_data(self):
        def entry(name, size, offsets):
            return (struct.pack("<HIIBB", 0, size, size, 1, len(name)) + name + b"\0"
                    + struct.pack("<H", len(offsets)) + struct.pack("<2I", *offsets))

        table = b"head" + entry(b"font", 3, (4, 10)) + entry(b"data", 3, (7, 13))
        header = struct.pack("<4sIIHH", b"MPAK", len(table), 0, 2, 0) + table
        pack = header + b"baseoldabcoldxyz"
        raw = b"test font data"
        result = ru.replace_fonts(pack, {"font": raw})
        size, length = struct.unpack_from("<II", result, 22)
        self.assertEqual(length, len(raw))
        start = len(header)
        for pos, expected in ((39, None), (66, [b"abc", b"xyz"])):
            for i, offset in enumerate(struct.unpack_from("<II", result, pos)):
                at = start + offset
                if expected:
                    self.assertEqual(result[at:at + 3], expected[i])
                else:
                    self.assertEqual(zlib.decompress(result[at:at + size], -15), raw)
