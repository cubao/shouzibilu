"""Offline Vim-style editor and pinyin IME. All offsets count Unicode code points."""

import json
import sys
from typing import Optional

from . import _core

__all__ = ["Editor", "main"]


class Editor(_core.Session):
    """One buffer, register, undo history and private IME learning state."""

    def __init__(
        self,
        text: str = "",
        *,
        ziranma: bool = False,
        lm: bool = True,
        config: Optional[dict] = None,
    ) -> None:
        options = {"max_candidates": 50, **(config or {})}
        super().__init__(text, json.dumps(options, ensure_ascii=False), ziranma, lm)

    def query(self, code: str) -> dict:
        """Return the same candidates, consumed lengths and segments as np_query."""
        return json.loads(super().query(code))

    def segment(self, code: str) -> dict:
        return json.loads(super().segment(code))

    def dump_user(self) -> list:
        """Pass back as config['user_freq'] to restore learning."""
        return json.loads(super().dump_user())


def main() -> int:
    """Start the interactive POSIX terminal editor."""
    return _core.run(sys.argv[1:])
