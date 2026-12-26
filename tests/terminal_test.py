"""Run the actual installed or standalone szvim under a pseudo-terminal."""

import fcntl
import json
import os
from pathlib import Path
import pty
import re
import select
import shutil
import struct
import subprocess
import sys
import tempfile
import termios
import time

exe = str(Path(shutil.which(sys.argv[1]) or sys.argv[1]).resolve())
# Ignore local preferences, then set explicit values in precedence tests.
for key in (
    "SHOUZIBILU_KEYBOARDLAYOUT", "SHOUZIBILU_SHUANGPIN", "SHOUZIBILU_PUNCT_STYLE",
    "SHOUZIBILU_PAGING_KEYS", "SHOUZIBILU_FUZZY",
):
    os.environ.pop(key, None)
esc = b"\x1b"
shift = b"\x1b[57441;2:1u\x1b[57441;1:3u"


def edit(args, keys, expected=(), after_load=None, env=None, size=(24, 80)):
    master, slave = pty.openpty()
    fcntl.ioctl(slave, termios.TIOCSWINSZ, struct.pack("HHHH", *size, 0, 0))
    before = termios.tcgetattr(slave)
    proc = subprocess.Popen(
        [exe, *args], stdin=slave, stdout=slave, stderr=slave, env=env
    )
    output = bytearray()
    try:
        deadline = time.monotonic() + 15
        sent = False
        while time.monotonic() < deadline:
            if select.select([master], [], [], 0.1)[0]:
                output.extend(os.read(master, 65536))
                if not sent and b"\x1b[?25h" in output:
                    assert b"\x1b[>31u" in output
                    if after_load:
                        after_load()
                    os.write(master, keys)
                    sent = True
            elif proc.poll() is not None:
                break
        assert proc.poll() == 0, (proc.poll(), output[-600:])
        after = termios.tcgetattr(slave)
        # Darwin sets the transient PENDIN bit when ICANON is re-enabled.
        after[3] &= ~getattr(termios, "PENDIN", 0)
        assert b"\x1b[?1004h" in output and b"\x1b[?1004l" in output
        assert b"\x1b[<u" in output and after == before, (output[-65:], before, after)
        for s in expected:
            assert s.encode() in output, (s, output[-600:])
        return bytes(output)
    finally:
        if proc.poll() is None:
            proc.kill()
        proc.wait()
        os.close(slave)
        os.close(master)


def cli(*args, success=True):
    result = subprocess.run([exe, *args], stdin=subprocess.DEVNULL, capture_output=True)
    assert (result.returncode == 0) == success, (args, result.stderr)
    return (result.stdout if success else result.stderr).decode()


def physical(table, keys):
    """Type a logical key sequence using US keyboard input bytes."""
    inverse = {
        char: us[code][shift]
        for code, pair in table.items()
        for shift, char in enumerate(pair)
    }
    return "".join(inverse.get(c, c) for c in keys).encode()


