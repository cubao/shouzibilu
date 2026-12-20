// GPL-3.0. Vim motions and text objects on Unicode scalar positions.
#include <algorithm>
#include <utility>

#include "editor.h"

namespace szvim {
namespace {
enum class Kind { Space, Han, Word, Punct };
Kind Class(char32_t c) {
  if (View(U" \n\t\r\f\v\u00a0\u3000").find(c) != View::npos) return Kind::Space;
  if ((c >= 0x3400 && c <= 0x9fff) || (c >= 0xf900 && c <= 0xfaff) ||
      (c >= 0x20000 && c <= 0x323af))
    return Kind::Han;
  if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')
    return Kind::Word;
  return Kind::Punct;
}

constexpr View left = U"([{<（【｛《「『“‘";
constexpr View right = U")]}>）】｝》」』”’";
constexpr View quotes = U"'\"\x60";
}  // namespace

size_t Editor::Start(size_t p) const {
  if (!p) return 0;
  auto prev = text_.rfind('\n', p - 1);
  return prev == Text::npos ? 0 : prev + 1;
}

size_t Editor::End(size_t p) const { return std::min(text_.find('\n', p), text_.size()); }

size_t Editor::First(size_t p) const {
  size_t i = Start(p);
  while (i < text_.size() && (text_[i] == ' ' || text_[i] == '\t')) ++i;
  return i;
}

size_t Editor::Clamp(size_t p) const {
  p = std::min(p, text_.size());
  // In Normal mode only empty lines have a cursor on the line terminator.
  if (p && (p == text_.size() || text_[p] == '\n') && text_[p - 1] != '\n') --p;
  return p;
}

size_t Editor::Column(size_t pos) const {
  auto start = Start(pos);
  return Cells(View(text_).substr(start, pos - start));
}

size_t Editor::AtColumn(size_t start, size_t column) const {
  size_t i = start, col = 0;
  while (i < text_.size() && text_[i] != '\n') {
    col += Width(text_[i], col);
    if (col > column) break;
    ++i;
  }
  return i;
}

size_t Editor::Vertical(bool up) {
  size_t a = Start(pos_), b = End(pos_);
  if (!column_) column_ = Column(pos_);
  if (up && a)
    a = Start(a - 1);
  else if (!up && b < text_.size())
    a = b + 1;
  else
    return pos_;
  if (mode_ == Mode::VisualBlock && block_to_end_) return End(a);
  return AtColumn(a, *column_);
}

size_t Editor::Word(char32_t cmd) const {
  size_t p = pos_, n = text_.size();
  auto kind = [&](size_t i) { return Class(text_[i]); };
  if (cmd == 'b') {
    if (p) --p;
    while (p && kind(p) == Kind::Space) --p;
    if (p && kind(p) != Kind::Han)
      while (p && kind(p - 1) == kind(p)) --p;
    return p;
  }
  if (cmd == 'w') {
    if (p < n) {
      Kind k = kind(p++);
      if (k != Kind::Han)
        while (p < n && kind(p) == k) ++p;
    }
    while (p < n && kind(p) == Kind::Space) ++p;
    return p;
  }
  if (p < n) ++p;
  while (p < n && kind(p) == Kind::Space) ++p;
  if (p < n && kind(p) != Kind::Han)
    while (p + 1 < n && kind(p + 1) == kind(p)) ++p;
  return p;
}

std::optional<size_t> Editor::Match(size_t p) const {
  const size_t stop = End(p);
  while (p < stop && left.find(text_[p]) == View::npos && right.find(text_[p]) == View::npos &&
         quotes.find(text_[p]) == View::npos)
    ++p;
  if (p == stop) return {};
  const char32_t ch = text_[p];
  if (quotes.find(ch) != View::npos) {
    size_t start = Start(p);
    bool close = std::count(text_.begin() + start, text_.begin() + p, ch) % 2;
    size_t i = close ? text_.rfind(ch, p - 1) : text_.find(ch, p + 1);
    if (i >= start && i < stop) return i;
    return {};
  }
  const bool forward = left.find(ch) != View::npos;
  const auto mate = forward ? right[left.find(ch)] : left[right.find(ch)];
  size_t depth = 1;
  while (forward ? p + 1 < text_.size() : p > 0) {
    if (forward)
      ++p;
    else
      --p;
    if (text_[p] == ch) ++depth;
    if (text_[p] == mate && --depth == 0) return p;
  }
  return {};
}

std::optional<Range> Editor::Object(char32_t obj, bool around) const {
  if (obj == 'w') {
    if (pos_ == text_.size() || text_[pos_] == '\n') return {};
    size_t a = pos_, b = pos_ + 1;
    Kind k = Class(text_[pos_]);
    if (k != Kind::Han) {
      while (a && text_[a - 1] != '\n' && Class(text_[a - 1]) == k) --a;
      while (b < text_.size() && text_[b] != '\n' && Class(text_[b]) == k) ++b;
    }
    if (around && k != Kind::Space) {
      auto last = b;
      while (b < text_.size() && (text_[b] == ' ' || text_[b] == '\t')) ++b;
      if (b == last)
        while (a && (text_[a - 1] == ' ' || text_[a - 1] == '\t')) --a;
    }
    return Range{a, b};
  }
  // ASCII keys can also select the corresponding Chinese punctuation in Normal.
  Text choices(1, obj);
  auto idx = View(U"()[]{}<>\"'").find(obj);
  if (idx != View::npos) choices += View(U"（）【】｛｝《》“‘")[idx];
  if (obj == '"') choices += U'「';
  if (obj == '\'') choices += U'『';
  std::optional<Range> best;
  for (char32_t c : choices) {
    size_t i = left.find(c);
    if (i == View::npos) i = right.find(c);
    if (i == View::npos && quotes.find(c) == View::npos) continue;
    char32_t open = i == View::npos ? c : left[i];
    const auto first = i == View::npos ? Start(pos_) : 0;
    auto a = text_.rfind(open, pos_);
    while (a != Text::npos && a >= first) {
      auto b = Match(a);
      if (b && *b > a && *b >= pos_) {
        if (!best || a >= best->start) best = around ? Range{a, *b + 1} : Range{a + 1, *b};
        break;
      }
      if (!a) break;
      a = text_.rfind(open, a - 1);
    }
  }
  return best;
}

void Editor::Move(size_t to, bool inclusive, bool linewise) {
  if (!op_) {
    pos_ = Clamp(to);
    return;
  }
  auto op = std::exchange(op_, 0);
  auto a = std::min(pos_, to), b = std::max(pos_, to);
  if (linewise) {
    if (pos_ != to) Operate(op, {Start(a), End(b)}, true);
  } else {
    if (inclusive && b < text_.size()) ++b;
    if (a < b) Operate(op, {a, b}, false);
  }
}

void Editor::Find(View pat, size_t from, bool backwards, bool include_start) {
  if (pat.empty()) return;
  size_t pos;
  if (backwards) {
    pos = text_.rfind(pat, from ? from - 1 : Text::npos);
    if (pos == Text::npos) pos = text_.rfind(pat);
  } else {
    pos = text_.find(pat, from + (include_start ? 0 : 1));
    if (pos == Text::npos) pos = text_.find(pat);
  }
  if (pos != Text::npos) pos_ = pos;
}

void Editor::Preview() {
  pos_ = origin_;
  Find(search_, origin_, backwards_, true);
}
}  // namespace szvim
