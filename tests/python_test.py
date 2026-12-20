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
del e

e = Editor(ziranma=True, lm=False)
assert e.segment("nihk")["boundaries"] == [0, 2, 4]
type_keys(e, "inihkuijx ")
assert e.text == "你好世界"
print(
    "OK: Python editor, candidate engine, Unicode, visual search, learning and double pinyin"
)
