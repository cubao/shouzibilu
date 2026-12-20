// Export the original natural-code JSON for existing npm and macOS consumers.
#include <iostream>
#include <nlohmann/json.hpp>

#include "shuangpin.h"

int main() {
  nlohmann::json config;
  config["shuangpin"]["map"] = naive_pinyin::ShuangpinMap("ziranma");
  std::cout << config.dump(2) << '\n';
  return std::cout ? 0 : 1;
}
