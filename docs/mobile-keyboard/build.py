"""用仓库自带的引擎和词典生成可离线试滑的单文件 HTML。GPL-3.0-only。"""

import base64
import gzip
import html
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
OUTPUT = ROOT / "build/mobile-keyboard.html"
MIN_SCORE = 430


def demo_dict():
    """保留全部单音节及常用多音节词条，沿用 v3 行格式和原始署名。"""
    with (ROOT / "data/naive_pinyin.dict.txt").open(encoding="utf-8") as source:
        for line in source:
            if line.startswith("#"):
                yield line
                continue
            spelling, entries = line.rstrip("\n").split("\t")
            if " " not in spelling:
                yield line
                continue
            kept = [
                entry
                for entry in entries.split(",")
                if int(entry.rsplit(":", 1)[1].rstrip("!")) >= MIN_SCORE
            ]
            if kept:
                yield spelling + "\t" + ",".join(kept) + "\n"


def encode(data):
    return base64.b64encode(gzip.compress(data, compresslevel=6, mtime=0)).decode(
        "ascii"
    )


def main():
    notices = [
        (ROOT / "NOTICE.md").read_text(encoding="utf-8"),
        f"四向滑键原型保留全部单音节及至少 {MIN_SCORE} 分的多音节词条，未打包搭配模型。",
        "源码 https://github.com/cubao/shouzibilu",
    ]
    for name in (
        "LICENSE",
        "third_party/fast_float/LICENSE",
        "third_party/mio/LICENSE",
        "third_party/yyjson/LICENSE",
        "third_party/unordered_dense/LICENSE",
    ):
        notices.extend([name, (ROOT / name).read_text(encoding="utf-8")])
    scripts = ["wasm/naive_pinyin.js", "ime-editor.js"]
    page = (HERE / "prototype.html.in").read_text(encoding="utf-8")
    page = page.replace("%%NOTICE%%", html.escape("\n".join(notices)))
    page = page.replace(
        "/* %%LIB%% */",
        "\n".join((ROOT / name).read_text(encoding="utf-8") for name in scripts),
    )
    page = page.replace(
        "%%WASM%%", encode((ROOT / "wasm/naive_pinyin.wasm").read_bytes())
    )
    page = page.replace("%%DICT%%", encode("".join(demo_dict()).encode("utf-8")))
    OUTPUT.parent.mkdir(exist_ok=True)
    OUTPUT.write_text(page, encoding="utf-8")
    print(OUTPUT)


if __name__ == "__main__":
    main()
