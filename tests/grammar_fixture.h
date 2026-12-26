// Small WXGRAM1 fixture writer independent of the upstream .gram reader.
#pragma once

#include <algorithm>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace grammar_test {

inline std::string BuildGrammar(std::vector<std::pair<std::u16string, int>> rows =
                                    {{u"无关", 1}}) {
  std::string data("WXGRAM1\0", 8);
  std::sort(rows.begin(), rows.end());
  for (size_t n = 2; n <= 6; ++n) {
    const size_t counts = data.size();
    data.resize(counts + 4 * 0x6000);
    for (const auto& [key, score] : rows) {
      if (key.size() != n) continue;
      ++data.at(counts + (key[0] - 0x4000) * 4);
      for (size_t i = 1; i < n; ++i) {
        data.push_back(static_cast<char>(key[i] >> 8));
        data.push_back(static_cast<char>(key[i]));
      }
      data.push_back(static_cast<char>(score * 8));
    }
  }
  return data;
}

}  // namespace grammar_test
