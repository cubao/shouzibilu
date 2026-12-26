// SPDX-License-Identifier: GPL-3.0-only
#include "mobile_engine.h"

#include <algorithm>
#include <stdexcept>
#include <unordered_set>

#include "shuangpin.h"

namespace szime {
namespace {
naive_pinyin::Config Settings(const std::string& scheme) {
  naive_pinyin::Config settings;
  settings.shuangpin_map = naive_pinyin::ShuangpinMap(scheme);
  settings.max_candidates = 54;
  return settings;
}
}  // namespace

MobileEngine::MobileEngine(std::string_view dictionary, const std::string& scheme)
    : EngineImpl(Settings(scheme)), data_(dictionary), codes_(naive_pinyin::ShuangpinMap(scheme)) {
  if (data_.size() > UINT32_MAX) throw std::invalid_argument("Dictionary too large");
  offsets_.reserve(data_.size() / 32);
  for (size_t pos = 0; pos < data_.size();) {
    if (data_[pos] != '#' && data_[pos] != '\n') offsets_.push_back(pos);
    const auto end = data_.find('\n', pos);
    if (end == data_.npos) break;
    pos = end + 1;
  }
  if (offsets_.empty()) throw std::invalid_argument("Empty dictionary");
  offsets_.push_back(data_.size());
}

std::string_view MobileEngine::Row(size_t i) const {
  return data_.substr(offsets_[i], offsets_[i + 1] - offsets_[i]);
}

const naive_pinyin::Dict& MobileEngine::DictionaryFor(const std::string& input) const {
  const auto seg = codes_.empty() ? naive_pinyin::SegmentFullPinyin(input)
                                  : naive_pinyin::SegmentShuangpin(input, codes_);
  current_ = {};
  std::unordered_set<size_t> loaded;
  std::string key;
  const auto visit = [&](auto&& self, int start) -> void {
    while (seg.boundary[start]) ++start;
    const size_t base = key.size();
    for (const auto& edge : seg.edges_from[start]) {
      if (base) key += ' ';
      key += edge.syllable;
      // Tab sorts before space. The exact reading, if present, immediately
      // precedes its longer phrases. The space test rejects e.g. a -> ai.
      const auto it = std::lower_bound(offsets_.begin(), offsets_.end() - 1, key,
          [this](uint32_t offset, std::string_view prefix) {
            return data_.substr(offset, prefix.size()) < prefix;
          });
      size_t i = it - offsets_.begin();
      auto followed_by = [&](char sep) {
        if (i + 1 == offsets_.size()) return false;
        const auto row = Row(i);
        return row.size() > key.size() && row[key.size()] == sep &&
               row.substr(0, key.size()) == key;
      };
      if (followed_by('\t')) {
        if (loaded.insert(i).second) {
          auto row = Row(i);
          current_.Load(row.data(), row.size());
        }
        ++i;
      }
      if (followed_by(' ')) self(self, edge.end);
      key.resize(base);
    }
  };
  for (int pos = 0; pos < seg.length; ++pos) {
    if (!seg.boundary[pos]) visit(visit, pos);
  }
  return current_;
}
}  // namespace szime
