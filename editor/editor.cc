// 手自笔录 · GPL-3.0
#include "editor.h"

#include <algorithm>
#include <utility>

namespace szvim {
const char* Editor::ModeName() const {
  switch (mode_) {
    case Mode::Insert: return "INSERT";
    case Mode::Visual: return "VISUAL";
    case Mode::Search: return "SEARCH";
    default: return "NORMAL";
  }
}

View Editor::Highlight() const {
  if (mode_ == Mode::Search) return search_;
  return highlight_ ? View(last_search_) : View();
}

Range Editor::Selection() const {
  if (mode_ == Mode::Visual)
    return {std::min(pos_, anchor_), std::min(text_.size(), std::max(pos_, anchor_) + 1)};
  if (mode_ == Mode::Insert && selection_end_ > pos_) return {pos_, selection_end_};
  return {pos_, pos_};
}

void Editor::Configure(Options opts) {
  if (opts.vim != options_.vim) {
    if (mode_ == Mode::Search) pos_ = origin_;
    mode_ = opts.vim ? Mode::Normal : Mode::Insert;
    grouping_ = highlight_ = false;
    op_ = waiting_ = 0;
    selection_end_ = 0;
    CancelComposition();
    if (opts.vim) pos_ = Clamp(pos_);
  }
  options_ = std::move(opts);
}

void Editor::Sync(std::optional<Text> text, size_t start, size_t end, bool backwards) {
  CancelComposition();
  column_.reset();
  op_ = waiting_ = 0;
  grouping_ = false;
  if (text && *text != text_) {
    Replace({0, text_.size()}, *text);
    grouping_ = false;
    if (mode_ == Mode::Search) mode_ = Mode::Normal;
    highlight_ = false;
  }
  pos_ = std::min(start, text_.size());
  end = std::clamp(end, pos_, text_.size());
  selection_end_ = 0;
  if (mode_ == Mode::Insert) {
    selection_end_ = end;
  } else if (end > pos_) {
    mode_ = Mode::Visual;
    anchor_ = pos_;
    pos_ = end - 1;
    if (backwards) std::swap(pos_, anchor_);
  } else if (mode_ == Mode::Visual) {
    mode_ = Mode::Normal;
  }
}

void Editor::Replace(Range r, View value) {
  if (r.start == r.end && value.empty()) return;
  if (!grouping_) {
    if (undo_.size() >= 50) undo_.pop_front();
    undo_.push_back({pos_, {}});
    grouping_ = true;
  }
  undo_.back().edits.push_back({r.start, value.size(), text_.substr(r.start, r.end - r.start)});
  text_.replace(r.start, r.end - r.start, value);
  selection_end_ = 0;
  ++revision_;
}

void Editor::UndoLast() {
  if (undo_.empty()) return;
  auto& u = undo_.back();
  for (auto it = u.edits.rbegin(); it != u.edits.rend(); ++it)
    text_.replace(it->start, it->inserted, it->removed);
  pos_ = Clamp(u.cursor);
  undo_.pop_back();
  ++revision_;
}

void Editor::Insert(View value) {
  if (mode_ == Mode::Search) {
    search_ += value;
    Preview();
  } else {
    auto r = Selection();
    Replace(r, value);
    pos_ = r.start + value.size();
  }
}

void Editor::Paste(View text) {
  CancelComposition();
  op_ = waiting_ = 0;
  if (mode_ != Mode::Insert) grouping_ = false;
  Insert(text);
  if (mode_ == Mode::Visual) mode_ = Mode::Normal;
  if (mode_ == Mode::Normal) pos_ = Clamp(pos_);
}

void Editor::Escape() {
  if (!ime_.raw.empty()) {
    CancelComposition();
    return;
  }
  if (mode_ == Mode::Search) {
    pos_ = origin_;
    search_.clear();
    highlight_ = false;
  } else if (mode_ == Mode::Insert) {
    if (!options_.vim) return;
    if (pos_ > Start(pos_)) --pos_;
  } else if (mode_ == Mode::Normal) {
    highlight_ = false;
  }
  selection_end_ = 0;
  mode_ = Mode::Normal;
  pos_ = Clamp(pos_);
  grouping_ = comma_ = false;
  op_ = waiting_ = 0;
  column_.reset();
}

void Editor::Key(const std::string& key, Engine& engine) {
  if (key == "Escape" || key == "Ctrl+[" || key == "Ctrl+C") {
    Escape();
    return;
  }
  // Shift is a completed tap, never a modifier press. Neither Normal nor
  // Visual (including pending r/f/text objects) can enter composition.
  if (key == "Shift" || key == "Ctrl+Space") {
    if (mode_ == Mode::Search || mode_ == Mode::Insert) {
      if (mode_ == Mode::Search && !ime_.raw.empty()) Raw();
      CancelComposition();
      english_ = !english_;
    }
    return;
  }
  if (key != "j" && key != "k" && key != "ArrowUp" && key != "ArrowDown") column_.reset();
  if (mode_ == Mode::Insert || mode_ == Mode::Search) {
    InputKey(key, engine);
  } else {
    grouping_ = false;
    NormalKey(key);
  }
}

void Editor::StartInsert(char32_t cmd) {
  if (cmd == 'I') pos_ = First(pos_);
  if (cmd == 'A') pos_ = End(pos_);
  if (cmd == 'a' && pos_ < End(pos_)) ++pos_;
  if (cmd == 'o' || cmd == 'O') {
    size_t at = cmd == 'o' ? End(pos_) : Start(pos_);
    Replace({at, at}, U"\n");
    pos_ = at + (cmd == 'o');
  }
  mode_ = Mode::Insert;
}

void Editor::Operate(char32_t op, Range r, bool linewise) {
  // A linewise range excludes the final terminator. Removing the last
  // line consumes its preceding newline instead. cc leaves an empty line.
  mode_ = Mode::Normal;
  if (op == '>' || op == '<') {
    size_t a = Start(r.start);
    size_t b = End(!linewise && r.end > r.start ? r.end - 1 : r.end);
    Text result;
    for (size_t i = a; i <= b;) {
      size_t end = End(i);
      if (op == '>' && end > i) result += options_.indent;
      if (op == '<') {
        size_t skip = 0;
        while (skip < options_.indent.size() && i + skip < end &&
               text_[i + skip] == options_.indent[skip])
          ++skip;
        i += skip;
      }
      result.append(text_, i, end - i);
      if (end == b) break;
      result += '\n';
      i = end + 1;
    }
    Replace({a, b}, result);
    pos_ = Clamp(First(a));
    return;
  }
  register_ = text_.substr(r.start, r.end - r.start);
  linewise_ = linewise;
  if (op == 'y') {
    pos_ = Clamp(r.start);
    return;
  }
  if (linewise && op == 'd') {
    if (r.end < text_.size())
      ++r.end;
    else if (r.start)
      --r.start;
  }
  Replace(r, U"");
  pos_ = r.start;
  if (op == 'c') {
    mode_ = Mode::Insert;
  } else {
    if (linewise) pos_ = First(pos_);
    pos_ = Clamp(pos_);
  }
}

void Editor::Put(bool after) {
  if (linewise_) {
    auto at = after ? End(pos_) : Start(pos_);
    Replace({at, at}, after ? U"\n" + register_ : register_ + U"\n");
    pos_ = Clamp(First(at + after));
  } else if (!register_.empty()) {
    auto at = pos_ + (after && pos_ < End(pos_));
    Replace({at, at}, register_);
    pos_ = Clamp(at + register_.size() - 1);
  }
}

void Editor::Join(bool space) {
  size_t p = End(pos_);
  if (p == text_.size()) return;
  size_t next = space ? First(p + 1) : p + 1;
  bool sep =
      space && p > Start(p) && text_[p - 1] != ' ' && text_[p - 1] != '\t' && next < End(next);
  Replace({p, next}, sep ? U" " : U"");
  pos_ = Clamp(p);
}

void Editor::NormalKey(const std::string& key) {
  const bool visual = mode_ == Mode::Visual;
  Text literal = Decode(key);
  char32_t c = literal.size() == 1 ? literal.front() : 0;
  auto wait = std::exchange(waiting_, 0);
  if (wait == 'r') {
    if (key == "Enter") c = '\n';
    if (c && pos_ < End(pos_)) {
      Replace({pos_, pos_ + 1}, Text(1, c));
      if (c == '\n') ++pos_;
      pos_ = Clamp(pos_);
    }
    return;
  }
  if (wait == 'i' || wait == 'a') {
    auto op = std::exchange(op_, 0);
    auto r = Object(c, wait == 'a');
    if (r && visual && r->end > r->start) {
      anchor_ = r->start;
      pos_ = r->end - 1;
    } else if (r && op)
      Operate(op, *r, false);
    return;
  }
  if (wait == 'g') {
    if (c == 'g') {
      if (op_)
        Operate(std::exchange(op_, 0), {0, End(pos_)}, true);
      else
        pos_ = Clamp(First(0));
    } else {
      if (c == 'J' && !op_ && !visual) Join(false);
      op_ = 0;
    }
    return;
  }
  if (wait) {  // f F t T
    bool forward = wait == 'f' || wait == 't';
    auto i = forward ? text_.find(c, pos_ + 1) : (pos_ ? text_.rfind(c, pos_ - 1) : Text::npos);
    if (!c || i < Start(pos_) || i >= End(pos_)) {
      op_ = 0;
      return;
    }
    if (wait == 't') --i;
    if (wait == 'T') ++i;
    Move(i, forward);
    return;
  }
  if (key == "ArrowLeft") c = 'h';
  if (key == "ArrowRight") c = 'l';
  if (key == "ArrowUp") c = 'k';
  if (key == "ArrowDown") c = 'j';
  if (key == "Home") c = '0';
  if (key == "End") c = '$';
  if (op_ && c == op_) {
    Operate(std::exchange(op_, 0), {Start(pos_), End(pos_)}, true);
    return;
  }
  if ((op_ || visual) && (c == 'i' || c == 'a')) {
    waiting_ = c;
    return;
  }
  switch (c) {
    case 'g':
    case 'f':
    case 'F':
    case 't':
    case 'T': waiting_ = c; return;
    case 'h': Move(pos_ > Start(pos_) ? pos_ - 1 : pos_); return;
    case 'l': Move(std::min(pos_ + 1, End(pos_))); return;
    case 'j':
    case 'k': Move(Vertical(c == 'k'), false, true); return;
    case '0': Move(Start(pos_)); return;
    case '^': Move(First(pos_)); return;
    case '$': Move(Clamp(End(pos_)), pos_ < End(pos_)); return;
    case 'w':
      if (op_ == 'c' && pos_ < text_.size() && text_[pos_] != ' ' && text_[pos_] != '\t' &&
          text_[pos_] != '\n') {
        auto r = Object('w', false);
        if (r) Move(r->end);
        return;
      }
      Move(Word(c));
      return;
    case 'b':
    case 'e': Move(Word(c), c == 'e'); return;
    case 'G':
      if (op_)
        Operate(std::exchange(op_, 0), {Start(pos_), text_.size()}, true);
      else
        pos_ = Clamp(First(text_.size()));
      return;
    case '%':
      if (auto p = Match(pos_))
        Move(*p, true);
      else
        op_ = 0;
      return;
    default: break;
  }
  if (op_) {
    op_ = 0;
    return;
  }
  if (visual) {
    auto r = Selection();
    switch (c) {
      case 'v': Escape(); break;
      case 'x':
      case 'd':
      case 'c':
      case 'y':
      case '>':
      case '<': Operate(c == 'x' ? 'd' : c, r, false); break;
      case '*':
        last_search_ = text_.substr(r.start, r.end - r.start);
        last_backwards_ = false;
        highlight_ = true;
        mode_ = Mode::Normal;
        pos_ = r.start;
        Find(last_search_, pos_, false);
        break;
      default: break;
    }
    return;
  }
  switch (c) {
    case 'i':
    case 'I':
    case 'a':
    case 'A':
    case 'o':
    case 'O': StartInsert(c); break;
    case 'd':
    case 'y':
    case 'c':
    case '>':
    case '<': op_ = c; break;
    case 'r': waiting_ = c; break;
    case 'x':
      if (pos_ < End(pos_)) Operate('d', {pos_, pos_ + 1}, false);
      break;
    case 'p':
    case 'P': Put(c == 'p'); break;
    case 'u': UndoLast(); break;
    case 'J': Join(true); break;
    case 'v':
      anchor_ = pos_;
      mode_ = Mode::Visual;
      break;
    case '/':
    case '?':
      origin_ = pos_;
      backwards_ = c == '?';
      search_.clear();
      highlight_ = false;
      mode_ = Mode::Search;
      break;
    case 'n':
    case 'N':
      Find(last_search_, pos_, last_backwards_ != (c == 'N'));
      highlight_ = !last_search_.empty();
      break;
    default: break;
  }
}
}  // namespace szvim
