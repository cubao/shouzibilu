// GPL-3.0
#pragma once
#include <deque>
#include <string>

#include "layout.h"

namespace szvim {
struct Event {
  std::string key;
  std::string paste;
};

class Keyboard {
 public:
  explicit Keyboard(const KeyboardLayout& layout);
  Event Read(bool accepts_taps);

 private:
  const KeyboardLayout& layout_;
  std::string Key(int code, int mods = 0) const;
  int Byte(int timeout = -1);
  Event Escape();
  Event ReadPaste();
  Event Csi(const std::string& parameters, char final);
  bool pasting_ = false;
  std::string paste_;
  std::deque<int> pending_;
  int modifier_ = 0;
  bool local_modifiers_ = false, focused_ = true;
};
}  // namespace szvim
