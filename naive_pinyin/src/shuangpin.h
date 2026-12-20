// GPL-3.0. Built-in two-key schemes shared by the native and WASM engines.
#pragma once

#include <map>
#include <string>
#include <unordered_map>
#include <vector>

namespace naive_pinyin {
struct ShuangpinScheme {
  std::string name, label;
  std::map<std::string, char> initials;
  std::map<std::string, std::string> zero;
  std::map<std::string, char> finals;
};

const std::vector<ShuangpinScheme>& ShuangpinSchemes();
// Full pinyin returns an empty map. An unknown name is a configuration error.
std::unordered_map<std::string, std::string> ShuangpinMap(std::string name);
}  // namespace naive_pinyin
