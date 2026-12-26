"""Tests for the Wanxiang Lite table conversion. No source checkout required."""

from io import StringIO
import os
from pathlib import Path
import struct
import subprocess
import tempfile
import unittest

from tools import build_dict_wanxiang as wx


class WanxiangDictionary(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)

    def table(self, name, rows):
        path = self.root / name
        path.write_text("# Rime dictionary\n---\nname: test\n...\n# comment\n\n" + rows,
                        encoding="utf-8")
        return path

    def test_lite_spellings(self):
        self.assertEqual(wx.pinyin("nǚ lǜ lüè nüè jué quán xūn"), "nv lv lve nve jue quan xun")
        self.assertEqual(wx.pinyin("ḿ m̀ ń ň ǹ ǹg"), "me me en en en eng")
        self.assertEqual(wx.pinyin("nu\u0308\u030c e\u0301r"), "nv er")

    def test_merge_by_reading_and_preserve_raw_order(self):
        first = self.table("zi", "行\txíng\t24\n形\txíng\t1000\n型\txíng\t1001\n"
                                 "行\txìng\t1200\n行\tháng\t2\n")
        second = self.table("jichu", "行\txíng\t100\n刑\txíng\t1000\tcomment\n"
                                    "银行\tyín háng\t10\n")
        out = StringIO()
        self.assertEqual(wx.build([first, second], out), (3, 6))
        rows = [s for s in out.getvalue().splitlines() if not s.startswith("#")]
        self.assertEqual(rows, ["hang\t行:38", "xing\t行:385,型:375,形:375,刑:375",
                                "yin hang\t银行:125"])

    def test_missing_bad_and_zero_weights_preserve_text(self):
        table = self.table("words", "茶π\tchá pài\t10s\n𠽝\tniú\n噷\thm\t0\n")
        self.assertEqual(list(wx.entries(table)), [
            ("cha pai", "茶π", 0), ("niu", "𠽝", 0), ("hm", "噷", 0)])
        self.assertEqual(wx.score_of(0), 0)
        self.assertEqual(wx.score_of(10**9), 1000)

    def test_reject_unrepresentable_input(self):
        for row in ["坏:词\thuài cí", "坏,词\thuài cí", "错\tcuo4", "错\tcuò;xx", "缺少拼音"]:
            with self.subTest(row=row), self.assertRaises(ValueError):
                list(wx.entries(self.table("malformed", row + "\n")))
        path = self.root / "header"
        path.write_text("---\nname: missing-terminator\n", encoding="utf-8")
        with self.assertRaisesRegex(ValueError, "header"):
            list(wx.entries(path))

    def test_pinned_input_is_checked_before_conversion(self):
        table = self.table("dict", "世\tshì\t1\n")
        with self.assertRaisesRegex(ValueError, "SHA-256"):
            wx.verify(table, "0" * 64)


class WanxiangGrammar(unittest.TestCase):
    # Minimal Rime::Grammar/1.0 double array. One block per byte makes the
    # transition bases explicit. 一 has a zero low byte (the 0xe1 escape).
    @staticmethod
    def fixture():
        labels = [0, 0xe1, 0x8e, 0x99, 0x7d, ord("$")]  # 一好$
        values = {4: 105000, 5: 130000}
        units = [0] * (256 * (len(labels) + 1))
        for depth, label in enumerate(labels):
            index = depth * 256 + label
            base = (depth + 1) * 256
            units[index] = ((index ^ base) << 10) | label
            if depth in values:
                units[index] |= 0x100
                units[base] = 0x80000000 | values[depth]
        header = struct.pack("<36sII", b"Rime::Grammar/1.0", len(units), 4)
        return header + struct.pack(f"<{len(units)}I", *units)

    def test_pack_collocation_and_sentence_end(self):
        with tempfile.TemporaryDirectory() as tmp:
            source = Path(tmp) / "source.gram"
            dest = Path(tmp) / "model.bin"
            packer = os.getenv("WANXIANG_PACKER", "build/native/pack_grammar")
            command = [packer, source, dest]
            source.write_bytes(self.fixture())
            subprocess.run(command, capture_output=True, check=True)
            counts = bytearray(0x6000 * 4)
            counts[(ord("一") - 0x4000) * 4] = 1
            # ln(w) - 8 for the word boundary and ln(w) - 12 for the ending.
            expected = (b"WXGRAM1\0" + counts + struct.pack(">HB", ord("好"), 20)
                        + counts + struct.pack(">HHB", ord("好"), ord("$"), 8)
                        + bytes(3 * len(counts)))
            self.assertEqual(dest.read_bytes(), expected)
            source.write_bytes(self.fixture()[:-1])
            self.assertNotEqual(subprocess.run(command, capture_output=True).returncode, 0)
            self.assertEqual(dest.read_bytes(), expected)


if __name__ == "__main__":
    unittest.main()
