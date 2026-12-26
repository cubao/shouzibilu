"""Run against the installed wheel, not the source tree."""

import filecmp
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

from shouzibilu import Editor
from shouzibilu.szvim import BINARY


def type_keys(e, text):
    for key in text:
        e.key(key)


e = Editor("😀")
assert e.mode == "NORMAL" and not e.english
type_keys(e, "anihao")
assert e.candidates[0] == "你好" and e.composition == "nihao"
e.key(" ")
assert e.cursor == 3 and e.text == "😀你好"
e.key("Shift")
type_keys(e, "abc")
e.key("Escape")
assert e.mode == "NORMAL" and e.english
type_keys(e, "0x")
assert e.text == "你好abc" and e.composition == ""
e.key("u")
assert e.text == "😀你好abc"
e.paste("😀你好")
type_keys(e, "0vll")
assert e.selection == (0, 3)
e.key("*")
assert e.highlight == "😀你好" and e.cursor == 3
wx = e.query("wanxiangpinyin")["candidates"][0]
assert wx["text"] == "万象拼音" and wx["consumed"] == 14
assert wx["segments"] == [{"key": "wan xiang pin yin", "word": "万象拼音"}]
assert e.query("wokuaibuzouguolai")["candidates"][0]["text"] == "我快步走过来"
assert e.query("zhaiquanma")["candidates"][0]["text"] == "债券吗"
assert any(word["word"] == "你好" for word in e.dump_user())
# The same tied paths as the WASM session's thpjkhue (double pinyin).
tied = e.query("tangpankangshe")["candidates"][3:6]
assert [c["text"] for c in tied] == ["汤盘康摄", "汤盘抗社", "汤盘扛设"]
assert len({c["score"] for c in tied}) == 1
del e

e = Editor("😀a\n中b\n𠀀c")
assert e.line_numbers and e.expand_tab
type_keys(e, "Vj")
assert e.mode == "VISUAL LINE" and e.ranges == [(0, 6)] and e.selection == (0, 6)
e.key("Ctrl+V")
e.key("j")
assert e.mode == "VISUAL BLOCK" and e.ranges == [(0, 1), (3, 4), (6, 7)]
type_keys(e, "cnihao ")
e.key("Escape")
assert e.text == "你好a\n你好b\n你好c"
e.key("u")
assert e.text == "😀a\n中b\n𠀀c"
type_keys(e, ":set nu! noet")
assert e.mode == "COMMAND" and e.command == ":set nu! noet"
e.key("Enter")
assert not e.line_numbers and not e.expand_tab
type_keys(e, ":set")
e.key("Enter")
assert e.message == "nonumber noexpandtab ts=4 sw=4"
type_keys(e, "ggi")
e.key("Tab")
e.key("Control")
type_keys(e, "make")
assert e.text.startswith("\tmake")
del e

e = Editor(ziranma=True, lm=False)
assert e.query("wjxdpnyn")["candidates"][0]["text"] == "万象拼音"
assert e.query("wokybuzbgoll")["candidates"][0]["text"] != "我快步走过来"
assert e.segment("nihk")["boundaries"] == [0, 2, 4]
type_keys(e, "inihkuijx ")
assert e.text == "你好世界"
del e

e = Editor("one muchlonger last\nnext\nend", shuangpin="xiaohe")
type_keys(e, "ciwnihc ")
e.key("Escape")
type_keys(e, "w.w.")
assert e.text == "你好 你好 你好\nnext\nend"
type_keys(e, "uVj>>gv")
assert e.mode == "VISUAL LINE"
assert e.text[slice(*e.selection)] == "    你好 你好 last\n    next\n"
type_keys(e, "<ini")
assert e.pages > 1 and e.page == 0
first = e.candidates
type_keys(e, "[,,")
assert e.candidates == first
type_keys(e, "]" * (e.pages - 1))
last = e.candidates
type_keys(e, ".]")
assert e.page == e.pages - 1 and e.candidates == last and last != first
del e

e = Editor(shuangpin="microsoft", config={"shuangpin": "xiaohe"})
assert e.query("bzj;")["candidates"][0]["text"] == "北京"
del e
try:
    Editor(shuangpin="unknown")
except ValueError as exc:
    assert "unknown" in str(exc)
else:
    raise AssertionError("invalid double pinyin scheme accepted")


def run(*args, success=True, **options):
    p = subprocess.run(args, stdin=subprocess.DEVNULL, capture_output=True, text=True, **options)
    assert (p.returncode == 0) == success, (args, p.returncode, p.stdout, p.stderr)
    if success:
        assert not p.stderr, p.stderr
    return p.stdout if success else p.stderr


# Test each public entry in an empty working directory. Never touch the user's home.
with tempfile.TemporaryDirectory() as tmp:
    def module(name, *args, **options):
        return run(sys.executable, "-m", name, *args, cwd=tmp,
                   env={**os.environ, "HOME": tmp}, **options)

    assert BINARY.is_file() and os.access(BINARY, os.X_OK)
    info = module("shouzibilu")
    assert "python3 -m shouzibilu.szvim" in info and "python3 -m shouzibilu.install" in info
    assert run(BINARY, "--help") == module("shouzibilu.szvim", "--help")
    assert json.loads(module("shouzibilu.szvim", "--export-layout", "dvorak-mod"))["KeyF"][0] == "i"
    assert json.loads(module("shouzibilu", "--export-layout", "qwerty"))["KeyQ"][0] == "q"
    assert "--force" in module("shouzibilu.install", "--help")
    assert Path(module("shouzibilu.install", "--print-path").strip()) == BINARY
    installed = Path(tmp, ".local/bin/szvim")
    assert not installed.exists()
    module("shouzibilu.install")
    assert filecmp.cmp(BINARY, installed, shallow=False) and not installed.samefile(BINARY)
    assert run(installed, "--help", cwd=tmp, env={"PATH": ""}) == run(BINARY, "--help")
    installed.write_bytes(b"keep")
    assert "--force" in module("shouzibilu.install", "--dir", installed.parent, success=False)
    assert installed.read_bytes() == b"keep"
    module("shouzibilu.install", "--prefix", installed.parent.parent, "--force")
    assert filecmp.cmp(BINARY, installed, shallow=False)

print("OK: Python editor, repeat, gv, candidate paging, double pinyin, wheel CLI and standalone install")
