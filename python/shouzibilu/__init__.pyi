from typing import Literal, Optional, TypedDict

class _Segment(TypedDict):
    key: str
    word: str

class _Candidate(TypedDict):
    text: str
    consumed: int
    score: float
    segments: list[_Segment]

class _UserEntry(TypedDict):
    pinyin: str
    word: str
    count: int

class _Input(TypedDict):
    input: str

class _QueryResult(_Input, total=False):
    error: str
    candidates: list[_Candidate]

class _SegmentResult(_Input, total=False):
    error: str
    boundaries: list[int]
    path: list[int]

class Editor:
    def __init__(
        self,
        text: str = "",
        *,
        shuangpin: Optional[str] = None,
        ziranma: bool = False,
        lm: bool = True,
        config: Optional[dict] = None,
    ) -> None: ...
    def key(self, key: str, /) -> None: ...
    def paste(self, text: str, /) -> None: ...
    def query(self, code: str) -> _QueryResult: ...
    def segment(self, code: str) -> _SegmentResult: ...
    def dump_user(self) -> list[_UserEntry]: ...
    @property
    def text(self) -> str: ...
    @property
    def cursor(self) -> int: ...
    @property
    def selection(self) -> tuple[int, int]: ...
    @property
    def ranges(self) -> list[tuple[int, int]]: ...
    @property
    def line_numbers(self) -> bool: ...
    @property
    def expand_tab(self) -> bool: ...
    @property
    def command(self) -> str: ...
    @property
    def message(self) -> str: ...
    @property
    def mode(
        self,
    ) -> Literal[
        "NORMAL", "VISUAL", "VISUAL LINE", "VISUAL BLOCK", "INSERT", "SEARCH", "COMMAND"
    ]: ...
    @property
    def english(self) -> bool: ...
    @property
    def composition(self) -> str: ...
    @property
    def candidates(self) -> list[str]: ...
    @property
    def page(self) -> int: ...
    @property
    def pages(self) -> int: ...
    @property
    def highlight(self) -> str: ...

def main() -> int: ...
