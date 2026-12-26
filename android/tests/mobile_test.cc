// SPDX-License-Identifier: GPL-3.0-only
#include <fstream>
#include <iterator>
#include <string>

#include "editor.h"
#include "mobile_engine.h"
#include "shuangpin.h"
#include "test_framework.h"

namespace {
std::string Read(const char* path) {
  std::ifstream in(path, std::ios::binary);
  ASSERT(in.good());
  return {std::istreambuf_iterator<char>(in), {}};
}

TEST(mobile, lookup_preserves_all_segments_scores_and_prefixes) {
  const auto dict = Read("data/naive_pinyin.dict.txt");
  const auto grammar = Read("data/wanxiang.gram.bin");
  for (const auto& [scheme, hello] : std::vector<std::pair<std::string, std::string>>{
           {"full", "nihaoshijie"}, {"ziranma", "nihkuijx"}, {"xiaohe", "nihcuijp"},
           {"microsoft", "nihkuijx"}, {"sogou", "nihkuijx"}, {"smartabc", "nihkvijx"},
           {"jiajia", "nihdiijm"}, {"ziguang", "nihqiijd"}, {"guobiao", "nihcuijt"},
           {"shoudao", "nihdeijr"}}) {
    naive_pinyin::Config cfg;
    cfg.shuangpin_map = naive_pinyin::ShuangpinMap(scheme);
    cfg.max_candidates = 54;
    naive_pinyin::EngineImpl reference(cfg);
    ASSERT(reference.LoadDict(dict.data(), dict.size()));
    szime::MobileEngine phone(dict, scheme);
    ASSERT(!phone.LoadLm("corrupt", 7));
    ASSERT_EQ(reference.Query(hello), phone.Query(hello));
    ASSERT(phone.LoadLm(grammar.data(), grammar.size()));
    ASSERT(reference.LoadLm(grammar.data(), grammar.size()));
    for (size_t n = 0; n <= hello.size(); ++n) {
      auto prefix = hello.substr(0, n);
      ASSERT_EQ(reference.Query(prefix), phone.Query(prefix));
    }
    ASSERT_EQ(phone.Lookup(hello).at(0).text, "你好世界");
    if (scheme == "full") {
      for (auto* input : {"a", "ai", "an", "zuo", "lvcha", "luewei", "xi'an", "ni''hao",
                          "nihaonihao", "zheshiyigehenhaodejiejuefangan", "jintiandetianqihenhao"})
        ASSERT_EQ(reference.Query(input), phone.Query(input));
    }
    for (const auto& [code, _] : cfg.shuangpin_map)
      if (code[1] == ';') ASSERT_EQ(reference.Query(code), phone.Query(code));
  }
}

TEST(mobile, preedit_does_not_learn_or_keep_selected_prefix) {
  szime::MobileEngine engine("hao\t好:800\nni\t你:820,泥:710\n", "full");
  szvim::Options options;
  options.vim = false;
  options.learn = false;
  options.step_visible_syllables = true;
  options.mappings.clear();
  szvim::Editor editor;
  editor.Configure(options);
  for (auto key : {"n", "i", "h", "a", "o", "ArrowLeft"})
    editor.Key(key, engine);
  ASSERT_EQ(editor.composition().caret, 2u);
  editor.Key("2", engine);
  ASSERT_EQ(editor.composition().raw, "hao");
  editor.Key(" ", engine);
  ASSERT_EQ(szvim::Encode(editor.text()), "泥好");
  ASSERT_EQ(engine.DumpUser(), "[]");
  ASSERT_EQ(editor.commits(), 0u);
}
}  // namespace
