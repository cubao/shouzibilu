// 手自笔录 · GPL-3.0. Only :set is portable. The terminal handles its file commands.
#include "editor.h"

namespace szvim {
namespace {
View TakeWord(View& s) {
  auto first = s.find_first_not_of(U" \t");
  if (first == View::npos) return {};
  s.remove_prefix(first);
  auto end = s.find_first_of(U" \t");
  auto word = s.substr(0, end);
  s.remove_prefix(word.size());
  return word;
}
}  // namespace

void Editor::CommandKey(const std::string& key) {
  if (key == "Enter") {
    mode_ = Mode::Normal;
    Text command = std::exchange(command_, {});
    View args = View(command).substr(1);
    auto name = TakeWord(args);
    if (name == U"set" || name == U"se")
      SetOptions(args);
    else if (!name.empty()) {
      if (file_command_)
        file_command_(command);
      else
        message_ = U"Unknown command: " + command;
    }
  } else if (key == "Backspace") {
    command_.pop_back();
    if (command_.empty()) mode_ = Mode::Normal;
  } else {
    auto ch = Decode(key);
    if (ch.size() == 1) command_ += ch;
  }
}

void Editor::SetOptions(View args) {
  bool numbers = options_.line_numbers, expand = options_.expand_tab;
  Text status;
  auto report = [&](View v) {
    if (!status.empty()) status += ' ';
    status += v;
  };
  bool any = false;
  for (;;) {
    auto word = TakeWord(args);
    if (word.empty()) break;
    any = true;
    auto key = word;
    char32_t suffix = 0;
    if (key.back() == '?' || key.back() == '!') {
      suffix = key.back();
      key.remove_suffix(1);
    }
    bool off = key.substr(0, 2) == U"no";
    bool invert = key.substr(0, 3) == U"inv";
    if (off || invert) key.remove_prefix(off ? 2 : 3);
    bool number = key == U"nu" || key == U"number";
    bool et = key == U"et" || key == U"expandtab";
    if ((number || et) && (!suffix || (!off && !invert))) {
      bool& option = number ? numbers : expand;
      if (suffix == '?')
        report(number ? (option ? U"number" : U"nonumber")
                      : (option ? U"expandtab" : U"noexpandtab"));
      else
        option = (invert || suffix == '!') ? !option : !off;
    } else if (word == U"ts?" || word == U"tabstop?") {
      report(U"tabstop=4");
    } else if (word == U"sw?" || word == U"shiftwidth?") {
      report(U"shiftwidth=4");
    } else {
      message_ = U"Only number and expandtab can be changed (ts=4 sw=4): " + Text(word);
      return;
    }
  }
  if (!any) {
    report(numbers ? U"number" : U"nonumber");
    report(expand ? U"expandtab" : U"noexpandtab");
    report(U"ts=4 sw=4");
  }
  options_.line_numbers = numbers;
  options_.expand_tab = expand;
  message_ = std::move(status);
}
}  // namespace szvim
