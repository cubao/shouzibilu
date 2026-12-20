// GPL-3.0. Translate printable US QWERTY input, never paste or named events.
#pragma once

#include <array>
#include <string>

namespace szvim {
class KeyboardLayout {
 public:
  explicit KeyboardLayout(const std::string& name_or_path);
  const std::string& operator[](unsigned char key) const { return keys_.at(key); }
  int Shifted(int key) const {
    return key >= 32 && key < 127 && shifted_[key] ? shifted_[key] : key;
  }
  static std::string Export(const std::string& name);

 private:
  std::array<std::string, 128> keys_{};
  std::array<char, 128> shifted_{};
};
}  // namespace szvim
