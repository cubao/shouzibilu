// 手自笔录 · GPL-3.0. Key assignments adapted from metasequoiaime/msime
// crates/engine/src/shuangpin/profile.rs, revision 48939e0bf2341ceb47064ec1306c98088ca91ad8.
// https://github.com/metasequoiaime/msime (GPL-3.0). The decoder below builds
// codes from this engine's syllable inventory and preserves its Ziranma aliases.
#include "shuangpin.h"

#include <algorithm>
#include <stdexcept>

#include "syllable.h"

namespace naive_pinyin {
const std::vector<ShuangpinScheme>& ShuangpinSchemes() {
  // scheme name, label, initials, zero-initial syllables and finals
  static const std::vector<ShuangpinScheme> schemes{
      {
          "ziranma",
          "自然码",
          {{"sh", 'u'}, {"ch", 'i'}, {"zh", 'v'}},
          {{"a", "aa"},
           {"ai", "ai"},
           {"an", "an"},
           {"ao", "ao"},
           {"ang", "ah"},
           {"e", "ee"},
           {"ei", "ei"},
           {"en", "en"},
           {"eng", "eg"},
           {"er", "er"},
           {"o", "oo"},
           {"ou", "ou"}},
          {{"iu", 'q'},   {"ia", 'w'},  {"ua", 'w'},  {"e", 'e'},    {"uan", 'r'}, {"ue", 't'},
           {"ve", 't'},   {"ing", 'y'}, {"uai", 'y'}, {"u", 'u'},    {"i", 'i'},   {"o", 'o'},
           {"uo", 'o'},   {"un", 'p'},  {"a", 'a'},   {"iong", 's'}, {"ong", 's'}, {"iang", 'd'},
           {"uang", 'd'}, {"en", 'f'},  {"eng", 'g'}, {"ang", 'h'},  {"an", 'j'},  {"ao", 'k'},
           {"ai", 'l'},   {"ei", 'z'},  {"ie", 'x'},  {"iao", 'c'},  {"ui", 'v'},  {"v", 'v'},
           {"ou", 'b'},   {"in", 'n'},  {"ian", 'm'}},
      },
      {
          "xiaohe",
          "小鹤",
          {{"sh", 'u'}, {"ch", 'i'}, {"zh", 'v'}},
          {{"a", "aa"},
           {"ai", "ai"},
           {"an", "an"},
           {"ao", "ao"},
           {"ang", "ah"},
           {"e", "ee"},
           {"ei", "ei"},
           {"en", "en"},
           {"eng", "eg"},
           {"er", "er"},
           {"o", "oo"},
           {"ou", "ou"}},
          {{"iu", 'q'},  {"ei", 'w'},  {"e", 'e'},    {"uan", 'r'}, {"ue", 't'},   {"ve", 't'},
           {"un", 'y'},  {"u", 'u'},   {"i", 'i'},    {"uo", 'o'},  {"o", 'o'},    {"ie", 'p'},
           {"a", 'a'},   {"ong", 's'}, {"iong", 's'}, {"ai", 'd'},  {"en", 'f'},   {"eng", 'g'},
           {"ang", 'h'}, {"an", 'j'},  {"uai", 'k'},  {"ing", 'k'}, {"uang", 'l'}, {"iang", 'l'},
           {"ou", 'z'},  {"ua", 'x'},  {"ia", 'x'},   {"ao", 'c'},  {"ui", 'v'},   {"v", 'v'},
           {"in", 'b'},  {"iao", 'n'}, {"ian", 'm'}},
      },
      {
          "microsoft",
          "微软",
          {{"sh", 'u'}, {"ch", 'i'}, {"zh", 'v'}},
          {{"a", "oa"},
           {"ai", "ol"},
           {"an", "oj"},
           {"ang", "oh"},
           {"ao", "ok"},
           {"e", "oe"},
           {"ei", "oz"},
           {"en", "of"},
           {"eng", "og"},
           {"er", "or"},
           {"o", "oo"},
           {"ou", "ob"}},
          {{"iu", 'q'},   {"ia", 'w'},  {"ua", 'w'},  {"e", 'e'},    {"uan", 'r'}, {"ue", 't'},
           {"ve", 'v'},   {"uai", 'y'}, {"v", 'y'},   {"u", 'u'},    {"i", 'i'},   {"o", 'o'},
           {"uo", 'o'},   {"un", 'p'},  {"a", 'a'},   {"iong", 's'}, {"ong", 's'}, {"iang", 'd'},
           {"uang", 'd'}, {"en", 'f'},  {"eng", 'g'}, {"ang", 'h'},  {"an", 'j'},  {"ao", 'k'},
           {"ai", 'l'},   {"ing", ';'}, {"ei", 'z'},  {"ie", 'x'},   {"iao", 'c'}, {"ui", 'v'},
           {"ou", 'b'},   {"in", 'n'},  {"ian", 'm'}},
      },
      {
          "sogou",
          "搜狗",
          {{"sh", 'u'}, {"ch", 'i'}, {"zh", 'v'}},
          {{"a", "oa"},
           {"ai", "ol"},
           {"an", "oj"},
           {"ang", "oh"},
           {"ao", "ok"},
           {"e", "oe"},
           {"ei", "oz"},
           {"en", "of"},
           {"eng", "og"},
           {"er", "or"},
           {"o", "oo"},
           {"ou", "ob"}},
          {{"iu", 'q'},  {"ei", 'z'},  {"e", 'e'},    {"uan", 'r'}, {"ue", 't'},   {"ve", 't'},
           {"un", 'p'},  {"u", 'u'},   {"i", 'i'},    {"uo", 'o'},  {"o", 'o'},    {"ie", 'x'},
           {"a", 'a'},   {"ong", 's'}, {"iong", 's'}, {"ai", 'l'},  {"en", 'f'},   {"eng", 'g'},
           {"ang", 'h'}, {"an", 'j'},  {"uai", 'y'},  {"ing", ';'}, {"uang", 'd'}, {"iang", 'd'},
           {"ou", 'b'},  {"ua", 'w'},  {"ia", 'w'},   {"ao", 'k'},  {"ui", 'v'},   {"v", 'y'},
           {"in", 'n'},  {"iao", 'c'}, {"ian", 'm'}},
      },
      {
          "smartabc",
          "智能 ABC",
          {{"zh", 'a'}, {"ch", 'e'}, {"sh", 'v'}},
          {{"a", "oa"},
           {"ai", "ol"},
           {"an", "oj"},
           {"ang", "oh"},
           {"ao", "ok"},
           {"e", "oe"},
           {"ei", "oq"},
           {"en", "of"},
           {"eng", "og"},
           {"er", "or"},
           {"o", "oo"},
           {"ou", "ob"}},
          {{"a", 'a'},    {"o", 'o'},    {"e", 'e'},   {"i", 'i'},   {"u", 'u'},   {"v", 'v'},
           {"ai", 'l'},   {"ei", 'q'},   {"ui", 'm'},  {"ao", 'k'},  {"ou", 'b'},  {"iu", 'r'},
           {"ie", 'x'},   {"ve", 'm'},   {"ue", 'm'},  {"an", 'j'},  {"en", 'f'},  {"in", 'c'},
           {"un", 'n'},   {"ang", 'h'},  {"eng", 'g'}, {"ing", 'y'}, {"ong", 's'}, {"ia", 'd'},
           {"ua", 'd'},   {"uo", 'o'},   {"uai", 'c'}, {"ian", 'w'}, {"uan", 'p'}, {"iao", 'z'},
           {"iang", 't'}, {"uang", 't'}, {"iong", 's'}},
      },
      {
          "jiajia",
          "拼音加加",
          {{"sh", 'i'}, {"ch", 'u'}, {"zh", 'v'}},
          {{"a", "aa"},
           {"ai", "as"},
           {"an", "af"},
           {"ang", "ag"},
           {"ao", "ad"},
           {"e", "ee"},
           {"ei", "ew"},
           {"en", "er"},
           {"eng", "et"},
           {"er", "eq"},
           {"o", "oo"},
           {"ou", "op"}},
          {{"iu", 'n'},  {"ei", 'w'},  {"e", 'e'},    {"uan", 'c'}, {"ue", 'x'},   {"ve", 'x'},
           {"un", 'z'},  {"u", 'u'},   {"i", 'i'},    {"uo", 'o'},  {"o", 'o'},    {"ie", 'm'},
           {"a", 'a'},   {"ong", 'y'}, {"iong", 'y'}, {"ai", 's'},  {"en", 'r'},   {"eng", 't'},
           {"ang", 'g'}, {"an", 'f'},  {"uai", 'x'},  {"ing", 'q'}, {"uang", 'h'}, {"iang", 'h'},
           {"ou", 'p'},  {"ua", 'b'},  {"ia", 'b'},   {"ao", 'd'},  {"ui", 'v'},   {"v", 'v'},
           {"in", 'l'},  {"iao", 'k'}, {"ian", 'j'}},
      },
      {
          "ziguang",
          "紫光",
          {{"sh", 'i'}, {"ch", 'a'}, {"zh", 'u'}},
          {{"a", "oa"},
           {"ai", "op"},
           {"an", "or"},
           {"ang", "os"},
           {"ao", "oq"},
           {"e", "oe"},
           {"ei", "ok"},
           {"en", "ow"},
           {"eng", "ot"},
           {"er", "oj"},
           {"o", "oo"},
           {"ou", "oz"}},
          {{"iu", 'j'},  {"ei", 'k'},  {"e", 'e'},    {"uan", 'l'}, {"ue", 'n'},   {"ve", 'n'},
           {"un", 'm'},  {"u", 'u'},   {"i", 'i'},    {"uo", 'o'},  {"o", 'o'},    {"ie", 'd'},
           {"a", 'a'},   {"ong", 'h'}, {"iong", 'h'}, {"ai", 'p'},  {"en", 'w'},   {"eng", 't'},
           {"ang", 's'}, {"an", 'r'},  {"uai", 'y'},  {"ing", ';'}, {"uang", 'g'}, {"iang", 'g'},
           {"ou", 'z'},  {"ua", 'x'},  {"ia", 'x'},   {"ao", 'q'},  {"ui", 'n'},   {"v", 'v'},
           {"in", 'y'},  {"iao", 'b'}, {"ian", 'f'}},
      },
      {
          "guobiao",
          "国标",
          {{"sh", 'u'}, {"ch", 'i'}, {"zh", 'v'}},
          {{"a", "aa"},
           {"ai", "ak"},
           {"an", "af"},
           {"ang", "ag"},
           {"ao", "ac"},
           {"e", "ae"},
           {"ei", "ab"},
           {"en", "ar"},
           {"eng", "ah"},
           {"er", "al"},
           {"o", "ao"},
           {"ou", "ap"}},
          {{"iu", 'y'},  {"ei", 'b'},  {"e", 'e'},    {"uan", 'w'}, {"ue", 'x'},   {"ve", 'x'},
           {"un", 'z'},  {"u", 'u'},   {"i", 'i'},    {"uo", 'o'},  {"o", 'o'},    {"ie", 't'},
           {"a", 'a'},   {"ong", 's'}, {"iong", 's'}, {"ai", 'k'},  {"en", 'r'},   {"eng", 'h'},
           {"ang", 'g'}, {"an", 'f'},  {"uai", 'y'},  {"ing", 'j'}, {"uang", 'n'}, {"iang", 'n'},
           {"ou", 'p'},  {"ua", 'q'},  {"ia", 'q'},   {"ao", 'c'},  {"ui", 'v'},   {"v", 'v'},
           {"in", 'l'},  {"iao", 'm'}, {"ian", 'd'}},
      },
      {
          "shoudao",
          "首道",
          {{"sh", 'e'}, {"ch", 'i'}, {"zh", 'v'}},
          {{"a", "aa"},
           {"ai", "ai"},
           {"an", "an"},
           {"ao", "ao"},
           {"ang", "ay"},
           {"e", "ue"},
           {"ei", "ui"},
           {"en", "en"},
           {"eng", "uf"},
           {"er", "er"},
           {"o", "oo"},
           {"ou", "ou"}},
          {{"iu", 'q'},   {"ua", 'w'},   {"e", 'e'},    {"ie", 'r'},  {"uan", 't'}, {"ang", 'y'},
           {"u", 'u'},    {"i", 'i'},    {"o", 'o'},    {"uo", 'o'},  {"iao", 'p'}, {"a", 'a'},
           {"ou", 's'},   {"ao", 'd'},   {"eng", 'f'},  {"uai", 'g'}, {"ing", 'g'}, {"ong", 'h'},
           {"iong", 'h'}, {"an", 'j'},   {"en", 'k'},   {"ia", 'k'},  {"ai", 'l'},  {"ue", 'l'},
           {"un", 'z'},   {"iang", 'x'}, {"uang", 'x'}, {"in", 'c'},  {"v", 'v'},   {"ui", 'v'},
           {"ve", 'b'},   {"ian", 'n'},  {"ei", 'm'}},
      },
  };
  return schemes;
}

std::unordered_map<std::string, std::string> ShuangpinMap(std::string name) {
  for (auto& c : name)
    if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
  name.erase(std::remove_if(name.begin(), name.end(),
                            [](char c) { return c == '-' || c == '_' || c == ' '; }),
             name.end());
  if (name == "full" || name == "quanpin" || name == "pinyin" || name == "全拼") return {};
  static const std::map<std::string, std::string> aliases = {
      {"zrm", "ziranma"},      {"xh", "xiaohe"},           {"weiruan", "microsoft"},
      {"ms", "microsoft"},     {"abc", "smartabc"},        {"zhinengabc", "smartabc"},
      {"智能abc", "smartabc"}, {"pinyinjiajia", "jiajia"}, {"加加", "jiajia"},
      {"sougou", "sogou"}};
  if (auto it = aliases.find(name); it != aliases.end()) name = it->second;
  const auto& schemes = ShuangpinSchemes();
  auto it = std::find_if(schemes.begin(), schemes.end(),
                         [&](const auto& s) { return s.name == name || s.label == name; });
  if (it == schemes.end()) throw std::invalid_argument("unknown shuangpin scheme: " + name);
  const auto& scheme = *it;
  std::unordered_map<std::string, std::string> codes;
  for (const auto& syllable : SyllableSet()) {
    // Choose the dictionary spellings deterministically, even with unordered iteration.
    // Wanxiang's interjections hm and ng have no corresponding keyboard finals.
    if (syllable == "hm" || syllable == "ng" || syllable == "lo" ||
        syllable == "lue" || syllable == "nue" ||
        (name == "shoudao" && syllable == "den"))
      continue;
    std::string initial, final;
    SplitSyllable(syllable, &initial, &final);
    if (initial.empty()) {
      codes.emplace(scheme.zero.at(syllable), syllable);
      continue;
    }
    char first = initial.size() == 1 ? initial[0] : scheme.initials.at(initial);
    codes.emplace(std::string{first, scheme.finals.at(final)}, syllable);
  }
  // j/q/x/y + ü is also spelled with u. Do not replace an existing valid code.
  for (char c : std::string("jqxy"))
    codes.emplace(std::string{c, scheme.finals.at("v")}, std::string{c, 'u'});
  if (name == "ziranma") {
    for (auto syl : {"an", "ao", "ai", "en", "ei", "ou"})
      codes.emplace(std::string{syl[0], scheme.finals.at(syl)}, syl);
  }
  return codes;
}
}  // namespace naive_pinyin
