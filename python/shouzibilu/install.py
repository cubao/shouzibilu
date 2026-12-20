"""Copy the packaged szvim to a directory outside the Python environment."""

import argparse
import os
from pathlib import Path
import shutil
import sys
import tempfile

from .szvim import BINARY


def install(directory: Path, *, force: bool = False) -> Path:
    """Atomically install an independent, executable copy without changing PATH."""
    directory = directory.expanduser()
    directory.mkdir(parents=True, exist_ok=True)
    target = directory / "szvim"
    if directory.resolve() / "szvim" == BINARY:
        return target
    with tempfile.TemporaryDirectory(dir=directory, prefix=".szvim-") as tmp:
        staged = Path(tmp) / "szvim"
        shutil.copyfile(BINARY, staged)
        staged.chmod(0o755)
        if force:
            os.replace(staged, target)
        else:
            os.link(staged, target)  # exclusive, even if another install races us
    return target


def main() -> int:
    parser = argparse.ArgumentParser(
        prog="python3 -m shouzibilu.install",
        description="复制内置的独立 szvim，可脱离 Python 运行。不会修改 PATH。",
    )
    where = parser.add_mutually_exclusive_group()
    where.add_argument("--dir", "--bin-dir", type=Path, help="安装目录，默认 ~/.local/bin")
    where.add_argument("--prefix", type=Path, help="安装到 PREFIX/bin")
    parser.add_argument("--force", action="store_true", help="替换已有的 szvim")
    parser.add_argument("--print-path", action="store_true", help="只输出包内程序路径")
    args = parser.parse_args()
    if args.print_path:
        print(BINARY)
        return 0
    directory = args.prefix / "bin" if args.prefix else args.dir or Path("~/.local/bin")
    try:
        installed = install(directory, force=args.force)
    except FileExistsError:
        print(f"{directory.expanduser() / 'szvim'} 已存在，可用 --force 替换", file=sys.stderr)
        return 1
    except OSError as exc:
        print(f"安装失败 ({exc})", file=sys.stderr)
        return 1
    print(f"已安装 {installed}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
