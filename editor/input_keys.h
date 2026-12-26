// GPL-3.0. Logical keys after keyboard layout translation, shared with macOS.
#pragma once

#include <algorithm>
#include <string_view>

namespace szvim {

inline constexpr char kDefaultPagingKeys[] = ",.[]";

// Reserve letters, digits, syllable separators and the semicolon used by
// several double-pinyin schemes.
inline bool PagingSymbol(char32_t ch) {
  constexpr std::string_view symbols = R"(!"#$%&()*+,-./:<=>?@[\]^_`{|}~)";
  return ch < 128 && symbols.find(static_cast<char>(ch)) != symbols.npos;
}

inline bool ValidPagingKeys(std::string_view keys) {
  if (keys == "none" || keys == "pg") return true;
  if (keys.empty() || keys.size() % 2) return false;
  for (size_t i = 0; i < keys.size(); ++i) {
    if (!PagingSymbol(keys[i]) || keys.find(keys[i]) != i) return false;
  }
  return true;
}

// Each pair is previous/next. On a multi-row panel the traditional comma
// and period pair moves one row. Custom pairs always move symmetrically.
inline int PagingDelta(std::string_view keys, char32_t ch, int rows_per_page = 1) {
  if (!PagingSymbol(ch)) return 0;
  auto index = keys.find(static_cast<char>(ch));
  if (index == keys.npos) return 0;
  auto pair = keys.substr(index - index % 2, 2);
  int step = pair == ",." || pair == ".," ? 1 : rows_per_page;
  return index % 2 ? step : -step;
}

// An unbound hyphen turns the whole preedit into a literal word. Uppercase
// letters and digits then belong to the word too (e.g. utf-8, x-API).
inline bool ExtendsLiteralWord(char32_t ch, bool literal) {
  return ch == '-' || (literal && ((ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9')));
}

inline bool IsLiteralWord(std::string_view raw) {
  // Moving the caret and deleting the hyphen can leave e.g. "utf8".
  return std::any_of(raw.begin(), raw.end(), [](char ch) { return ExtendsLiteralWord(ch, true); });
}

}  // namespace szvim
