"""Run against the installed wheel, not the source tree."""

from shouzibilu import Editor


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
assert e.segment("nihk")["boundaries"] == [0, 2, 4]
type_keys(e, "inihkuijx ")
assert e.text == "你好世界"
print(
    "OK: Python editor, candidate engine, Unicode, visual search, learning and double pinyin"
)
