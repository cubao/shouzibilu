"""Offline Vim-style editor and pinyin IME. All offsets count Unicode code points."""

import json
import mmap
import struct
from typing import Optional

from . import _core
from .szvim import BINARY

# terminal/resources.S puts the dictionary and model next to this header.
# Use the same bytes as the standalone program, even in a stripped wheel.
_MARKER = b"SZVIM:assets:v1\0"
_SIZES = struct.Struct("=II")


class Editor(_core.Session):
    """One buffer, register, undo history and private IME learning state."""

    def __init__(
        self,
        text: str = "",
        *,
        shuangpin: Optional[str] = None,
        ziranma: bool = False,
        lm: bool = True,
        config: Optional[dict] = None,
    ) -> None:
        options = {"max_candidates": 50, **(config or {})}
        if shuangpin is not None:
            options["shuangpin"] = shuangpin
        elif ziranma:
            options["shuangpin"] = "ziranma"
        config_json = json.dumps(options, ensure_ascii=False)
        with BINARY.open("rb") as binary, mmap.mmap(
            binary.fileno(), 0, access=mmap.ACCESS_READ
        ) as data:
            header = data.find(_MARKER)
            start = header + len(_MARKER) + _SIZES.size
            if header < 0 or start > len(data):
                raise RuntimeError("Missing dictionary header in packaged szvim")
            dictionary, model = _SIZES.unpack_from(data, start - _SIZES.size)
            split = start + dictionary
            if not dictionary or split > len(data):
                raise RuntimeError("Incomplete dictionary in packaged szvim")
            end = split + model if lm and split + model <= len(data) else split
            with memoryview(data) as view:
                super().__init__(text, config_json, view[start:split], view[split:end])

    def query(self, code: str) -> dict:
        """Return the same candidates, consumed lengths and segments as np_query."""
        return json.loads(super().query(code))

    def segment(self, code: str) -> dict:
        return json.loads(super().segment(code))

    def dump_user(self) -> list:
        """Pass back as config['user_freq'] to restore learning."""
        return json.loads(super().dump_user())
