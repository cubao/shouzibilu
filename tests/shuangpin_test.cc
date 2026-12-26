#include <cstring>
#include <fstream>
#include <naive_pinyin/c_api.h>

#include "engine.h"
#include "shuangpin.h"
#include <unordered_map>

#include "json_test.h"

#include "../naive_pinyin/src/matcher.h"
#include "../naive_pinyin/src/syllable.h"
#include "test_framework.h"

using naive_pinyin::Dict;
using naive_pinyin::Matcher;
using naive_pinyin::SegmentShuangpin;
using naive_pinyin::Segmentation;

namespace {

// 测试用小码表（自然码子集）:
//   ni->ni  hk->hao  ui->shi  jx->jie  xi->xi  an->an  xm->xian
const std::unordered_map<std::string, std::string> kMap = {
    {"ni", "ni"}, {"hk", "hao"}, {"ui", "shi"}, {"jx", "jie"},
    {"xi", "xi"}, {"an", "an"}, {"xm", "xian"},
};

const char* kTestDict = R"(
ni	你:920,尼:800
hao	好:880,号:850
ni hao	你好:758
shi	世:900,是:950
jie	界:870,节:860
shi jie	世界:782
xian	先:900
xi	西:880
an	安:870
xi an	西安:700
)";

Dict& GetDict() {
  static Dict dict = [] {
    Dict d;
    d.Load(kTestDict, std::strlen(kTestDict));
    return d;
  }();
  return dict;
}

std::vector<std::string> SyllablesAt(const Segmentation& seg, int pos) {
  std::vector<std::string> out;
  for (const auto& e : seg.edges_from[pos]) out.push_back(e.syllable);
  return out;
}

}  // namespace

TEST(shuangpin, segment_two_letter_codes) {
  Segmentation seg = SegmentShuangpin("nihk", kMap);
  ASSERT_EQ(seg.length, 4);
  ASSERT_EQ(SyllablesAt(seg, 0).size(), 1u);
  ASSERT_EQ(SyllablesAt(seg, 0)[0], "ni");
  ASSERT_EQ(SyllablesAt(seg, 2).size(), 1u);
  ASSERT_EQ(SyllablesAt(seg, 2)[0], "hao");
}

TEST(shuangpin, segment_apostrophe_and_dead_ends) {
  // apostrophe 分隔
  Segmentation seg = SegmentShuangpin("ni'hk", kMap);
  ASSERT(seg.boundary[2]);
  ASSERT_EQ(SyllablesAt(seg, 0)[0], "ni");
  ASSERT_EQ(SyllablesAt(seg, 3)[0], "hao");

  // 奇数长度段: 末尾字母死路
  Segmentation odd = SegmentShuangpin("nih", kMap);
  ASSERT_EQ(SyllablesAt(odd, 0).size(), 1u);
  ASSERT(SyllablesAt(odd, 2).empty());

  // 未命中码表: 无边
  Segmentation bad = SegmentShuangpin("nizz", kMap);
  ASSERT_EQ(SyllablesAt(bad, 0).size(), 1u);
  ASSERT(SyllablesAt(bad, 2).empty());
}

TEST(shuangpin, match_word_and_sentence) {
  Matcher matcher(GetDict(), {}, 10, 1100, &kMap);

  auto word = matcher.Match("nihk");
  ASSERT(!word.empty());
  ASSERT_EQ(word[0].text, "你好");
  ASSERT_EQ(word[0].consumed, 4);

  auto sent = matcher.Match("nihkuijx");
  ASSERT(!sent.empty());
  ASSERT_EQ(sent[0].text, "你好世界");
  ASSERT_EQ(sent[0].consumed, 8);
}

TEST(shuangpin, match_with_apostrophe) {
  Matcher matcher(GetDict(), {}, 10, 1100, &kMap);
  auto cands = matcher.Match("ni'hk");
  ASSERT(!cands.empty());
  ASSERT_EQ(cands[0].text, "你好");
  ASSERT_EQ(cands[0].consumed, 5);
}

TEST(shuangpin, fuzzy_still_applies) {
  // 双拼转出的音节照样走模糊音: ui->shi, 模糊 s/sh 后也能匹配 si 系
  Matcher matcher(GetDict(), {{"s", "sh"}}, 10, 1100, &kMap);
  auto cands = matcher.Match("ui");
  ASSERT(!cands.empty());
  // "ui" 码 -> shi 音节; 候选应含 世/是
  bool found = false;
  for (const auto& c : cands) found |= (c.text == "世") || (c.text == "是");
  ASSERT(found);
}

