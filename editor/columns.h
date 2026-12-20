// GPL-3.0. One column model for rectangular selections, tabs and the terminal.
#pragma once
#include <cwchar>

#include "utf8.h"

namespace szvim {
constexpr size_t kTabStop = 4, kShiftWidth = 4;

inline size_t Width(char32_t c, size_t column) {
  if (c == '\t') return kTabStop - column % kTabStop;
  if (c < 128) return 1;
  int w = ::wcwidth(static_cast<wchar_t>(c));
  if (w >= 0) return static_cast<size_t>(w);
  // Embedders (notably native tests and Python) may run under LC_CTYPE=C.
  // Avoid changing their locale just to measure common CJK characters.
  if ((c >= 0x300 && c <= 0x36f) || (c >= 0xfe00 && c <= 0xfe0f) || c == 0x200d) return 0;
  return (c >= 0x1100 && c <= 0x115f) || (c >= 0x2e80 && c <= 0xa4cf) ||
                 (c >= 0xac00 && c <= 0xd7a3) || (c >= 0xf900 && c <= 0xfaff) ||
                 (c >= 0xfe10 && c <= 0xfe19) || (c >= 0xfe30 && c <= 0xfe6f) ||
                 (c >= 0xff01 && c <= 0xff60) || (c >= 0xffe0 && c <= 0xffe6) ||
                 (c >= 0x1f300 && c <= 0x1faff) || (c >= 0x20000 && c <= 0x3fffd)
             ? 2
             : 1;
}

inline size_t Cells(View s, size_t start = 0) {
  size_t col = start;
  for (char32_t c : s) col += Width(c, col);
  return col - start;
}
}  // namespace szvim