with tempfile.TemporaryDirectory() as tmp:
    os.chdir(tmp)  # no repo assets or system Vim needed
    path = Path("note.txt")

    # Flags must work even with no tty, outside the repo, including a safe
    # export that never truncates a file the user has already customized.
    help_text = cli("--help")
    names = ["qwerty", "dvorak", "dvorak-mod", "colemak"]
    schemes = {
        "ziranma": "nihkuijx",
        "xiaohe": "nihcuijp",
        "microsoft": "nihkuijx",
        "sogou": "nihkuijx",
        "smartabc": "nihkvijx",
        "jiajia": "nihdiijm",
        "ziguang": "nihqiijd",
        "guobiao": "nihcuijt",
        "shoudao": "nihdeijr",
    }
    for option in [*names, *schemes, "SHOUZIBILU_SHUANGPIN", "SHOUZIBILU_KEYBOARDLAYOUT", "--novim"]:
        assert option in help_text, option
    assert "--fuzzy" in help_text and "SHOUZIBILU_FUZZY" in help_text
    assert "--punct" in help_text and "zh" in help_text and "tw" in help_text
    assert "--paging-keys" in help_text and "SHOUZIBILU_PAGING_KEYS" in help_text
    for invalid in ["abc", "1.", "[]]", ";;", "。！"]:
        assert "--paging-keys" in cli("--paging-keys", invalid, success=False)
    # An external complete dictionary is accepted directly and leaves a local
    # binary cache for the next launch.
    custom_dict = Path("mini.dict.txt")
    custom_dict.write_text("de\t得:900\n", encoding="utf-8")
    path.write_bytes(b"")
    edit(["--dict", custom_dict, path], b"ide \x1b:wq\r")
    assert path.read_text() == "得"
    assert custom_dict.with_name(custom_dict.name + ".npdict").exists()
    assert "fuzzy pairs" in cli("--fuzzy", "bad", success=False)
    os.environ["SHOUZIBILU_FUZZY"] = "in/ing,an/ang"
    assert "--fuzzy" in cli("--help")
    os.environ["SHOUZIBILU_FUZZY"] = "bad"
    # An explicit disable flag must take precedence over a malformed environment value.
    assert "--fuzzy" in cli("--no-fuzzy", "--help")
    os.environ.pop("SHOUZIBILU_FUZZY")
    layouts = {name: json.loads(cli("--export-layout", name)) for name in names}
    us = layouts["qwerty"]
    assert layouts["dvorak-mod"]["KeyF"] == ["i", "I"]
    assert layouts["colemak"]["KeyL"] == ["i", "I"]
    assert layouts["dvorak"]["Minus"] == ["[", "{"]
    for name, table in layouts.items():
        assert set(table) == set(us)
        assert len(set(sum(table.values(), []))) == 95
    target = Path("my keys.json")
    cli("--export-keyboard-layout=dvorak(mod)", target)
    assert json.loads(target.read_text()) == layouts["dvorak-mod"]
    assert "File exists" in cli("--export-layout", "qwerty", target, success=False)
    assert json.loads(target.read_text()) == layouts["dvorak-mod"]
    assert "unknown" in cli("--shuangpin", "missing", success=False)
    assert "unknown" in cli("--export-layout", "missing", success=False)
    assert "missing value" in cli("--keyboard-layout", success=False)
    assert "unknown" in cli("--layout", "missing.json", success=False)

    # Exercise both embedded resources through the actual terminal editor.
    path.write_bytes(b"")
    edit([path], b"iwanxiangpinyin wokuaibuzouguolai \x1b:wq\r")
    assert path.read_text() == "万象拼音我快步走过来"

    # A hyphen in Chinese mode keeps the whole word literal, even when every
    # component also has candidates. Exercise both commit keys and a remap.
    path.write_bytes(b"")
    edit([path], b"itime-to-go\rnihao \x1b:wq\r", ["time-to-go |"])
    assert path.read_text() == "time-to-go你好"
    path.write_bytes(b"")
    edit(["--novim", "--layout", "dvorak", "--shuangpin", "xiaohe", path],
         physical(layouts["dvorak"], "time-to-go ") + b"\x13\x18")
    assert path.read_text() == "time-to-go"

    # Accept a leading dash as the option value. The flag wins over the
    # environment, and unbound keys fall through to ordinary punctuation.
    path.write_bytes(b"")
    frame = edit(["--paging-keys", "-=", path], b"ini=-.\x1b:wq\r",
                 env={**os.environ, "SHOUZIBILU_PAGING_KEYS": "bad"})
    assert re.findall(rb"ni \|  (\d+)/", frame) == [b"1", b"2", b"1"]
    assert path.read_text() == "你。"
    path.write_bytes(b"")
    frame = edit([path], b"ini\x1b[6~\x1b[5~]\x1b:wq\r",
                 env={**os.environ, "SHOUZIBILU_PAGING_KEYS": "none"})
    assert re.findall(rb"ni \|  (\d+)/", frame) == [b"1", b"2", b"1"]
    assert path.read_text() == "你】"

    # Fuzzy pairs reach the bundled engine from both the flag and the environment.
    path.write_bytes(b"")
    edit(["--fuzzy", "z/zh", path], b"izi \x1b:wq\r")
    assert path.read_text() == "只"
    path.write_bytes(b"")
    edit([path], b"izi \x1b:wq\r", env={**os.environ, "SHOUZIBILU_FUZZY": "z/zh"})
    assert path.read_text() == "只"

    # Remap editor commands, pinyin, shifted letters, and :wq, never paste.
    for name, table in layouts.items():
        flags = ["--keyboard-layout", name]
        if name == "dvorak-mod":
            flags = ["--keyboardlayout", "dvorak4tzx"]
        if name == "colemak":
            flags = ["--layout=colmak"]
        keys = (
            physical(table, "inihc ")
            + shift
            + physical(table, "Vim:?!")
            + b"\x1b[200~Raw[]{}q;\x1b[201~"
            + esc
            + physical(table, ":wq\r")
        )
        path.write_bytes(b"")
        edit([*flags, "--shuangpin", "xiaohe", path], keys)
        assert path.read_text() == "你好Vim:?!Raw[]{}q;", (name, path.read_bytes())

    # Files accept a full export as well as a few QWERTY overrides.
    env = {**os.environ, "SHOUZIBILU_KEYBOARDLAYOUT": str(target), "SHOUZIBILU_SHUANGPIN": "xiaohe"}
    path.write_bytes(b"")
    edit([path], physical(layouts["dvorak-mod"], "inihc \x1b:wq\r"), env=env)
    assert path.read_text() == "你好"
    target.write_text(json.dumps({"KeyQ": ["i", "I"], "KeyI": ["q", "Q"], "KeyA": ["一", "壹"]}))
    path.write_bytes(b"")
    # Physical Q sends i, physical I sends the q at the end of :wq.
    edit(["--layout", target, "--english", path], b"qaA\x1b:wi\r")
    assert path.read_text() == "一壹"
    for bad in ["{", "{}", '{"bad":["a","b"]}', '{"KeyA":["","X"]}', '{"KeyA":["X"]}']:
        target.write_text(bad)
        assert "--help" in cli("--layout", target, success=False)
    env["SHOUZIBILU_KEYBOARDLAYOUT"] = "dvorak"
    env["SHOUZIBILU_SHUANGPIN"] = "microsoft"
    path.write_bytes(b"")
    edit([path], physical(layouts["dvorak"], "ibzj; \x1b:wq\r"), env=env)
    assert path.read_text() == "北京"
    env["SHOUZIBILU_SHUANGPIN"] = env["SHOUZIBILU_KEYBOARDLAYOUT"] = "bad-default"
    path.write_bytes(b"")
    edit(["--full", "--layout=qwerty", path], b"inihao \x1b:wq\r", env=env)
    assert path.read_text() == "你好"
    for name, code in schemes.items():
        path.write_bytes(b"")
        edit(["--shuangpin=" + name, path], b"i" + code.encode() + b" \x1b:wq\r")
        assert path.read_text() == "你好世界", (name, path.read_bytes())

    # A Shift modifier without an alternate code still produces >.
    path.write_bytes(b"one longer last\nX\nY\nZ\n")
    edit([path], b"ciwnihao \x1bw.w.ujVj\x1b[46;2u>gv>:wq\r", ["VISUAL LINE"])
    assert path.read_text() == "你好 你好 last\n        X\n        Y\nZ\n", path.read_bytes()
    path.write_bytes(b"abcdefghij\n" * 12)
    frame = edit([path], b"G$ini[,.]]]]]]]].\x1b\x1b:q!\r", [
        " NORMAL   1:1    note.txt",
        " NORMAL  12:10   note.txt",
    ])
    pages = re.findall(rb"ni \|  (\d+)/(\d+)", frame)
    total = int(pages[0][1])
    assert total > 1 and [int(a) for a, _ in pages[:4]] == [1, 1, 1, 2], pages
    assert all(int(a) == total for a, _ in pages[-3:]), pages
    path.write_bytes(b"x\n" * 999 + b"a" * 1000)
    edit([path], b"G$:q\r", [" NORMAL 1000:1000  note.txt"])

    path.unlink()
    edit(
        [path],
        b"inihao " + shift + b"vim" + esc + b"0xuw:q\r:wq\r",
        ["你好", "NORMAL", "INSERT", "EN", "Unsaved changes"],
        env={**os.environ, "LC_ALL": "C"},
    )
    assert path.read_text() == "你好vim\n", path.read_bytes()

    # Kitty press/release, Shift+letter is not a tap, and normal mode stays literal.
    combo = b"\x1b[57441;2u\x1b[97:65;2;65u\x1b[97;2:3u\x1b[57441;1:3u"
    edit(
        ["--ziranma", path],
        b"A" + combo + b"nihk " + esc + b"0vl*rZ:wq\r",
        ["VISUAL", "你好"],
    )
    assert path.read_text() == "你好vimAZ好\n", path.read_bytes()

    # Modifier releases (left and right Control), chords, legacy F2 and NUL.
    ctrl_down = b"\x1b[57442;5:1u"
    ctrl_up = b"\x1b[57442;1:3u"
    ctrl = ctrl_down + ctrl_up
    right_ctrl = b"\x1b[57448;5u\x1b[57448;1:3u"
    ctrl_space = ctrl_down + b"\x1b[32;5u\x1b[32;5:3u" + ctrl_up
    ctrl_v = ctrl_down + b"\x1b[118;5u\x1b[118;5:2u\x1b[118;5:3u" + ctrl_up
    lost_focus = ctrl_down + b"\x1b[O\x1b[I" + ctrl_up
    path.write_bytes(b"")
    edit(
        [path],
        ctrl
        + b"i\x00"
        + ctrl_space
        + lost_focus
        + b"nihao "
        + ctrl
        + b"vim"
        + right_ctrl
        + b"nihao \x1bOQmake\x1b[12~nihao \x1b:wq\r",
        ["EN", "中"],
    )
    assert path.read_text() == "你好vim你好make你好", path.read_bytes()

    # Duplicate press/release notifications count as one tap in Insert and Search.
    for code, mask in [(57441, 2), (57442, 5), (57447, 2), (57448, 5)]:
        down = f"\x1b[{code};{mask}:1u".encode()
        up = f"\x1b[{code};1:3u".encode()
        tap = down * 2 + up * 2
        path.write_bytes(b"")
        edit(
            [path],
            b"i" + tap + b"eng" + tap + b"nihao " + esc + b"/" + tap + b"eng\r:wq\r",
            ["EN", "中", "eng你好"],
        )
        assert path.read_text() == "eng你好", (code, path.read_bytes())

    path.write_bytes(b"abc\n123\nXYZ\n")
    edit(
        [path],
        b"Vjduggl" + ctrl_v + b"jjI" + b"nihao " + esc + b"gg\x16jjx:wq\r",
        ["VISUAL LINE", "VISUAL BLOCK", "你好"],
    )
    assert path.read_text() == "你好bc\n你好23\n你好YZ\n", path.read_bytes()

    path.write_bytes(b"abcd\n\tZ\n1234\n")
    edit([path], b"\x16llljjr#uggl\x16jjd:wq\r", ["VISUAL BLOCK", "####Z"])
    assert path.read_bytes() == b"acd\n   Z\n134\n"

    # Absolute popup coordinates, first below the caret, then above the last line.
    path.write_bytes(b"x\n" * 8)
    screen = edit(
        [path],
        b"ini" + esc + esc + b"GAni" + esc + esc + b":set nu!\r:set\r:q\r",
        ["nonumber expandtab ts=4 sw=4"],
        size=(9, 100),
    )
    assert b"\x1b[1;3H\x1b[?25h" in screen
    assert b"\x1b[2;3H\x1b[0;30;46mni |" in screen
    assert b"\x1b[5;4H\x1b[0;30;46mni |" in screen
    assert b"\x1b[7;1H\x1b[?25h" in screen
    assert b"Ctrl+Space" not in screen

    recipe = Path("Makefile")
    recipe.write_bytes(b"test:\n")
    edit(["--english", recipe], b":set noet\ro\techo hi\x1b:wq\r")
    assert recipe.read_bytes() == b"test:\n\techo hi\n"
    edit(["--english", recipe], b"Go12\tX\x1b:wq\r")
    assert recipe.read_bytes() == b"test:\n\techo hi\n12  X\n"

    recipe.write_bytes(b"test:\n@echo first\n@echo second\n")
    edit([recipe], b":set noet nu!\rj\x16jI\t\x1bggO" + ctrl + b"# " + ctrl + b"nihao \x1b:wq\r")
    assert recipe.read_bytes() == "# 你好\ntest:\n\t@echo first\n\t@echo second\n".encode()

    # Bracketed paste bypasses pinyin; punctuation in a visual search is literal.
    path.write_bytes("文.*文.*\r\n末行\r\n".encode())
    edit([path], b"vll*xi\x00\x1b[200~Raw \xe6\x96\x87\x1b[201~\x03:wq\r")
    assert path.read_bytes() == "文.*Raw 文.*\r\n末行\r\n".encode(), path.read_bytes()

    path.write_bytes(b"a\nb")
    edit(["--english", "--no-lm", path], b"Gdd:wq\r")
    assert path.read_bytes() == b"a"
    edit([path], b"A123\x1b:q!\r")
    assert path.read_bytes() == b"a"
    edit([], b"inihao \x1b:w note.txt\r:wq second note.txt\r", ["File exists"])
    assert path.read_bytes() == b"a"
    assert Path("second note.txt").read_text() == "你好\n"

    # Legacy SS3 arrows and fast Esc + O must both work.
    path.write_bytes(b"ab")
    edit(["--english", path], b"\x1bOCxiY\x1bOtop\x1b:wq\r")
    assert path.read_bytes() == b"top\nYa"

    path.write_bytes(b"one\ntwo")
    edit([path], b"Gcc\x1b:w\rA3\x1b:wq\r")
    assert path.read_bytes() == b"one\n3"
    edit(
        [path],
        b"A!\x1b:wq\r:q!\r",
        ["File changed on disk"],
        after_load=lambda: path.write_bytes(b"external edit"),
    )
    assert path.read_bytes() == b"external edit"
    path.write_bytes(b"a\r\nb")
    edit([path], b"Gdd:w\rA2\x1b:wq\r")
    assert path.read_bytes() == b"a2"

    # --novim is a continuous editor. Home/End move within the current line,
    # Ctrl+S saves, and Ctrl+X exits after the file is saved.
    path.write_text("abc\ndef")
    edit(
        ["--novim", "--english", path],
        b"X\x1b[FY\x1b[HZ\x13\x18",
        ["EDIT", "Ctrl/Cmd+S"],
    )
    assert path.read_text() == "ZXabcY\ndef"

    # Vim keystrokes are ordinary text in this mode.
    path.write_text("")
    edit(["--novim", "--english", path], b"i:wq\x13\x18")
    assert path.read_text() == "i:wq"

    # Kitty CSI-u Command shortcuts use the same ordinary-editor actions when
    # a terminal forwards the Command key to the pty.
    path.write_text("abc")
    command_s = b"\x1b[115;9u"
    command_x = b"\x1b[120;9u"
    edit(["--novim", "--english", path], b"X" + command_s + command_x)
    assert path.read_text() == "Xabc"

    # A first quit request protects unsaved text. A second one discards it.
    path.write_text("abc")
    edit(["--novim", "--english", path], b"X\x18\x18", ["Unsaved changes"])
    assert path.read_text() == "abc"

    # All three punctuation styles reach the continuous editor. In simplified
    # Chinese `$`, `^` and `\\` become `￥`, `……` and `、`.
    path.write_text("")
    edit(["--novim", "--punct", "zh", path], b"$^" + b"\\" + b"\x13\x18")
    assert path.read_text() == "￥……、"
    path.write_text("")
    edit(["--novim", "--punct", "en", path], b"$^" + b"\\" + b"\x13\x18")
    assert path.read_text() == "$^\\"
    path.write_text("")
    edit(["--novim", "--punct", "tw", path], b"''\"" + b"\x13\x18")
    assert path.read_text() == "『』「"

    # Directory tabs keep the document tab, and the tree supports basic file
    # operations without involving the web editor.
    tree = Path("tree")
    tree.mkdir()
    opened = tree / "opened.txt"
    opened.write_text("opened\n")
    frame = edit(
        [opened], b"\x1b:Te\r\x1bgT\x1bgt\x1b:q!\r", ["DIRECTORY", "opened.txt", "[2/2]"]
    )
    assert b"[1/2]" in frame and b"[2/2]" in frame
    frame = edit(
        [tree], b"nnew.txt\rrrenamed.txt\rd:q!\r", ["new.txt", "Deleted"]
    )
    assert (tree / "renamed.txt").exists()
    assert not (tree / "opened.txt").exists()
    edit([tree], b"\r\x1b:q!\r", ["renamed.txt"])

print(
    "OK: standalone editor, layouts, 9 double pinyin schemes, env/CLI, repeat, gv, "
    "paging, modifiers, selections, popup, tabs, status, novim, save/quit, terminal restore"
)