TEST(shuangpin, builtin_profiles_and_legacy_table) {
  using naive_pinyin::ShuangpinMap;
  using test_json::Json;
  auto schemes = Json::Parse(np_shuangpin_schemes());
  ASSERT_EQ(schemes.size(), 9u);
  for (size_t i = 0; i < schemes.size(); ++i) {
    const auto& source = naive_pinyin::ShuangpinSchemes().at(i);
    ASSERT_EQ(schemes[i]["name"], source.name);
    for (const auto& [initial, key] : source.initials)
      ASSERT_EQ(schemes[i]["initials"][std::string(1, key)], initial);
    for (const auto& [final, key] : source.finals) {
      bool found = false;
      for (const auto& hint : schemes[i]["finals"][std::string(1, key)])
        if (hint == final) found = true;
      ASSERT(found);
    }
  }
  struct Example {
    const char *name, *hello, *jing, *zhong, *ang;
  };
  for (const Example& example : {
           Example{"ziranma", "nihkuijx", "jy", "vs", "ah"},
           Example{"xiaohe", "nihcuijp", "jk", "vs", "ah"},
           Example{"microsoft", "nihkuijx", "j;", "vs", "oh"},
           Example{"sogou", "nihkuijx", "j;", "vs", "oh"},
           Example{"smartabc", "nihkvijx", "jy", "as", "oh"},
           Example{"jiajia", "nihdiijm", "jq", "vy", "ag"},
           Example{"ziguang", "nihqiijd", "j;", "uh", "os"},
           Example{"guobiao", "nihcuijt", "jj", "vs", "ag"},
           Example{"shoudao", "nihdeijr", "jg", "vh", "ay"},
       }) {
    auto map = ShuangpinMap(example.name);
    ASSERT(map.size() >= 410u);
    ASSERT_EQ(map.at(example.jing), "jing");
    ASSERT_EQ(map.at(example.zhong), "zhong");
    ASSERT_EQ(map.at(example.ang), "ang");
    for (const auto& [code, py] : map) {
      ASSERT_EQ(code.size(), 2u);
      ASSERT(naive_pinyin::IsSyllable(py));
    }
    auto cfg = std::string("{\"shuangpin\":\"") + example.name + "\"}";
    naive_pinyin::EngineImpl e(naive_pinyin::Config::FromJson(cfg));
    ASSERT(e.LoadDict(kTestDict, std::strlen(kTestDict)));
    auto top = e.Lookup(example.hello).front();
    ASSERT_EQ(top.text, "你好世界");
    ASSERT_EQ(top.consumed, 8);
  }
  ASSERT(ShuangpinMap("full").empty());
  ASSERT(ShuangpinMap("微软") == ShuangpinMap("weiruan"));
  ASSERT(ShuangpinMap("smart-abc") == ShuangpinMap("ABC"));
  ASSERT(ShuangpinMap("小鹤") == ShuangpinMap("XiaoHe"));
  ASSERT_EQ(ShuangpinMap("microsoft").at("lv"), "lve");
  ASSERT_EQ(ShuangpinMap("ziranma").at("np"), "nun");
  ASSERT_EQ(ShuangpinMap("ziranma").at("ng"), "neng");
  ASSERT_EQ(ShuangpinMap("shoudao").at("dk"), "dia");
  std::ifstream input("wasm/ziranma.json");
  ASSERT(input.good());
  const auto expected = Json::Parse(input).at("shuangpin").at("map");
  const auto actual = ShuangpinMap("ziranma");
  ASSERT_EQ(expected.size(), actual.size());
  for (const auto& [code, syllable] : actual) ASSERT_EQ(expected[code], syllable);
  ASSERT(np_create(R"({"shuangpin":"invalid"})") == nullptr);
}

TEST(shuangpin, semicolon_only_for_a_valid_second_key) {
  using test_json::Json;
  naive_pinyin::EngineImpl microsoft(naive_pinyin::Config::FromJson(R"({"shuangpin":"ms"})"));
  const std::string data = "jing\t京:830\nbei jing\t北京:910\n";
  ASSERT(microsoft.LoadDict(data.data(), data.size()));
  ASSERT(microsoft.CanTypeSemicolon("bzj", 3));
  ASSERT(!microsoft.CanTypeSemicolon("bz", 2));
  ASSERT(!microsoft.CanTypeSemicolon("", 0));
  auto r = Json::Parse(microsoft.Query("bzj;"));
  ASSERT_EQ(r["candidates"][0]["text"], "北京");
  ASSERT_EQ(Json::Parse(microsoft.Segment("bz'j;"))["path"].back(), 5);
  for (auto bad : {";", "a;", "j;;", "jj;", "j';", "bz;j"}) {
    ASSERT(Json::Parse(microsoft.Query(bad)).contains("error"));
    ASSERT(Json::Parse(microsoft.Segment(bad)).contains("error"));
  }
  naive_pinyin::EngineImpl full(naive_pinyin::Config{});
  ASSERT(Json::Parse(full.Query("j;")).contains("error"));
}
