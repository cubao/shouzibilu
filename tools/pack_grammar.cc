// Extract a compact, exact-key subset of Wanxiang's Simplified Chinese LTS
// model. Format references: lotem/librime-octagram (gram_db, gram_encoding)
// and the Darts-clone double-array layout. No Rime runtime is needed.
// Input data: amzxyz/rime-wanxiang-data, CC BY 4.0. See NOTICE.md.
#include "grammar.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace {

using naive_pinyin::Grammar;
using Key = std::array<uint16_t, Grammar::kMaxLength>;
struct Row {
  Key key;
  unsigned char score;
};

uint32_t Read32(const unsigned char* p) {
  return p[0] | (p[1] << 8) | (p[2] << 16) | (uint32_t{p[3]} << 24);
}

// Values in the source are natural logs scaled by 10,000. A single cutoff
// would discard virtually every short collocation. Use a floor per length.
int Bonus(const Key& key, int n, uint32_t value) {
  const bool rear = key[n - 1] == '$';
  constexpr uint32_t floor[] = {0, 0, 80000, 136800, 183500, 224000, 177000};
  if (!rear && value < floor[n]) return 0;
  // Lite takes the best of the default (-6), a collocation (log w - 14),
  // and a sentence ending (log w - 18). Store the gain over the default.
  const uint32_t baseline = rear ? 120000 : 80000;
  if (value <= baseline) return 0;
  return std::min<uint64_t>(255, ((uint64_t{value} - baseline) * Grammar::kScale + 5000) / 10000);
}

class Packer {
 public:
  void Read(const char* path) {
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    const auto size = input.tellg();
    input.seekg(0);
    unsigned char header[44];
    if (!input.read(reinterpret_cast<char*>(header), sizeof(header)) ||
        std::memcmp(header, "Rime::Grammar/1.0", 18) || Read32(header + 40) != 4)
      throw std::runtime_error("invalid Rime grammar header");
    const uint32_t count = Read32(header + 36);
    if (!count || count % 256 || size != std::streamoff(44 + 4ULL * count))
      throw std::runtime_error("unexpected double-array size");
    units_.resize(count);
    if (!input.read(reinterpret_cast<char*>(units_.data()), 4ULL * count))
      throw std::runtime_error("short read");

    // Invert the XOR transition once. Darts can share suffix states, so
    // enumerate paths, not unique nodes. Two bytes per unit avoid probing
    // 255 labels at each of the tens of millions of nodes.
    first_.resize(count);
    next_.resize(count);
    for (uint32_t i = count; i-- > 0;) {
      auto& unit = units_[i];
      unit = Read32(reinterpret_cast<const unsigned char*>(&unit));
      const uint32_t label = unit & 0x800000ff;
      if (!label || label > 255) continue;
      const uint32_t base = i ^ label;
      next_[i] = first_[base];
      first_[base] = static_cast<unsigned char>(label);
    }
    Visit(0, 0, 0);
  }

  void Write(const char* path) {
    std::ofstream output;
    output.exceptions(std::ios::badbit | std::ios::failbit);
    output.open(path, std::ios::binary);
    output.write(Grammar::kMagic, sizeof(Grammar::kMagic));
    for (int n = Grammar::kMinLength; n <= Grammar::kMaxLength; ++n) {
      auto& block = rows_[n];
      std::sort(block.begin(), block.end(),
                [](const Row& a, const Row& b) { return a.key < b.key; });
      std::vector<uint32_t> counts(Grammar::kLimit - Grammar::kFirst);
      for (const auto& row : block) ++counts[row.key[0] - Grammar::kFirst];
      for (uint32_t count : counts) {
        for (int shift = 0; shift < 32; shift += 8)
          output.put(static_cast<char>(count >> shift));
      }
      for (const auto& row : block) {
        for (int i = 1; i < n; ++i) {
          output.put(static_cast<char>(row.key[i] >> 8));
          output.put(static_cast<char>(row.key[i]));
        }
        output.put(row.score);
      }
      std::cout << n << "-grams: " << block.size() << '\n';
    }
    std::cout << "wanxiang.gram.bin: " << output.tellp() << " bytes\n";
    output.close();
  }

 private:
  void Visit(uint32_t index, int depth, int lead) {
    const uint32_t unit = units_[index];
    const uint32_t base = index ^ ((unit >> 10) << ((unit & 0x200) ? 8 : 0));
    if (base >= units_.size()) throw std::runtime_error("invalid double-array offset");
    if (unit & 0x100) {
      if (lead || !(units_[base] >> 31)) throw std::runtime_error("invalid leaf");
      if (depth >= Grammar::kMinLength) {
        int score = Bonus(key_, depth, units_[base] & 0x7fffffff);
        if (score) rows_[depth].push_back({key_, static_cast<unsigned char>(score)});
      }
    }
    if (depth == Grammar::kMaxLength || (depth && key_[depth - 1] == '$')) return;
    for (int b = first_[base]; b; b = next_[base ^ b]) {
      if (lead) {
        // Rime escapes a zero low byte with 0xe1, followed by the high byte.
        int cp = lead == 0xe1 ? (b - 0x40) * 256 : (lead - 0x40) * 256 + b;
        if (cp < Grammar::kFirst || cp >= Grammar::kLimit) continue;
        key_[depth] = static_cast<uint16_t>(cp);
      } else if (b == '$' && depth) {
        key_[depth] = '$';
      } else {
        if ((b >= 0x80 && b < 0xe0) || b == 0xe1) Visit(base ^ b, depth, b);
        continue;
      }
      Visit(base ^ b, depth + 1, 0);
      key_[depth] = 0;
    }
  }

  Key key_{};
  std::vector<uint32_t> units_;
  std::vector<unsigned char> first_, next_;
  std::array<std::vector<Row>, Grammar::kMaxLength + 1> rows_;
};

}  // namespace

int main(int argc, char** argv) {
  try {
    if (argc != 3) throw std::runtime_error("usage: pack_grammar input.gram output.bin");
    Packer packer;
    packer.Read(argv[1]);
    packer.Write(argv[2]);
  } catch (const std::exception& e) {
    std::cerr << "pack_grammar: " << e.what() << '\n';
    return 1;
  }
}
