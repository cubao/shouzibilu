"""Run the actual installed or standalone szvim under a pseudo-terminal."""

import os
from pathlib import Path
import pty
import select
import shutil
import subprocess
import sys
import tempfile
import termios
import time

exe = str(Path(shutil.which(sys.argv[1]) or sys.argv[1]).resolve())
esc = b"\x1b"
shift = b"\x1b[57441;2:1u\x1b[57441;1:3u"


def edit(args, keys, expected=(), after_load=None, env=None):
    master, slave = pty.openpty()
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
        assert b"\x1b[<u" in output and after == before, (output[-65:], before, after)
        for s in expected:
            assert s.encode() in output, (s, output[-600:])
    finally:
        if proc.poll() is None:
            proc.kill()
        proc.wait()
        os.close(slave)
        os.close(master)


with tempfile.TemporaryDirectory() as tmp:
    os.chdir(tmp)  # no repo assets or system Vim needed
    path = Path("note.txt")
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

print(
    "OK: standalone editor, keyboard protocols, visual search, save/quit, terminal restore"
)
