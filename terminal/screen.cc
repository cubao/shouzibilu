// GPL-3.0. Clip logical lines by terminal cells, not UTF-8 byte count.
#include "screen.h"

#include <sys/ioctl.h>
#include <unistd.h>

#include <algorithm>
#include <cwchar>

namespace szvim {
namespace {
int Width(char32_t c, size_t col) {
  if (c == '\t') return 4 - (col % 4);
  return wcwidth(static_cast<wchar_t>(c));
}

// Never copy file / clipboard / filename control bytes into the terminal.
void Cell(std::string& out, char32_t c, int width) {
  if (c == '\t')
    out.append(width, ' ');
  else if (width < 0 || c < 32 || (c >= 127 && c < 160))
    out += '?';
  else
    out += Encode(View(&c, 1));
}

size_t Cells(View s) {
  size_t col = 0;
  for (auto c : s) {
    int w = Width(c, col);
    col += w < 0 ? 1 : w;
  }
  return col;
}

void Row(std::string& out, int y) { out += "\033[" + std::to_string(y) + ";1H\033[0m\033[2K"; }

void Label(std::string& out, View label, size_t cols, bool tail = false) {
  if (tail) {
    size_t n = Cells(label);
    while (n > cols && !label.empty()) {
      n -= std::min(n, Cells(label.substr(0, 1)));
      label.remove_prefix(1);
    }
  }
  size_t col = 0;
  for (auto c : label) {
    int w = Width(c, col);
    col += w < 0 ? 1 : w;
    if (col > cols) break;
    Cell(out, c, w);
  }
}

Text Preedit(const Composition& c) {
  Text s;
  for (size_t i = 0; i <= c.raw.size(); ++i) {
    if (i && i < c.raw.size() &&
        std::binary_search(c.split.path.begin(), c.split.path.end(), int(i)))
      s += ' ';
    if (i == c.caret) s += '|';
    if (i < c.raw.size()) s += c.raw[i];
  }
  return s;
}
}  // namespace

void Screen::Draw(const Editor& e, const Document& file, View command, View message) {
  winsize win{};
  ioctl(STDOUT_FILENO, TIOCGWINSZ, &win);
  const size_t rows = std::max(3, win.ws_row ? int(win.ws_row) : 24);
  const size_t cols = std::max(3, win.ws_col ? int(win.ws_col) : 80);
  const auto& c = e.composition();
  const auto& text = e.text();
  auto cursor = e.cursor();
  size_t height = rows - (c.raw.empty() ? 2 : 3);
  height = std::max<size_t>(1, height);

  // Keep a logical row/column viewport. Only expand tabs on visible rows.
  size_t line = std::count(text.begin(), text.begin() + cursor, '\n');
  size_t start = cursor ? text.rfind('\n', cursor - 1) : Text::npos;
  start = start == Text::npos ? 0 : start + 1;
  size_t col = Cells(View(text).substr(start, cursor - start));
  size_t width = cursor < text.size() ? std::max(1, Width(text[cursor], col)) : 1;
  if (line < top_) top_ = line;
  if (line >= top_ + height) top_ = line + 1 - height;
  if (col < left_) left_ = col;
  if (col + width > left_ + cols) left_ = std::min(col, col + width - cols);
  size_t first = start;
  for (size_t i = top_; i < line && first; ++i) {
    auto a = first >= 2 ? text.rfind('\n', first - 2) : Text::npos;
    first = a == Text::npos ? 0 : a + 1;
  }
  auto sel = e.Selection();
  auto pat = e.Highlight();
  auto next =
      pat.empty() ? Text::npos : text.find(pat, first >= pat.size() ? first - pat.size() : 0);
  std::string out = "\033[?25l";
  size_t i = first;
  for (size_t y = 1; y <= height; ++y) {
    Row(out, y);
    if (i > text.size()) {
      out += "\033[34m~";
      continue;
    }
    int style = 0;
    for (size_t x = 0; i < text.size() && text[i] != '\n'; ++i) {
      if (x >= left_ + cols) {
        i = std::min(text.size(), text.find('\n', i));
        break;
      }
      int w = Width(text[i], x);
      auto end = x + (w < 0 ? 1 : w);
      if (x >= left_ && end <= left_ + cols) {
        if (next != Text::npos && i >= next + pat.size()) next = text.find(pat, i);
        int target = i >= sel.start && i < sel.end ? 1 : i >= next ? (next == cursor ? 2 : 3) : 0;
        if (target != style) {
          style = target;
          out += style == 1   ? "\033[7m"
                 : style == 2 ? "\033[30;46m"
                 : style == 3 ? "\033[30;43m"
                              : "\033[0m";
        }
        Cell(out, text[i], w);
      } else if (x < left_ && end > left_)
        out.append(end - left_, ' ');
      x = end;
    }
    ++i;
  }

  Row(out, height + 1);
  Text status = Decode(std::string(" ") + e.ModeName() + " ");
  if (e.mode() == Mode::Insert || e.mode() == Mode::Search) status += e.english() ? U"EN " : U"中 ";
  if (text != file.saved()) status += U"[+] ";
  status += Decode(std::to_string(line + 1) + ":" + std::to_string(cursor - start + 1) + "  ");
  status += file.path().empty() ? U"[No Name]" : Decode(file.path());
  out += "\033[7m";
  Label(out, status, cols);
  out += "\033[K";
  Row(out, height + 2);
  Text prompt;
  if (!command.empty())
    prompt = command;
  else if (e.mode() == Mode::Search)
    prompt = (e.backwards() ? U"?" : U"/") + e.search();
  if (!c.raw.empty()) {
    prompt += Preedit(c);
    Label(out, prompt, cols, true);
    Row(out, rows);
    Text choices;
    if (c.pages() > 1)
      choices = Decode(std::to_string(c.page + 1) + "/" + std::to_string(c.pages()) + " ");
    size_t offset = c.page * Composition::page_size;
    for (size_t n = 0; n < Composition::page_size && n + offset < c.candidates.size(); ++n) {
      choices += static_cast<char32_t>('1' + n);
      choices += U" " + Decode(c.candidates[n + offset].text) + U"  ";
    }
    Label(out, choices, cols);
  } else if (!prompt.empty())
    Label(out, prompt, cols, true);
  else if (!message.empty())
    Label(out, message, cols);
  else
    Label(out,
          e.mode() == Mode::Insert ? U"Shift / Ctrl+Space 中英    Esc NORMAL"
                                   : U"i INSERT    v VISUAL    / Search    :w :q :wq",
          cols);

  bool prompt_cursor = !command.empty() || e.mode() == Mode::Search;
  size_t y = prompt_cursor ? height + 2 : line - top_ + 1;
  size_t x = prompt_cursor ? std::min(cols, Cells(prompt) + 1) : col - left_ + 1;
  out += (prompt_cursor || e.mode() == Mode::Insert) ? "\033[6 q" : "\033[2 q";
  out += "\033[0m\033[" + std::to_string(y) + ";" + std::to_string(x) + "H\033[?25h";
  size_t n = 0;
  while (n < out.size()) {
    auto written = write(STDOUT_FILENO, out.data() + n, out.size() - n);
    if (written <= 0) break;
    n += written;
  }
}
}  // namespace szvim
