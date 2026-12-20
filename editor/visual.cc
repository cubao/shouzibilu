// 手自笔录 · GPL-3.0. All offsets here are Unicode scalar positions.
// A block's horizontal edges are display columns. Never split a wide character.
#include <algorithm>

#include "editor.h"

namespace szvim {
Range Editor::Selection() const {
  if (mode_ == Mode::VisualLine)
    return {Start(std::min(pos_, anchor_)),
            std::min(text_.size(), End(std::max(pos_, anchor_)) + 1)};
  if (mode_ == Mode::Visual)
    return {std::min(pos_, anchor_), std::min(text_.size(), std::max(pos_, anchor_) + 1)};
  if (mode_ == Mode::Insert && selection_end_ > pos_) return {pos_, selection_end_};
  return {pos_, pos_};
}

std::vector<Range> Editor::SelectionRanges() const {
  if (mode_ == Mode::VisualBlock) return Rectangle().rows;
  auto range = Selection();
  if (range.start == range.end && !IsVisual()) return {};
  return {range};
}

void Editor::ToggleVisual(Mode target) {
  op_ = waiting_ = 0;
  if (mode_ == target) {
    Escape();
    return;
  }
  column_.reset();
  block_to_end_ = false;
  if (!IsVisual()) anchor_ = pos_;
  mode_ = target;
}

Editor::Block Editor::Rectangle() const {
  auto span = [&](size_t p) {
    auto col = Column(p);
    size_t width = p < text_.size() ? Width(text_[p], col) : 1;
    return Range{col, col + std::max<size_t>(width, 1)};
  };
  auto a = span(anchor_), b = span(pos_);
  // Vertical motions keep the desired column even on an intervening short row.
  if (column_ && *column_ >= b.end) b = {*column_, *column_ + 1};
  Block block{block_to_end_ ? a.start : std::min(a.start, b.start), std::max(a.end, b.end), {}};
  size_t first = Start(std::min(anchor_, pos_)), last = Start(std::max(anchor_, pos_));
  for (size_t i = first;;) {
    size_t start = AtColumn(i, block.left), end = End(start);
    Range row{start, end};
    size_t col = Column(start);
    if (start < end && col < block.left && text_[start] == '\t') row.trim_left = block.left - col;
    if (block_to_end_) {
      block.right = std::max(block.right, Column(end));
    } else {
      size_t j = start;
      while (j < end) {
        auto w = Width(text_[j], col);
        if (w && col >= block.right) break;
        col += w;
        ++j;
      }
      row.end = j;
      if (j > start && col > block.right && text_[j - 1] == '\t')
        row.trim_right = col - block.right;
    }
    block.rows.push_back(row);
    if (i == last) break;
    i = end + 1;
  }
  return block;
}

// Only tabs intersected by a block edge need to be split. A yank works on
// a copy. An edit expands the touched edge(s) inside the same undo group.
Text Editor::RowText(Range r) const {
  Text row = text_.substr(r.start, r.end - r.start);
  if (r.trim_left) row.replace(0, 1, Width('\t', Column(r.start)), ' ');
  if (r.trim_right && row.back() == '\t')
    row.replace(row.size() - 1, 1, Width('\t', Column(r.end - 1)), ' ');
  if (r.trim_right) row.resize(row.size() - r.trim_right);
  if (r.trim_left) row.erase(0, r.trim_left);
  return row;
}

void Editor::ExpandEdges(std::vector<Range>& rows, char32_t op) {
  size_t added = 0;
  for (auto& r : rows) {
    r.start += added;
    r.end += added;
    auto expand = [&](size_t p) {
      if (text_[p] != '\t') return;  // both edges can be inside the same tab
      auto w = Width('\t', Column(p));
      Replace({p, p + 1}, Text(w, ' '));
      added += w - 1;
      r.end += w - 1;
    };
    if (r.trim_left && op != 'A') {
      expand(r.start);
      r.start += r.trim_left;
    }
    if (r.trim_right && op != 'I' && op != '<' && op != '>') {
      expand(r.end - 1);
      r.end -= r.trim_right;
    }
    r.trim_left = r.trim_right = 0;
  }
}

void Editor::VisualKey(char32_t c) {
  if (c == 'O' && mode_ == Mode::VisualBlock) {
    auto col = Column(pos_);
    pos_ = Clamp(AtColumn(Start(pos_), Column(anchor_)));
    anchor_ = Clamp(AtColumn(Start(anchor_), col));
    column_.reset();
    block_to_end_ = false;
    return;
  }
  if (c == 'o' || c == 'O') {
    std::swap(anchor_, pos_);
    column_.reset();
    block_to_end_ = false;
    return;
  }
  if (c == 'r') {
    waiting_ = 'r';
    return;
  }
  if (!c || View(U"xDC*dyc<>IApP").find(c) == View::npos) return;
  RememberArea();
  if (c == 'x') c = 'd';
  if (mode_ == Mode::VisualBlock && (c == 'D' || c == 'C')) {
    c = c == 'C' ? 'c' : 'd';
    block_to_end_ = true;
  }
  const bool lines = mode_ == Mode::VisualLine;
  auto r =
      lines ? Range{Start(std::min(anchor_, pos_)), End(std::max(anchor_, pos_))} : Selection();
  if (c == '*') {
    if (mode_ == Mode::VisualBlock) {
      auto rows = Rectangle().rows;
      r = rows.front();
      last_search_.clear();
      for (size_t i = 0; i < rows.size(); ++i) {
        if (i) last_search_ += '\n';
        last_search_ += RowText(rows[i]);
      }
    } else
      last_search_ = text_.substr(r.start, r.end - r.start);
    last_backwards_ = false;
    highlight_ = !last_search_.empty();
    mode_ = Mode::Normal;
    pos_ = r.start;
    Find(last_search_, pos_, false);
    return;
  }
  if (!c || View(U"dyc<>IApP").find(c) == View::npos) return;
  if (mode_ == Mode::VisualBlock) {
    OperateBlock(c, Rectangle());
  } else if (c == 'I' || c == 'A') {
    pos_ = c == 'I' ? First(r.start) : End(r.end > r.start && !lines ? r.end - 1 : r.end);
    mode_ = Mode::Insert;
  } else if (c == 'p' || c == 'P') {
    if (block_register_.empty() && register_.empty() && !linewise_) return;
    auto value = register_;
    if (!block_register_.empty()) {
      for (size_t i = 0; i < block_register_.size(); ++i) {
        if (i) value += '\n';
        value += block_register_[i];
      }
    }
    Replace(r, value);
    pos_ = Clamp(r.start);
    mode_ = Mode::Normal;
  } else
    Operate(c, r, lines);
}

void Editor::ReplaceVisual(char32_t c) {
  RememberArea();
  auto ranges = SelectionRanges();
  if (mode_ == Mode::VisualBlock) ExpandEdges(ranges, 'r');
  for (auto it = ranges.rbegin(); it != ranges.rend(); ++it) {
    auto row = View(text_).substr(it->start, it->end - it->start);
    Text value;
    if (mode_ == Mode::VisualBlock) {
      // Fill the selected cells, including whole tabs and wide characters.
      // A wide replacement may leave one cell at the right edge.
      const size_t col = Column(it->start), cells = Cells(row, col);
      const size_t width = std::max<size_t>(1, Width(c, col));
      value.assign(cells / width, c);
      value.append(cells % width, ' ');
    } else {
      value = row;
      for (auto& ch : value)
        if (ch != '\n') ch = c;
    }
    Replace(*it, value);
  }
  pos_ = Clamp(ranges.front().start);
  mode_ = Mode::Normal;
}

// I, A and c edit just the first row interactively. Replay committed text on
// Esc, never the keystrokes (which would relearn the same IME word N times).
void Editor::BeginBlockInsert(char32_t op, const Block& block) {
  BlockInsert insertion{};
  insertion.origin = block.rows.front().start;
  insertion.change = op == 'c';
  size_t removed = 0;
  for (auto r : block.rows) {
    size_t at = op == 'A' ? r.end : r.start;
    size_t col = Column(at);
    bool short_line = at == End(at) && col < block.left;
    if (op == 'I' && short_line) continue;
    size_t target = op == 'A' ? (block_to_end_ ? col : block.right) : block.left;
    size_t pad = at == End(at) && col < target ? target - col : 0;
    insertion.targets.emplace_back(at - removed, pad);
    if (op == 'c') removed += r.end - r.start;
  }
  if (op == 'c')
    for (auto it = block.rows.rbegin(); it != block.rows.rend(); ++it) Replace(*it, U"");
  if (insertion.targets.empty()) return;
  auto [first, pad] = insertion.targets.front();
  insertion.targets.erase(insertion.targets.begin());
  if (pad) {
    Replace({first, first}, Text(pad, ' '));
    for (auto& target : insertion.targets) target.first += pad;
  }
  insertion.start = pos_ = first + pad;
  block_insert_ = std::move(insertion);
  mode_ = Mode::Insert;
}

void Editor::FinishBlockInsert() {
  if (!block_insert_) return;
  auto insertion = std::move(*block_insert_);
  block_insert_.reset();
  if (pos_ <= insertion.start) {
    // I/A followed by Esc must not leave padding or split tabs behind.
    if (!insertion.change) {
      if (grouping_) UndoLast();
      pos_ = insertion.origin;
    }
    return;
  }
  Text value = text_.substr(insertion.start, pos_ - insertion.start);
  for (auto it = insertion.targets.rbegin(); it != insertion.targets.rend(); ++it) {
    size_t at = it->first + value.size();
    Replace({at, at}, Text(it->second, ' ') + value);
  }
  if (!insertion.change) pos_ = insertion.origin;
}

void Editor::OperateBlock(char32_t op, Block block) {
  if (op == 'p' || op == 'P') {
    PasteBlock(std::move(block));
    return;
  }
  mode_ = Mode::Normal;
  if (op != 'y') ExpandEdges(block.rows, op);
  if (op == 'y' || op == 'c' || op == 'd') {
    register_.clear();
    linewise_ = false;
    block_register_.clear();
    register_width_ = block.right - block.left;
    for (auto r : block.rows) block_register_.push_back(RowText(r));
  }
  if (op == 'I' || op == 'A' || op == 'c') {
    BeginBlockInsert(op, block);
    return;
  }
  auto start = block.rows.front().start;
  for (auto it = block.rows.rbegin(); it != block.rows.rend(); ++it) {
    if (op == 'd')
      Replace(*it, U"");
    else if ((op == '>' || op == '<') && it->end > it->start) {
      auto end = it->start;
      auto indent = ShiftIndent(end, Column(end), op == '>');
      Replace({it->start, end}, indent);
    }
  }
  pos_ = Clamp(start);
}

// A single pasted string replaces every selected run. Multiline text and
// block registers are distributed one row at a time, never repeated wholesale.
void Editor::PasteBlock(Block block, std::optional<View> paste) {
  bool rectangular = !paste && !block_register_.empty();
  View value = paste ? *paste : View(register_);
  if (!rectangular && value.empty() && !linewise_) return;
  mode_ = Mode::Normal;
  ExpandEdges(block.rows, 'p');
  size_t start = block.rows.front().start;
  if (!rectangular && value.find('\n') == View::npos) {
    for (auto it = block.rows.rbegin(); it != block.rows.rend(); ++it) {
      auto col = Column(it->start);
      if (it->start == End(it->start) && col < block.left) {
        Replace(*it, Text(block.left - col, ' ') + Text(value));
        if (it->start == start) start += block.left - col;
      } else
        Replace(*it, value);
    }
    pos_ = Clamp(start);
    return;
  }
  for (auto it = block.rows.rbegin(); it != block.rows.rend(); ++it) Replace(*it, U"");
  if (rectangular) {
    PutBlock(Start(start), block.left, block_register_, register_width_);
    return;
  }
  std::vector<Text> rows;
  while (!value.empty()) {
    auto end = value.find('\n');
    rows.emplace_back(value.substr(0, end));
    if (end == View::npos) break;
    value.remove_prefix(end + 1);
  }
  PutBlock(Start(start), block.left, rows, 0);
}

void Editor::PutBlock(size_t line, size_t col, const std::vector<Text>& rows, size_t width) {
  size_t first = line;
  for (size_t n = 0; n < rows.size(); ++n) {
    auto at = AtColumn(line, col);
    auto end = End(at);
    auto x = Column(at);
    if (x < col && at < end && text_[at] == '\t') {
      auto w = Width('\t', x);
      Replace({at, at + 1}, Text(w, ' '));
      at += col - x;
      x = col;
      end += w - 1;
    }
    size_t pad = (x < col && at == end) ? col - x : 0;
    if (!n) first = at + pad;
    Text value = Text(pad, ' ') + rows[n];
    auto w = Cells(rows[n], x + pad);
    if (at < end && w < width) value.append(width - w, ' ');
    Replace({at, at}, value);
    if (n + 1 == rows.size()) break;
    end += value.size();
    if (end == text_.size()) Replace({end, end}, U"\n");
    line = end + 1;
  }
  pos_ = Clamp(first);
}
}  // namespace szvim
