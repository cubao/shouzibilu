// GPL-3.0
#pragma once
#include <deque>
#include <string>

namespace szvim {
struct Event {
  std::string key;
  std::string paste;
};

class Keyboard {
 public:
  Event Read();

 private:
  int Byte(int timeout = -1);
  Event Escape();
  Event ReadPaste();
  Event Csi(const std::string& parameters, char final);
  bool pasting_ = false;
  std::string paste_;
  std::deque<int> pending_;
  int shift_ = 0;
};
}  // namespace szvim
