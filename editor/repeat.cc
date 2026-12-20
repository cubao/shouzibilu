// 手自笔录 · GPL-3.0. Visual marks and the last completed change.
#include <algorithm>

#include "editor.h"

namespace szvim {
void Editor::RememberArea() {
  // Byte/character offsets in later rows move when the first row is indented.
  // Save logical rows and display columns so gv can recover either orientation.
  auto point = [&](size_t at) {
    size_t line = std::count(text_.begin(), text_.begin() + at, '\n');
    return Point{line, Column(at)};
  };
  last_area_ = Area{mode_, point(anchor_), point(pos_), column_, block_to_end_, ++area_id_};
}

// gv follows its rows through edits. A new line at column zero pushes the
// old row down, while splitting an existing line keeps its beginning in place.
void Editor::AdjustArea(size_t at, View removed, View added) {
  if (!last_area_) return;
  size_t old_rows = std::count(removed.begin(), removed.end(), '\n');
  size_t new_rows = std::count(added.begin(), added.end(), '\n');
  if (old_rows == new_rows) return;
  size_t row = std::count(text_.begin(), text_.begin() + at, '\n');
  if (at && text_[at - 1] != '\n') ++row;
  for (auto p : {&last_area_->anchor, &last_area_->cursor}) {
    if (p->row >= row) p->row = std::max(p->row, row + old_rows) - old_rows + new_rows;
  }
}

void Editor::SelectArea(const Area& area, bool relative) {
  auto down = [&](size_t start, size_t rows) {
    while (rows--) {
      size_t end = End(start);
      if (end == text_.size()) break;
      start = end + 1;
    }
    return start;
  };
  auto at = [&](size_t line, size_t col) {
    auto p = AtColumn(line, col);
    return area.mode == Mode::VisualBlock ? p : Clamp(p);
  };
  mode_ = area.mode;
  block_to_end_ = area.to_end;
  column_ = area.desired;
  auto a = area.anchor, b = area.cursor;
  if (!relative) {
    anchor_ = at(down(0, a.row), a.col);
    pos_ = at(down(0, b.row), b.col);
    return;
  }
  // Dot applies the same sized region starting at the new cursor.
  if (a.row > b.row) std::swap(a, b);
  anchor_ = pos_;
  size_t line = down(Start(pos_), b.row - a.row);
  size_t col = b.col;
  if (a.row == b.row || mode_ == Mode::VisualBlock) {
    if (area.desired && mode_ == Mode::VisualBlock) {
      if (area.cursor.row == a.row) a.col = *area.desired;
      else b.col = *area.desired;
    }
    col = Column(pos_) + std::max(a.col, b.col) - std::min(a.col, b.col);
  }
  column_.reset();
  if (mode_ == Mode::VisualBlock) column_ = col;
  pos_ = at(line, col);
}

void Editor::NormalInput(const std::string& key) {
  if (waiting_ == 'g' && key == "v") {
    op_ = waiting_ = 0;
    if (last_area_) {
      Area previous = *last_area_;
      if (IsVisual()) RememberArea();  // In Visual, gv exchanges the two areas.
      SelectArea(previous, false);
    }
    return;
  }
  if (mode_ == Mode::Normal && !waiting_ && key == "." && (!op_ || op_ == '>' || op_ == '<')) {
    op_ = 0;
    Repeat();
    return;
  }

  // Just before the final key, op_ and waiting_ completely describe a
  // pending command (ciw, df., gJ, ...). Motions, undo and yanks keep dot.
  const auto op = op_, prefix = waiting_;
  const auto before = revision_;
  bool visual = IsVisual();
  NormalKey(key);
  if (before == revision_ && mode_ != Mode::Insert) return;
  if (!op && !prefix && key == "u") return;
  // Repeat the size before a deletion, even when gv now marks fewer rows.
  const auto& area = before == revision_ ? last_area_ : undo_.back().area;
  Change change{op, prefix, key, visual ? area : std::nullopt, {}};
  if (mode_ != Mode::Insert) {
    last_change_ = std::move(change);
    return;
  }
  inserting_ = std::move(change);
  insert_start_ = pos_;
  changed_before_insert_ = before != revision_;
}

void Editor::FinishRecording() {
  if (!inserting_) return;
  auto change = std::move(*inserting_);
  inserting_.reset();
  if (pos_ > insert_start_) change.inserted = text_.substr(insert_start_, pos_ - insert_start_);
  change.repeat_block = block_insert_.has_value();
  bool changed = changed_before_insert_ && (!block_insert_ || block_insert_->change);
  if (changed || !change.inserted.empty() || change.erase_left || change.erase_right)
    last_change_ = std::move(change);
}

void Editor::Repeat() {
  if (!last_change_) return;
  const auto& change = *last_change_;
  if (change.visual) SelectArea(*change.visual, true);
  op_ = change.op;
  waiting_ = change.prefix;
  NormalKey(change.key);
  if (mode_ != Mode::Insert) return;  // includes a motion that no longer matches
  // Deleting original text, moving the caret or inserting a newline ends
  // block replication. Offsets for subsequent rows no longer apply.
  if (!change.repeat_block) block_insert_.reset();
  if (change.erase_left || change.erase_right) {
    auto left = pos_ - std::min(pos_, change.erase_left);
    Replace({left, std::min(text_.size(), pos_ + change.erase_right)}, U"");
    pos_ = left;
  }
  if (!change.inserted.empty()) Insert(change.inserted);
  Escape();
}
}  // namespace szvim
