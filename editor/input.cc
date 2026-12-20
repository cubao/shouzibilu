// 手自笔录 · GPL-3.0. Insert and Search share one preedit and candidate path.
#include <algorithm>

#include "editor.h"

namespace szvim {
void Editor::CancelComposition() {
  ime_ = {};
  comma_ = false;
  learned_key_.clear();
  learned_text_.clear();
  parts_ = 0;
}

void Editor::Refresh(Engine& engine) {
  auto& c = ime_;
  c.page = 0;
  c.candidates.clear();
  c.mapping_keys.clear();
  if (c.raw.empty()) {
    CancelComposition();
    return;
  }
  if (c.dynamic()) {
    c.split = {};
    auto it = options_.mappings.lower_bound(c.raw);
    while (it != options_.mappings.end() && it->first.compare(0, c.raw.size(), c.raw) == 0 &&
           c.candidates.size() < Composition::page_size) {
      c.mapping_keys.push_back(it->first);
      c.candidates.push_back({it->second, static_cast<int>(c.raw.size()), 0, {}});
      ++it;
    }
    return;
  }
  c.split = engine.Split(c.raw);
  View context = mode_ == Mode::Search ? View(search_) : View(text_).substr(0, pos_);
  auto p = context.find_last_not_of(U" \t");
  bool opening = p == View::npos || View(U"\n。！？!?…").find(context[p]) != View::npos;
  if (c.caret) c.candidates = engine.Lookup(c.raw.substr(0, c.caret), opening);
}

// The browser evaluates only its configured dynamic mappings, once per menu.
// Keep the displayed values for selection so e.g. a UUID does not change.
void Editor::ResolveMappings(const std::vector<std::string>& values) {
  if (!ime_.dynamic() || values.size() != ime_.candidates.size()) return;
  for (size_t i = 0; i < values.size(); ++i) ime_.candidates[i].text = values[i];
}

void Editor::Raw() {
  Text raw = Decode(ime_.raw);
  if (ime_.dynamic() && !english_) raw.replace(0, 1, Punctuation(','));
  CancelComposition();
  Insert(raw);
}

void Editor::Choose(size_t index, Engine& engine) {
  auto& c = ime_;
  if (index >= c.candidates.size()) {
    Raw();
    return;
  }
  const auto& item = c.candidates[index];
  if (item.consumed <= 0 || static_cast<size_t>(item.consumed) > c.raw.size()) {
    Raw();
    return;
  }
  Text value = Decode(item.text);
  if (!c.dynamic() && mode_ == Mode::Insert) {
    engine.Commit(item);
    ++commits_;
    for (const auto& seg : item.segments) {
      if (!learned_key_.empty()) learned_key_ += ' ';
      learned_key_ += seg.first;
    }
    learned_text_ += value;
    ++parts_;
  }
  Insert(value);
  c.raw.erase(0, item.consumed);
  c.raw.erase(0, c.raw.find_first_not_of('\''));
  c.caret = c.raw.size();
  if (c.raw.empty() && parts_ > 1 && learned_text_.size() >= 2 && learned_text_.size() <= 8)
    engine.LearnWord(learned_key_, Encode(learned_text_));
  Refresh(engine);
}

Text Editor::Punctuation(char32_t ch) {
  if (english_ || options_.punct == "en") return Text(1, ch);
  if (ch == '\'' || ch == '"') {
    bool& opening = ch == '\'' ? single_open_ : double_open_;
    View pair =
        options_.punct == "tw" ? (ch == '\'' ? U"『』" : U"「」") : (ch == '\'' ? U"‘’" : U"“”");
    opening = !opening;
    return Text(1, pair[opening]);
  }
  if (ch == '^') return U"……";
  if (ch == '_') return U"——";
  constexpr View keys = U",.<>?!;:()[]{}\\|~\x60";
  constexpr View mapped = U"，。《》？！；：（）【】｛｝、｜～·";
  auto i = keys.find(ch);
  return Text(1, i == View::npos ? ch : mapped[i]);
}

void Editor::InputKey(const std::string& key, Engine& engine) {
  const bool searching = mode_ == Mode::Search;
  auto& c = ime_;
  const auto value = Decode(key);
  char32_t ch = value.size() == 1 ? value[0] : 0;
  const bool lower = ch >= 'a' && ch <= 'z';
  const bool arm = comma_ && lower && pos_ > 0;
  comma_ = false;

  if (!c.raw.empty()) {
    if (key == "Backspace" || key == "Delete") {
      if (key == "Backspace" && c.caret) c.raw.erase(--c.caret, 1);
      if (key == "Delete" && c.caret < c.raw.size()) c.raw.erase(c.caret, 1);
      if (c.raw == ",") {
        Raw();
        return;
      }
      learned_key_.clear();
      learned_text_.clear();
      parts_ = 0;
      Refresh(engine);
      return;
    }
    if (key == "Enter") {
      if (c.dynamic())
        Choose(0, engine);
      else
        Raw();
      return;
    }
    if (!c.dynamic()) {
      const auto& b = c.split.boundaries;
      if (key == "ArrowLeft" || key == "ArrowRight" || key == "Home" || key == "End") {
        if (key == "ArrowLeft") {
          auto it = std::lower_bound(b.begin(), b.end(), static_cast<int>(c.caret));
          if (it != b.begin()) c.caret = *--it;
        } else if (key == "ArrowRight") {
          auto it = std::upper_bound(b.begin(), b.end(), static_cast<int>(c.caret));
          if (it != b.end()) c.caret = *it;
        } else
          c.caret = key == "Home" ? 0 : c.raw.size();
        Refresh(engine);
        return;
      }
      const auto& paging = options_.paging;
      // Keep the old ",." and "[]" preferences useful with both pairs.
      bool standard = paging == ",." || paging == "[]" || paging == ",.[]";
      bool prev = key == "PageUp" || (standard && (ch == ',' || ch == '[')) ||
                  (paging.size() == 2 && ch == char32_t(paging[0]));
      bool next = key == "PageDown" || (standard && (ch == '.' || ch == ']')) ||
                  (paging.size() == 2 && ch == char32_t(paging[1]));
      if (prev || next) {
        if (prev && c.page) --c.page;
        if (next && c.page + 1 < c.pages()) ++c.page;
        return;
      }
    }
    if (!ch) return;
    if (lower || (!c.dynamic() &&
                  (ch == '\'' || (ch == ';' && engine.CanTypeSemicolon(c.raw, c.caret))))) {
      if (c.raw.size() < 128) {
        c.raw.insert(c.caret++, 1, static_cast<char>(ch));
        Refresh(engine);
      }
      return;
    }
    size_t first = c.page * Composition::page_size;
    if (ch == ' ') {
      Choose(first, engine);
      return;
    }
    if (ch >= '1' && ch <= '9') {
      size_t i = first + ch - '1';
      if (i < c.candidates.size())
        Choose(i, engine);
      else if (!c.dynamic()) {
        Raw();
        Insert(value);
      }
      return;
    }
    // Shift+letter / punctuation commits the preedit before inserting the key.
    Choose(first, engine);
    if (!c.raw.empty()) Raw();
    Insert(Punctuation(ch));
    return;
  }

  if (arm) {
    Replace({pos_ - 1, pos_}, U"");
    --pos_;
    c.raw = "," + key;
    c.caret = 2;
    Refresh(engine);
    return;
  }
  if (lower && !english_) {
    c.raw = key;
    c.caret = 1;
    Refresh(engine);
    return;
  }
  if (searching) {
    if (key == "Enter") {
      if (search_.empty()) search_ = last_search_;
      Preview();
      last_search_ = search_;
      last_backwards_ = backwards_;
      highlight_ = !search_.empty();
      mode_ = Mode::Normal;
      search_.clear();
    } else if (key == "Backspace") {
      if (search_.empty())
        Escape();
      else {
        search_.pop_back();
        Preview();
      }
    } else if (ch)
      Insert(Punctuation(ch));
    return;
  }

  if (ch) {
    comma_ = ch == ',' && !options_.mappings.empty() &&
             (!pos_ || View(U" \t\n").find(text_[pos_ - 1]) != View::npos);
    Insert(Punctuation(ch));
  } else if (key == "Enter")
    Insert(U"\n");
  else if (key == "Tab")
    Insert(options_.expand_tab ? Text(Width('\t', Column(pos_)), ' ') : U"\t");
  else if (key == "Backspace" || key == "Delete") {
    auto r = Selection();
    if (r.start == r.end) {
      if (key == "Backspace" && r.start) --r.start;
      if (key == "Delete" && r.end < text_.size()) ++r.end;
    }
    if (block_insert_ && (r.start < block_insert_->start || key == "Delete")) block_insert_.reset();
    Replace(r, U"");
    pos_ = r.start;
  } else {
    block_insert_.reset();
    FinishRecording();
    if (key == "ArrowLeft" && pos_) --pos_;
    if (key == "ArrowRight" && pos_ < text_.size()) ++pos_;
    if (key == "ArrowUp" || key == "ArrowDown") pos_ = Vertical(key == "ArrowUp");
    if (key == "Home") pos_ = Start(pos_);
    if (key == "End") pos_ = End(pos_);
    selection_end_ = 0;
    grouping_ = false;
  }
}
}  // namespace szvim
