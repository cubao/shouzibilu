// GPL-3.0. Text positions in the editor count Unicode scalar values.
#pragma once

#include <stdexcept>
#include <string>
#include <string_view>

namespace szvim {
using Text = std::u32string;
using View = std::u32string_view;

inline Text Decode(std::string_view input) {
  Text result;
  for (size_t i = 0; i < input.size();) {
    unsigned char b = input[i++];
    if (b < 128) {
      result.push_back(b);
      continue;
    }
    int more = b < 0xe0 ? 1 : b < 0xf0 ? 2 : 3;
    if (b < 0xc2 || b > 0xf4 || i + more > input.size())
      throw std::invalid_argument("invalid UTF-8");
    char32_t c = b & (0x3f >> more);
    for (int j = 0; j < more; ++j) {
      unsigned char t = input[i++];
      if ((t & 0xc0) != 0x80) throw std::invalid_argument("invalid UTF-8");
      c = (c << 6) | (t & 63);
    }
    if ((more == 2 && c < 0x800) || (more == 3 && c < 0x10000) || (c >= 0xd800 && c <= 0xdfff) ||
        c > 0x10ffff)
      throw std::invalid_argument("invalid UTF-8");
    result.push_back(c);
  }
  return result;
}

inline std::string Encode(View text) {
  std::string out;
  for (char32_t c : text) {
    if (c < 128) {
      out += static_cast<char>(c);
      continue;
    }
    if (c < 0x800) {
      out += static_cast<char>(0xc0 | (c >> 6));
    } else {
      if (c < 0x10000) {
        out += static_cast<char>(0xe0 | (c >> 12));
      } else {
        out += static_cast<char>(0xf0 | (c >> 18));
        out += static_cast<char>(0x80 | ((c >> 12) & 63));
      }
      out += static_cast<char>(0x80 | ((c >> 6) & 63));
    }
    out += static_cast<char>(0x80 | (c & 63));
  }
  return out;
}
}  // namespace szvim
