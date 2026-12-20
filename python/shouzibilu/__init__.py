"""Offline Vim-style editor and pinyin IME. Offsets count Unicode code points."""

__all__ = ["Editor", "main"]


def __getattr__(name: str):
    # The CLI and installer only need the standalone executable.
    if name == "Editor":
        from ._editor import Editor

        return Editor
    raise AttributeError(name)


def main() -> int:
    """Launch the bundled editor (backwards-compatible console entry)."""
    from .szvim import main as launch

    return launch()
