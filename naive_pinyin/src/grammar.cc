#include "grammar.h"

#include <algorithm>
#include <cstring>
#include <limits>

namespace naive_pinyin {
namespace {

// The compact model covers the two-byte CJK range of Rime's gram encoding.
// A character outside it ends a match, including a supplementary code point.
bool Encode(const char* utf8, unsigned char* out) {
  const auto* p = reinterpret_cast<const unsigned char*>(utf8);
  if (p[0] < 0xe4 || p[0] > 0xe9 ||
      (p[1] & 0xc0) != 0x80 || (p[2] & 0xc0) != 0x80) return false;
  out[0] = ((p[0] & 0xf) << 4) | ((p[1] & 0x3f) >> 2);
  out[1] = ((p[1] & 3) << 6) | (p[2] & 0x3f);
  return true;
}

}  // namespace

bool Grammar::Load(const char* bytes, size_t size) {
  *this = Grammar();
  if (!bytes || size < sizeof(kMagic) || size > std::numeric_limits<uint32_t>::max() ||
      std::memcmp(bytes, kMagic, sizeof(kMagic)) != 0) return false;

  const auto* src = reinterpret_cast<const unsigned char*>(bytes);
  size_t pos = sizeof(kMagic);
  constexpr size_t kHeads = kLimit - kFirst;
  bool any = false;
  for (int n = kMinLength; n <= kMaxLength; ++n) {
    if (size - pos < kHeads * 4) return false;
    const unsigned char* counts = src + pos;
    pos += kHeads * 4;
    auto& offsets = offsets_[n];
    offsets.reserve(kHeads + 1);
    const size_t width = 2 * (n - 1) + 1;
    for (size_t h = 0; h < kHeads; ++h) {
      const auto* p = counts + h * 4;
      uint32_t count = p[0] | (p[1] << 8) | (p[2] << 16) | (uint32_t{p[3]} << 24);
      if (count > (size - pos) / width) return false;
      offsets.push_back(static_cast<uint32_t>(pos));
      for (uint32_t i = 0; i < count; ++i, pos += width) {
        if (!src[pos + width - 1]) return false;
        for (size_t j = 0; j < width - 1; j += 2) {
          const int cp = (src[pos + j] << 8) | src[pos + j + 1];
          if (cp >= kFirst && cp < kLimit) continue;
          if (cp != '$' || j + 3 != width) return false;
        }
        if (i && std::memcmp(src + pos - width, src + pos, width - 1) >= 0)
          return false;
      }
      any |= count != 0;
    }
    offsets.push_back(static_cast<uint32_t>(pos));
  }
  if (!any || pos != size) return false;
  data_.assign(src, src + size);
  return true;
}

int Grammar::Lookup(const unsigned char* key, int length) const {
  const int head = (key[0] << 8 | key[1]) - kFirst;
  const auto& index = offsets_[length];
  const size_t width = 2 * (length - 1) + 1;
  const auto* row = data_.data() + index[head];
  size_t count = (index[head + 1] - index[head]) / width;
  while (count) {
    const size_t mid = count / 2;
    const auto* current = row + mid * width;
    int order = std::memcmp(current, key + 2, width - 1);
    if (!order) return current[width - 1];
    if (order < 0) {
      row = current + width;
      count -= mid + 1;
    } else {
      count = mid;
    }
  }
  return 0;
}

double Grammar::Score(std::string_view previous, std::string_view last,
                      std::string_view word, bool rear) const {
  if (empty() || last.empty() || word.empty()) return 0;
  constexpr int side = kMaxLength - 1;
  unsigned char buffer[2 * (side * 2 + 1)];
  auto* middle = buffer + 2 * side;
  int left = 0, right = 0;
  for (auto part : {last, previous}) {
    while (left < side && part.size() >= 3 &&
           Encode(part.data() + part.size() - 3, middle - 2 * (left + 1))) {
      part.remove_suffix(3);
      ++left;
    }
    if (!part.empty()) break;
  }
  while (right < side && word.size() >= 3 &&
         Encode(word.data(), middle + 2 * right)) {
    word.remove_prefix(3);
    ++right;
  }
  int best = 0;
  for (int i = 1; i <= left; ++i) {
    for (int j = 1; j <= right && i + j <= kMaxLength; ++j) {
      best = std::max(best, Lookup(middle - 2 * i, i + j));
    }
  }
  if (rear && right && word.empty()) {
    middle[2 * right] = 0;
    middle[2 * right + 1] = '$';
    best = std::max(best, Lookup(middle, right + 1));
  }
  return static_cast<double>(best) / kScale;
}

}  // namespace naive_pinyin
