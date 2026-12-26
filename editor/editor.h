// 手自笔录 · GPL-3.0. Terminal, Python, WASM and macOS share this state machine.
// The host translates physical keys, renders and owns the dictionary engine.
#pragma once

#include <deque>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "columns.h"
#include "engine.h"
#include "input_keys.h"

namespace szvim {
using Engine = naive_pinyin::EngineImpl;
using Candidate = naive_pinyin::MatchCandidate;

enum class Mode { Normal, Insert, Visual, VisualLine, VisualBlock, Search, Command };

struct Range {
  size_t start, end;                     // half-open, even for reversed selections
  size_t trim_left = 0, trim_right = 0;  // unselected cells at a block edge inside a Tab
};

struct Options {
  bool vim = true;
  bool line_numbers = true, expand_tab = true;
  std::string punct = "zh";
  std::string paging = kDefaultPagingKeys;
  std::map<std::string, std::string> mappings = {
      {",check", "✅"}, {",cross", "❌"}, {",star", "⭐"}, {",warn", "⚠️"}, {",ok", "🆗"}};
  bool learn = true;
  bool step_visible_syllables = false;
};

struct Composition {
  static constexpr size_t page_size = 9;
  std::string raw;
  size_t caret = 0, page = 0;
  Engine::Preedit split;
  std::vector<Candidate> candidates;
  std::vector<std::string> mapping_keys;
  bool dynamic() const { return !raw.empty() && raw.front() == ','; }
  bool literal() const { return IsLiteralWord(raw); }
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
  bool IsVisual() const {
    return mode_ == Mode::Visual || mode_ == Mode::VisualLine || mode_ == Mode::VisualBlock;
  }
  const Text& text() const { return text_; }
  size_t cursor() const { return pos_; }
  // DOM selections are contiguous. A block uses a collapsed caret and one range per row.
  Range Selection() const;
  std::vector<Range> SelectionRanges() const;
  bool Reversed() const { return IsVisual() && pos_ < anchor_; }
  const Text& command() const { return command_; }
  const Text& message() const { return message_; }
  void SetFileCommandHandler(std::function<void(View)> handler) {
    file_command_ = std::move(handler);
  }
  // The terminal owns tab navigation.  The editor only reports gt/gT after
  // resolving the two-key Normal-mode sequence.
  void SetTabHandler(std::function<void(bool)> handler) {
    tab_command_ = std::move(handler);
  }
  // For hosts tracking rich-text positions. Called before each splice, including
  // undo, with scalar offsets into the current text. Do not re-enter the editor.
  void SetEditObserver(std::function<void(Range, View)> observer) {
    edit_observer_ = std::move(observer);
  }
  const Composition& composition() const { return ime_; }
  const Text& search() const { return search_; }
  bool backwards() const { return backwards_; }
  View Highlight() const;
  size_t revision() const { return revision_; }
  size_t commits() const { return commits_; }
  const Options& options() const { return options_; }

 private:
  struct Point {
    size_t row, col;
  };
  struct Area {
    Mode mode;
    Point anchor, cursor;
    std::optional<size_t> desired;
    bool to_end;
    size_t id;
  };
  // Undo groups contain only replaced runs. One insertion including c/o is a single edit.
  struct Edit {
    size_t start, inserted;
    Text removed;
  };
  struct Undo {
    size_t cursor;
    std::vector<Edit> edits;
    std::optional<Area> area;
  };
  std::deque<Undo> undo_;
  bool grouping_ = false;
  void Replace(Range range, View value);
  void UndoLast();
  void Insert(View value);
  // A change is the resolved Normal command plus committed text. Repeating a
  // change never has to replay preedit, candidate choices or language toggles.
  struct Change {
    char32_t op, prefix;
    std::string key;
    std::optional<Area> visual;
    Text inserted;
    size_t erase_left = 0, erase_right = 0;
    bool repeat_block = false;
  };
  std::optional<Area> last_area_;
  size_t area_id_ = 0;
  std::optional<Change> last_change_, inserting_;
  size_t insert_start_ = 0;
  bool changed_before_insert_ = false;
  void RememberArea();
  void AdjustArea(size_t at, View removed, View added);
  void SelectArea(const Area& area, bool relative);
  void NormalInput(const std::string& key);
  void FinishRecording();
  void Repeat();
  void NormalKey(const std::string& key);
  void CommandKey(const std::string& key);
  void SetOptions(View args);
  Text ShiftIndent(size_t& start, size_t column, bool right) const;
  void Operate(char32_t op, Range range, bool linewise);
  void Put(bool after);
  void Join(bool space);
  void StartInsert(char32_t cmd);
  void Escape();

  void ToggleVisual(Mode target);
  void VisualKey(char32_t c);
  void ReplaceVisual(char32_t c);
  struct Block {
    size_t left, right;
    std::vector<Range> rows;
  };
  Block Rectangle() const;
  Text RowText(Range row) const;
  void ExpandEdges(std::vector<Range>& rows, char32_t op);
  void OperateBlock(char32_t op, Block block);
  void BeginBlockInsert(char32_t op, const Block& block);
  void FinishBlockInsert();
  void PasteBlock(Block block, std::optional<View> paste = {});
  void PutBlock(size_t line, size_t col, const std::vector<Text>& rows, size_t width);

  size_t Column(size_t pos) const;
  size_t AtColumn(size_t start, size_t column) const;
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
  std::vector<Text> block_register_;
  size_t register_width_ = 0;
  bool block_to_end_ = false;
  struct BlockInsert {
    size_t start, origin;
    bool change;
    std::vector<std::pair<size_t, size_t>> targets;  // offset, spaces to pad
  };
  std::optional<BlockInsert> block_insert_;
  Text command_, message_;
  std::function<void(View)> file_command_;
  std::function<void(bool)> tab_command_;
  std::function<void(Range, View)> edit_observer_;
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
