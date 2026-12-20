// 手自笔录 · GPL-3.0. Terminal, Python and WASM share this state machine.
// The host translates physical keys, renders and owns the dictionary engine.
#pragma once

#include <deque>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "engine.h"
#include "utf8.h"

namespace szvim {
using Engine = naive_pinyin::EngineImpl;
using Candidate = naive_pinyin::MatchCandidate;

enum class Mode { Normal, Insert, Visual, Search };

struct Range {
  size_t start, end;  // half-open, even for reversed selections
};

struct Options {
  bool vim = true;
  Text indent = U"    ";
  std::string punct = "zh";
  std::string paging = ",.";
  std::map<std::string, std::string> mappings = {
      {",check", "✅"}, {",cross", "❌"}, {",star", "⭐"}, {",warn", "⚠️"}, {",ok", "🆗"}};
};

struct Composition {
  static constexpr size_t page_size = 9;
  std::string raw;
  size_t caret = 0, page = 0;
  Engine::Preedit split;
  std::vector<Candidate> candidates;
  std::vector<std::string> mapping_keys;
  bool dynamic() const { return !raw.empty() && raw.front() == ','; }
  size_t pages() const {
    return candidates.empty() ? 1 : (candidates.size() + page_size - 1) / page_size;
  }
};

class Editor {
 public:
  explicit Editor(Text text = {}, bool english = false)
      : text_(std::move(text)), english_(english) {}
  void Configure(Options options);
  void Key(const std::string& key, Engine& engine);
  void Paste(View text);
  // External text/selection changes (browser paste, click, drag, JS assignment).
  void Sync(std::optional<Text> text, size_t start, size_t end, bool backwards = false);
  void CancelComposition();
  void ResolveMappings(const std::vector<std::string>& values);

  Mode mode() const { return mode_; }
  const char* ModeName() const;
  bool english() const { return english_; }
  bool pending() const { return op_ || waiting_; }
  const Text& text() const { return text_; }
  size_t cursor() const { return pos_; }
  Range Selection() const;
  const Composition& composition() const { return ime_; }
  const Text& search() const { return search_; }
  bool backwards() const { return backwards_; }
  View Highlight() const;
  size_t revision() const { return revision_; }
  size_t commits() const { return commits_; }
  const Options& options() const { return options_; }

 private:
  // Undo groups contain only replaced runs. One insertion including c/o is a single edit.
  struct Edit {
    size_t start, inserted;
    Text removed;
  };
  struct Undo {
    size_t cursor;
    std::vector<Edit> edits;
  };
  std::deque<Undo> undo_;
  bool grouping_ = false;
  void Replace(Range range, View value);
  void UndoLast();
  void Insert(View value);
  void NormalKey(const std::string& key);
  void Operate(char32_t op, Range range, bool linewise);
  void Put(bool after);
  void Join(bool space);
  void StartInsert(char32_t cmd);
  void Escape();

  size_t Start(size_t pos) const;
  size_t End(size_t pos) const;
  size_t First(size_t pos) const;
  size_t Clamp(size_t pos) const;
  size_t Vertical(bool up);
  size_t Word(char32_t motion) const;
  std::optional<size_t> Match(size_t pos) const;
  std::optional<Range> Object(char32_t object, bool around) const;
  void Move(size_t target, bool inclusive = false, bool linewise = false);
  void Find(View pattern, size_t from, bool backwards, bool include_start = false);
  void Preview();

  void InputKey(const std::string& key, Engine& engine);
  void Refresh(Engine& engine);
  void Choose(size_t index, Engine& engine);
  void Raw();
  Text Punctuation(char32_t ch);

  Options options_;
  Text text_;
  size_t pos_ = 0, anchor_ = 0, selection_end_ = 0;
  std::optional<size_t> column_;
  size_t revision_ = 0, commits_ = 0;
  Mode mode_ = Mode::Normal;
  char32_t op_ = 0, waiting_ = 0;
  Text register_;
  bool linewise_ = false;
  bool english_ = false, comma_ = false;
  bool single_open_ = true, double_open_ = true;
  Composition ime_;
  std::string learned_key_;
  Text learned_text_;
  int parts_ = 0;

  Text search_, last_search_;
  size_t origin_ = 0;
  bool backwards_ = false, last_backwards_ = false, highlight_ = false;
};
}  // namespace szvim
