// GPL-3.0. Clip logical lines by terminal cells, not UTF-8 byte count.
#include "screen.h"

#include <sys/ioctl.h>
#include <unistd.h>

#include <algorithm>
#include <vector>

namespace szvim {
namespace {
// Never copy file / clipboard / filename control bytes into the terminal.
void Cell(std::string& out, char32_t c, size_t width) {
  if (c == '\t')
    out.append(width, ' ');
  else if (c < 32 || (c >= 127 && c < 160))
    out += '?';
  else
    out += Encode(View(&c, 1));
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
    size_t w = Width(c, col);
    col += w;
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
    if (i == c.caret) {
      if (!s.empty() && s.back() != ' ') s += ' ';
      s += '|';
    }
    if (i < c.raw.size()) s += c.raw[i];
  }
  return s;
}

void MoveTo(std::string& out, size_t y, size_t x) {
  out += "\033[" + std::to_string(y) + ";" + std::to_string(x) + "H";
}

// Overlay only the occupied cells. A fresh draw restores the text underneath
// without taking a line away from the viewport or moving the document cursor.
void Popup(std::string& out, const Composition& c, size_t y, size_t x, size_t height, size_t cols) {
  Text header = Preedit(c);
  if (c.pages() > 1)
    header += Decode("  " + std::to_string(c.page + 1) + "/" + std::to_string(c.pages()));
  std::vector<Text> lines{header};
  const size_t limit = std::min<size_t>(72, cols);
  size_t offset = c.page * Composition::page_size;
  for (size_t n = 0; n < Composition::page_size && n + offset < c.candidates.size(); ++n) {
    Text item = Text(1, '1' + n) + U" " + Decode(c.candidates[n + offset].text);
    if (n == 0 || Cells(lines.back()) + 2 + Cells(item) > limit)
      lines.push_back(std::move(item));
    else
      lines.back() += U"  " + item;
  }
  size_t width = 0;
  for (const auto& line : lines) width = std::max(width, Cells(line));
  width = std::min(cols, width);
  const size_t below = height - y, above = y - 1;
  const bool up = below < lines.size() && above > below;
  size_t available = up ? above : below;
  if (!available) {
    // Tiny terminal: the help row is the only space outside the buffer.
    available = 1;
    y = height + 1;
  }
  if (available == 1 && lines.size() > 1) lines[0] += U"  " + lines[1];
  if (lines.size() > available) lines.resize(available);
  size_t row = up ? y - lines.size() : y + 1;
  size_t left = std::min(x, cols + 1 - width);
  for (size_t i = 0; i < lines.size(); ++i) {
    MoveTo(out, row + i, left);
    out += i == 0 ? "\033[0;30;46m" : "\033[0;30;47m";
    Label(out, lines[i], cols + 1 - left, i == 0 && available > 1);
    auto n = Cells(lines[i]);
    if (n < width) out.append(width - n, ' ');
  }
}
}  // namespace

void Screen::Reset() {
  top_ = left_ = gutter_ = revision_ = 0;
}

void Screen::Draw(const Editor& e, const Document& file, View message) {
  Draw(e, file, message, 0, 1);
}

