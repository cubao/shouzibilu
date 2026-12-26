// 手自笔录 · GPL-3.0. Compact collocations from Wanxiang LTS (CC BY 4.0).
#pragma once

#include <array>
#include <cstdint>
#include <string_view>
#include <vector>

namespace naive_pinyin {

// WXGRAM1: 8-byte magic (including NUL), followed by one block per length
// from 2 to 6. Each block starts with one little-endian u32 row count per
// leading character in [0x4000, 0xa000). Sorted rows omit this character.
// Each remaining character occupies two big-endian bytes for bytewise search.
// The last byte is the positive score increment in eighths of a log unit.
class Grammar {
 public:
  static constexpr char kMagic[] = "WXGRAM1";
  static constexpr int kMinLength = 2;
  static constexpr int kMaxLength = 6;
  static constexpr int kFirst = 0x4000;
  static constexpr int kLimit = 0xa000;
  static constexpr int kScale = 8;

  // Invalid data clears the model, so the matcher can use unigram DP.
  bool Load(const char* bytes, size_t size);
  bool empty() const { return data_.empty(); }

  // Best collocation across the new word boundary, with two words of history.
  double Score(std::string_view previous, std::string_view last,
               std::string_view word, bool rear) const;

 private:
  int Lookup(const unsigned char* key, int length) const;

  std::array<std::vector<uint32_t>, kMaxLength + 1> offsets_;
  std::vector<unsigned char> data_;
};

}  // namespace naive_pinyin
