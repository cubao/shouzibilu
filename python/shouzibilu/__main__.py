"""Show package entry points. Forward legacy editor arguments."""

import sys

from .szvim import main as launch

USAGE = """手自笔录 · shouzibilu

  python3 -m shouzibilu                          显示入口说明
  python3 -m shouzibilu.szvim [options] [file]   启动内置的独立编辑器
  python3 -m shouzibilu.install [--dir DIR]      复制独立程序到 ~/.local/bin 或指定目录

  szvim --help
  python3 -m shouzibilu.szvim --shuangpin xiaohe --layout dvorak-mod notes.txt
  python3 -m shouzibilu.install --help

  也可以在 Python 中使用 from shouzibilu import Editor
  使用内置中文输入时请先把系统输入源切换到英文。
"""


def main() -> int:
    if len(sys.argv) == 1 or sys.argv[1] in ("-h", "--help"):
        print(USAGE, flush=True)
        if len(sys.argv) == 1:
            return 0
    return launch()


if __name__ == "__main__":
    raise SystemExit(main())