void Screen::Draw(const Editor& e, const Document& file, View message, size_t tab, size_t tabs) {
  winsize win{};
  ioctl(STDOUT_FILENO, TIOCGWINSZ, &win);
  const size_t rows = std::max(3, win.ws_row ? int(win.ws_row) : 24);
  const size_t cols = std::max(3, win.ws_col ? int(win.ws_col) : 80);
  const auto& c = e.composition();
  const auto& text = e.text();
  auto cursor = e.cursor();
  const size_t height = rows - 2;
  size_t gutter = 0;
  if (e.options().line_numbers) {
    if (!gutter_ || revision_ != e.revision()) {
      size_t total = 1 + std::count(text.begin(), text.end(), '\n');
      gutter_ = std::to_string(total).size() + 1;
      revision_ = e.revision();
    }
    if (gutter_ + kTabStop < cols) gutter = gutter_;
  }
  const size_t content = cols - gutter;

  // Keep a logical row/column viewport. Only expand tabs on visible rows.
  size_t line = std::count(text.begin(), text.begin() + cursor, '\n');
  size_t start = cursor ? text.rfind('\n', cursor - 1) : Text::npos;
  start = start == Text::npos ? 0 : start + 1;
  size_t col = Cells(View(text).substr(start, cursor - start));
  size_t width = cursor < text.size() ? std::max<size_t>(1, Width(text[cursor], col)) : 1;
  if (line < top_) top_ = line;
  if (line >= top_ + height) top_ = line + 1 - height;
  if (col < left_) left_ = col;
  if (col + width > left_ + content) left_ = std::min(col, col + width - content);
  if (col + width <= content) left_ = 0;
  size_t first = start;
  for (size_t i = top_; i < line && first; ++i) {
    auto a = first >= 2 ? text.rfind('\n', first - 2) : Text::npos;
    first = a == Text::npos ? 0 : a + 1;
  }
  auto selections = e.SelectionRanges();
  auto sel = selections.begin();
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
    if (gutter) {
      auto number = std::to_string(top_ + y);
      out += top_ + y == line + 1 ? "\033[36m" : "\033[90m";
      out.append(gutter - number.size() - 1, ' ');
      out += number + " \033[0m";
    }
    while (sel != selections.end() && sel->end <= i && sel->start < i) ++sel;
    bool empty = i == text.size() || text[i] == '\n';
    if (empty && sel != selections.end() && sel->start <= i && i <= sel->end)
      out += "\033[7m \033[0m";
    int style = 0;
    for (size_t x = 0; i < text.size() && text[i] != '\n'; ++i) {
      if (x >= left_ + content) {
        i = std::min(text.size(), text.find('\n', i));
        break;
      }
      size_t w = Width(text[i], x);
      auto end = x + w;
      if (x >= left_ && end <= left_ + content) {
        if (next != Text::npos && i >= next + pat.size()) next = text.find(pat, i);
        int target = sel != selections.end() && i >= sel->start && i < sel->end ? 1
                     : i >= next ? (next == cursor ? 2 : 3)
                                 : 0;
        if (target != style) {
          style = target;
          out += style == 1   ? "\033[7m"
                 : style == 2 ? "\033[30;46m"
                 : style == 3 ? "\033[30;43m"
                              : "\033[0m";
        }
        if (style == 1 && text[i] == '\t') {
          size_t before = i == sel->start ? sel->trim_left : 0;
          size_t after = i + 1 == sel->end ? sel->trim_right : 0;
          if (before) out += "\033[0m" + std::string(before, ' ') + "\033[7m";
          out.append(w - before - after, ' ');
          if (after) out += "\033[0m" + std::string(after, ' ') + "\033[7m";
        } else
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
  auto row = std::to_string(line + 1), column = std::to_string(col + 1);
  if (row.size() < 3) status.append(3 - row.size(), ' ');
  status += Decode(row + ":" + column);
  if (column.size() < 3) status.append(3 - column.size(), ' ');
  status += U"  ";
  if (tabs > 1) status += Decode("[" + std::to_string(tab + 1) + "/" + std::to_string(tabs) + "]  ");
  status += file.path().empty() ? U"[No Name]" : Decode(file.path());
  out += "\033[7m";
  Label(out, status, cols);
  out += "\033[K";
  Row(out, height + 2);
  Text prompt;
  if (!e.command().empty())
    prompt = e.command();
  else if (e.mode() == Mode::Search)
    prompt = (e.backwards() ? U"?" : U"/") + e.search();
  if (!prompt.empty())
    Label(out, prompt, cols, true);
  else if (!e.message().empty())
    Label(out, e.message(), cols);
  else if (!message.empty())
    Label(out, message, cols);
  else
    Label(out,
          !e.options().vim ? U"Ctrl / Shift / F2 中英   Ctrl/Cmd+S 保存   Ctrl/Cmd+X 退出"
                           : e.mode() == Mode::Insert ? U"Ctrl / Shift / F2 中英    Esc NORMAL"
                                                      : U"i INSERT   v/V/Ctrl+V VISUAL   :set nu!   :w :q :wq",
          cols);

  if (!c.raw.empty()) Popup(out, c, line - top_ + 1, gutter + col - left_ + 1, height, cols);
  bool prompt_cursor = !e.command().empty() || (e.mode() == Mode::Search && c.raw.empty());
  size_t y = prompt_cursor ? height + 2 : line - top_ + 1;
  size_t x = prompt_cursor ? std::min(cols, Cells(prompt) + 1) : gutter + col - left_ + 1;
  out += (prompt_cursor || e.mode() == Mode::Insert) ? "\033[6 q" : "\033[2 q";
  out += "\033[0m";
  MoveTo(out, y, x);
  out += "\033[?25h";
  size_t n = 0;
  while (n < out.size()) {
    auto written = write(STDOUT_FILENO, out.data() + n, out.size() - n);
    if (written <= 0) break;
    n += written;
  }
}

void Screen::Draw(DirectoryView& directory, View message, size_t tab, size_t tabs) {
  winsize win{};
  ioctl(STDOUT_FILENO, TIOCGWINSZ, &win);
  const size_t rows = std::max(3, win.ws_row ? int(win.ws_row) : 24);
  const size_t cols = std::max(3, win.ws_col ? int(win.ws_col) : 80);
  const size_t height = rows - 2;
  directory.Resize(height);
  std::string out = "\033[?25l";
  for (size_t y = 1; y <= height; ++y) {
    Row(out, y);
    const size_t index = directory.top() + y - 1;
    if (index >= directory.entries().size()) continue;
    const auto& entry = directory.entries()[index];
    if (index == directory.cursor()) out += "\033[7m";
    std::string line(entry.depth * 2, ' ');
    line += entry.directory ? (entry.expanded ? "▾ " : "▸ ") : "  ";
    line += entry.label;
    Label(out, Decode(line), cols);
    if (index == directory.cursor()) out += "\033[0m";
  }
  Row(out, height + 1);
  Text status = U" DIRECTORY ";
  if (tabs > 1) status += Decode("[" + std::to_string(tab + 1) + "/" + std::to_string(tabs) + "]  ");
  status += Decode(directory.root().string());
  out += "\033[7m";
  Label(out, status, cols);
  out += "\033[K";
  Row(out, height + 2);
  Text prompt = directory.prompt();
  if (!prompt.empty())
    Label(out, prompt + directory.input(), cols, true);
  else if (!message.empty())
    Label(out, message, cols);
  else if (!directory.message().empty())
    Label(out, directory.message(), cols);
  else
    Label(out, U"Enter open/expand   n new   r rename   d delete   h/l collapse/expand   : commands",
          cols);
  const bool prompt_cursor = !directory.prompt().empty();
  out += "\033[6 q\033[0m";
  MoveTo(out, height + 2, prompt_cursor ? Cells(directory.prompt()) + Cells(directory.input()) + 1 : 1);
  out += "\033[?25h";
  size_t n = 0;
  while (n < out.size()) {
    auto written = write(STDOUT_FILENO, out.data() + n, out.size() - n);
    if (written <= 0) break;
    n += written;
  }
}
}  // namespace szvim
