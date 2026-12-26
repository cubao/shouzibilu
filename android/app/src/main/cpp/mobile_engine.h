// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <cstdint>
#include <string_view>
#include <vector>

#include "engine.h"

namespace szime {

// Views the sorted v3 asset in place. The bytes must outlive the engine.
// The regular desktop trie expands ~1.5 million rows into heap allocations.
// Here we materialize only the paths reachable in the current syllable DAG.
class MobileEngine final : public naive_pinyin::EngineImpl {
 public:
  MobileEngine(std::string_view dictionary, const std::string& scheme);

 private:
  const naive_pinyin::Dict& DictionaryFor(const std::string& input) const override;
  std::string_view Row(size_t i) const;

  std::string_view data_;
  std::vector<uint32_t> offsets_;
  std::unordered_map<std::string, std::string> codes_;
  mutable naive_pinyin::Dict current_;
};

}  // namespace szime
