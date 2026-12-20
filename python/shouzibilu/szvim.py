"""Launch the standalone native szvim included in this wheel."""

import os
from pathlib import Path
import sys

BINARY = Path(__file__).resolve().parent / "bin" / "szvim"


def main() -> int:
    """Pass arguments and the controlling terminal directly to szvim."""
    try:
        os.execv(BINARY, [str(BINARY), *sys.argv[1:]])
    except OSError as exc:
        print(f"Cannot launch {BINARY} ({exc.strerror})", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
