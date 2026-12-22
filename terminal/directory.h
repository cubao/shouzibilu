// GPL-3.0. A small, terminal-only directory tree used by szvim.
#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "utf8.h"

namespace szvim {

struct DirectoryEntry {
  std::filesystem::path path;
  std::string label;
  size_t depth = 0;
  bool directory = false;
  bool expanded = false;
};

class DirectoryView {
 public:
  enum class Action { None, Open, Quit, Close, NextTab, PreviousTab };

  explicit DirectoryView(std::string root);

  Action Key(const std::string& key, std::string* path = nullptr);
  void Paste(View text);
  void Resize(size_t rows) { height_ = rows; ClampCursor(); }
  void ClearMessage() { message_.clear(); }

  const std::filesystem::path& root() const { return root_; }
  const std::vector<DirectoryEntry>& entries() const { return entries_; }
  size_t cursor() const { return cursor_; }
  size_t top() const { return top_; }
  const Text& prompt() const { return prompt_; }
  const Text& input() const { return input_; }
  const Text& message() const { return message_; }

 private:
  enum class Prompt { None, New, Rename, Command };

  void Refresh();
  void Add(const std::filesystem::path& path, size_t depth);
  void ClampCursor();
  void Move(int delta);
  void SetPrompt(Prompt prompt);
  Action Submit(std::string* path);
  std::filesystem::path Selected() const;
  bool SelectedDirectory() const;
  std::filesystem::path NameInRoot(View name) const;
  void SetError(const std::string& error);

  std::filesystem::path root_;
  std::vector<DirectoryEntry> entries_;
  std::vector<std::filesystem::path> expanded_;
  size_t cursor_ = 0, top_ = 0, height_ = 20;
  Prompt prompt_kind_ = Prompt::None;
  Text prompt_, input_, message_;
  bool pending_g_ = false;
};

}  // namespace szvim
