// GPL-3.0. Filesystem operations for szvim's terminal directory view.
#include "directory.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <system_error>

namespace szvim {
namespace {
namespace fs = std::filesystem;

bool Same(const fs::path& a, const fs::path& b) {
  std::error_code ec;
  return fs::equivalent(a, b, ec) && !ec;
}

std::string DisplayName(const fs::path& path) {
  auto name = path.filename().string();
  return name.empty() ? path.string() : name;
}

bool Before(const fs::directory_entry& a, const fs::directory_entry& b) {
  std::error_code ea, eb;
  const bool ad = a.is_directory(ea), bd = b.is_directory(eb);
  if (ad != bd) return ad > bd;
  return a.path().filename().string() < b.path().filename().string();
}
}  // namespace

DirectoryView::DirectoryView(std::string root) {
  std::error_code ec;
  root_ = fs::absolute(fs::path(std::move(root)), ec);
  if (ec) throw std::runtime_error("Cannot resolve directory");
  root_ = fs::weakly_canonical(root_, ec);
  if (ec || !fs::is_directory(root_, ec)) throw std::runtime_error("Not a directory");
  expanded_.push_back(root_);
  Refresh();
}

void DirectoryView::SetError(const std::string& error) {
  message_ = Decode(error);
}

void DirectoryView::Add(const fs::path& path, size_t depth) {
  std::error_code ec;
  const auto status = fs::symlink_status(path, ec);
  const bool directory = !ec && !fs::is_symlink(status) && fs::is_directory(status);
  bool expanded = false;
  if (directory) {
    expanded = std::any_of(expanded_.begin(), expanded_.end(), [&](const fs::path& p) {
      return Same(p, path);
    });
  }
  entries_.push_back({path, DisplayName(path), depth, directory, expanded});
  if (!directory || !expanded) return;
  std::vector<fs::directory_entry> children;
  for (fs::directory_iterator it(path, fs::directory_options::skip_permission_denied, ec);
       !ec && it != fs::directory_iterator(); it.increment(ec)) {
    if (!ec) children.push_back(*it);
  }
  std::sort(children.begin(), children.end(), Before);
  for (const auto& child : children) Add(child.path(), depth + 1);
}

void DirectoryView::Refresh() {
  entries_.clear();
  std::error_code ec;
  std::vector<fs::directory_entry> children;
  for (fs::directory_iterator it(root_, fs::directory_options::skip_permission_denied, ec);
       !ec && it != fs::directory_iterator(); it.increment(ec)) {
    if (!ec) children.push_back(*it);
  }
  std::sort(children.begin(), children.end(), Before);
  for (const auto& child : children) Add(child.path(), 0);
  ClampCursor();
}

void DirectoryView::ClampCursor() {
  if (entries_.empty()) {
    cursor_ = top_ = 0;
    return;
  }
  cursor_ = std::min(cursor_, entries_.size() - 1);
  if (cursor_ < top_) top_ = cursor_;
  if (height_ && cursor_ >= top_ + height_) top_ = cursor_ + 1 - height_;
}

void DirectoryView::Move(int delta) {
  if (entries_.empty()) return;
  if (delta < 0)
    cursor_ = std::max<size_t>(0, cursor_ - static_cast<size_t>(-delta));
  else
    cursor_ = std::min(entries_.size() - 1, cursor_ + static_cast<size_t>(delta));
  ClampCursor();
}

std::filesystem::path DirectoryView::Selected() const {
  return entries_.empty() ? root_ : entries_[cursor_].path;
}

bool DirectoryView::SelectedDirectory() const {
  return !entries_.empty() && entries_[cursor_].directory;
}

void DirectoryView::SetPrompt(Prompt prompt) {
  prompt_kind_ = prompt;
  input_.clear();
  if (prompt == Prompt::New)
    prompt_ = U"New file: ";
  else if (prompt == Prompt::Rename)
    prompt_ = U"Rename: ";
  else
    prompt_ = U":";
}

std::filesystem::path DirectoryView::NameInRoot(View name) const {
  std::string value = Encode(name);
  if (value.empty() || value == "." || value == ".." || value.find('/') != std::string::npos ||
      value.find('\\') != std::string::npos)
    throw std::runtime_error("Use a plain file name");
  return root_ / value;
}

DirectoryView::Action DirectoryView::Submit(std::string* path) {
  try {
    if (prompt_kind_ == Prompt::New) {
      auto target = NameInRoot(input_);
      std::error_code ec;
      if (fs::exists(target, ec)) throw std::runtime_error("File exists");
      std::ofstream out(target, std::ios::binary);
      if (!out) throw std::runtime_error("Cannot create file");
      out.close();
      if (path) *path = target.string();
      message_ = U"Created " + Decode(DisplayName(target));
      Refresh();
    } else if (prompt_kind_ == Prompt::Rename) {
      auto target = NameInRoot(input_);
      auto source = Selected();
      if (Same(source, target)) throw std::runtime_error("Same file name");
      std::error_code ec;
      if (fs::exists(target, ec)) throw std::runtime_error("File exists");
      fs::rename(source, target, ec);
      if (ec) throw std::runtime_error("Cannot rename: " + ec.message());
      message_ = U"Renamed to " + Decode(DisplayName(target));
      Refresh();
    } else if (prompt_kind_ == Prompt::Command) {
      View command = input_;
      if (!command.empty() && command.front() == ':') command.remove_prefix(1);
      auto space = command.find_first_of(U" \t");
      auto name = command.substr(0, space);
      auto first_arg = space == View::npos ? View::npos : command.find_first_not_of(U" \t", space);
      auto args = first_arg == View::npos ? View{} : command.substr(first_arg);
      if (name == U"q" || name == U"q!") return Action::Quit;
      if (name == U"new" || name == U"newfile") {
        prompt_kind_ = Prompt::New;
        input_ = Text(args);
        return Submit(path);
      }
      if (name == U"rename" || name == U"mv") {
        prompt_kind_ = Prompt::Rename;
        input_ = Text(args);
        return Submit(path);
      }
      if (name == U"delete" || name == U"rm") {
        auto target = entries_.empty() ? root_ : Selected();
        std::error_code ec;
        if (fs::is_directory(target, ec) && !fs::is_empty(target, ec))
          throw std::runtime_error("Directory is not empty");
        if (!fs::remove(target, ec) || ec) throw std::runtime_error("Cannot delete");
        message_ = U"Deleted " + Decode(DisplayName(target));
        Refresh();
      } else {
        throw std::runtime_error("Commands: :new, :rename, :delete, :q");
      }
    }
  } catch (const std::exception& e) {
    SetError(e.what());
  }
  prompt_kind_ = Prompt::None;
  prompt_.clear();
  input_.clear();
  return Action::None;
}

void DirectoryView::Paste(View text) {
  if (prompt_kind_ != Prompt::None && text.find_first_of(U"\r\n") == View::npos) input_ += text;
}

DirectoryView::Action DirectoryView::Key(const std::string& key, std::string* path) {
  if (prompt_kind_ != Prompt::None) {
    if (key == "Escape") {
      prompt_kind_ = Prompt::None;
      prompt_.clear();
      input_.clear();
    } else if (key == "Backspace") {
      if (!input_.empty()) input_.pop_back();
    } else if (key == "Enter") {
      return Submit(path);
    } else {
      auto text = Decode(key);
      if (text.find_first_of(U"\r\n") == View::npos) input_ += text;
    }
    return Action::None;
  }
  if (pending_g_) {
    pending_g_ = false;
    if (key == "t") return Action::NextTab;
    if (key == "T") return Action::PreviousTab;
  }
  if (key == "g") {
    pending_g_ = true;
    return Action::None;
  }
  if (key == "ArrowUp" || key == "k") Move(-1);
  else if (key == "ArrowDown" || key == "j") Move(1);
  else if (key == "Home") {
    cursor_ = 0;
    ClampCursor();
  } else if (key == "End") {
    cursor_ = entries_.empty() ? 0 : entries_.size() - 1;
    ClampCursor();
  } else if (key == "PageUp") Move(-static_cast<int>(std::max<size_t>(1, height_)));
  else if (key == "PageDown") Move(static_cast<int>(std::max<size_t>(1, height_)));
  else if (key == "ArrowLeft" || key == "h" || key == "Backspace") {
    if (!entries_.empty() && (key != "Backspace" || SelectedDirectory()) &&
        entries_[cursor_].directory && entries_[cursor_].expanded) {
      auto p = entries_[cursor_].path;
      expanded_.erase(std::remove_if(expanded_.begin(), expanded_.end(), [&](const fs::path& x) {
                        return Same(x, p);
                      }),
                      expanded_.end());
      Refresh();
    } else if (root_ != root_.root_path()) {
      root_ = root_.parent_path();
      expanded_.clear();
      expanded_.push_back(root_);
      cursor_ = 0;
      Refresh();
    }
  } else if (key == "ArrowRight" || key == "l") {
    if (SelectedDirectory() && !entries_[cursor_].expanded) {
      expanded_.push_back(entries_[cursor_].path);
      Refresh();
    }
  } else if (key == "Enter") {
    if (entries_.empty()) return Action::None;
    if (SelectedDirectory()) {
      if (entries_[cursor_].expanded) {
        auto p = entries_[cursor_].path;
        expanded_.erase(std::remove_if(expanded_.begin(), expanded_.end(), [&](const fs::path& x) {
                          return Same(x, p);
                        }),
                        expanded_.end());
      } else {
        expanded_.push_back(entries_[cursor_].path);
      }
      Refresh();
    } else if (path) {
      *path = entries_[cursor_].path.string();
      return Action::Open;
    }
  } else if (key == "n") SetPrompt(Prompt::New);
  else if (key == "r") {
    if (!entries_.empty()) SetPrompt(Prompt::Rename);
  } else if (key == "d") {
    if (entries_.empty()) return Action::None;
    try {
      auto target = Selected();
      std::error_code ec;
      if (fs::is_directory(target, ec) && !fs::is_empty(target, ec))
        throw std::runtime_error("Directory is not empty");
      if (!fs::remove(target, ec) || ec) throw std::runtime_error("Cannot delete");
      message_ = U"Deleted " + Decode(DisplayName(target));
      Refresh();
    } catch (const std::exception& e) {
      SetError(e.what());
    }
  } else if (key == ":") SetPrompt(Prompt::Command);
  return Action::None;
}

}  // namespace szvim
