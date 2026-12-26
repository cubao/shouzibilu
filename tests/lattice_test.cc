#include "../naive_pinyin/src/config.h"
#include "../naive_pinyin/src/engine.h"
#include "../naive_pinyin/src/matcher.h"
#include "../naive_pinyin/src/grammar.h"

#include <naive_pinyin/c_api.h>

#include <cstring>
#include <string>
#include <vector>

#include "grammar_fixture.h"
#include "test_framework.h"

using grammar_test::BuildGrammar;
using naive_pinyin::Config;
using naive_pinyin::Dict;
using naive_pinyin::EngineImpl;
using naive_pinyin::LatticeOptions;
using naive_pinyin::MatchCandidate;
using naive_pinyin::Matcher;
using naive_pinyin::Grammar;
using naive_pinyin::UserFreq;

namespace {

Dict& GetDict() {
  static Dict dict = [] {
    const char* text = R"(
ni	你:920,尼:800
hao	好:880,号:850
shi	世:900,是:950,十:880
jie	界:870,节:860
ren	人:950
ni hao	你好:758
hao shi	好事:700
ni hao shi jie	你好世界:782
shi jie	世界:782,使节:566
)";
    Dict d;
    d.Load(text, std::strlen(text));
    return d;
  }();
  return dict;
}

Dict& GetNoExactDict() {
  static Dict dict = [] {
    const char* text = R"(
shi	世:900,是:950,十:880
jie	界:870,节:860
)";
    Dict d;
    d.Load(text, std::strlen(text));
    return d;
  }();
  return dict;
}

std::vector<MatchCandidate> MatchLm(
    Dict& dict, const std::string& input, const std::string& data,
    const LatticeOptions* opts = nullptr, UserFreq* user_freq = nullptr) {
  Grammar grammar;
  ASSERT(grammar.Load(data.data(), data.size()));
  const LatticeOptions options = opts ? *opts : LatticeOptions{};
  Matcher matcher(dict, {}, 10, 1100, nullptr, user_freq);
  matcher.SetLm(&grammar, &options);
  return matcher.Match(input);
}

std::vector<std::string> Texts(const std::vector<MatchCandidate>& cands) {
  std::vector<std::string> out;
  for (const auto& c : cands) out.push_back(c.text);
  return out;
}

bool Contains(const std::vector<MatchCandidate>& cands,
              const std::string& text) {
  for (const auto& c : cands) {
    if (c.text == text) return true;
  }
  return false;
}

}  // namespace

TEST(lattice, exact_dict_rows_lead) {
  // 全键精确行（世界/使节）领先；词格整句（如 你好世界 不覆盖此输入）
  // 不得插到它们前面（msime merge.rs 语义）。
  const std::string grammar = BuildGrammar({{u"世界", 8}});
  auto cands = MatchLm(GetDict(), "shijie", grammar);
  ASSERT(!cands.empty());
  ASSERT_EQ(cands[0].text, "世界");
  ASSERT_EQ(Texts(cands)[1], "使节");
  ASSERT_EQ(cands[0].consumed, 6);
}

TEST(lattice, native_and_wasm_keep_the_same_tied_paths) {
  // 三条路径的末两段分数之和同为 1185。ARM 融合乘加会让第三条
  // 高出约 3.6e-15，改变第 4 个候选对应的数字键。
  Dict dict;
  std::string data =
      "tang pan\t汤盘:240\nkang\t康:619,抗:618,扛:551\nshe\t设:634,社:567,摄:566\n";
  ASSERT(dict.Load(data.data(), data.size()));
  auto lm = BuildGrammar({{u"无关", 8}});
  auto cands = MatchLm(dict, "tangpankangshe", lm);
  ASSERT(cands.size() >= 6);
  ASSERT_EQ(cands[3].text, "汤盘康摄");
  ASSERT_EQ(cands[4].text, "汤盘抗社");
  ASSERT_EQ(cands[5].text, "汤盘扛设");
  ASSERT_EQ(cands[3].score, cands[5].score);
}

TEST(lattice, equal_quantized_scores_preserve_source_order) {
  Dict dict;
  std::vector<std::string> expected;
  for (int i = 0; i < 64; ++i) {
    std::string word = "字" + std::to_string(i);
    dict.AddEntry("zi", word, 400);
    if (i < 10) expected.push_back(word);
  }
  ASSERT_EQ(Texts(Matcher(dict, {}, 10, 1100).Match("zi")), expected);
  ASSERT_EQ(Texts(MatchLm(dict, "zi", BuildGrammar())), expected);
}

TEST(lattice, grammar_flips_ranking_without_exact_rows) {
  // 无精确行时词格决定顺序：无 LM 的贪心链是 是(950)+界；
  // 搭配「世界」的加分 让 世+界 链翻到第一。
  Dict& dict = GetNoExactDict();
  auto plain = MatchLm(dict, "shijie", BuildGrammar());
  ASSERT_EQ(plain[0].text, "是界");
  auto with_lm = MatchLm(dict, "shijie", BuildGrammar({{u"世界", 8}}));
  ASSERT_EQ(with_lm[0].text, "世界");
}

TEST(lattice, sentence_path_beats_greedy_chain) {
  // 精确行（4 音节词 你好世界）领先，consumed 覆盖全部输入。
  const std::string grammar =
      BuildGrammar({{u"你好世界", 8}});
  auto cands = MatchLm(GetDict(), "nihaoshijie", grammar);
  ASSERT(!cands.empty());
  ASSERT_EQ(cands[0].text, "你好世界");
  ASSERT_EQ(cands[0].consumed, 11);
  ASSERT_EQ(cands[0].segments.size(), 1u);  // 精确行是单个词条
}

TEST(lattice, grammar_promotes_collocation_sentence) {
  // 无精确行的 3 音节输入：唯一首词边 好事(700)，词格整句 好事+界
  // （「好事界」的搭配加分）应成为首选 —— 无 LM 时此输入出不了这条多词路径
  // 之外的词典词，词格让「词 + 单字」的衔接成为候选。
  Dict dict;
  const char* text = "shi\t世:900,是:950\njie\t界:870,节:860\n";
  ASSERT(dict.Load(text, std::strlen(text)));
  dict.AddEntry("hao shi", "好事", 700);
  const std::string grammar = BuildGrammar({{u"好事界", 8}});
  auto cands = MatchLm(dict, "haoshijie", grammar);
  ASSERT(!cands.empty());
  ASSERT_EQ(cands[0].text, "好事界");
}

TEST(lattice, two_word_history_can_change_the_last_character) {
  Dict& dict = GetNoExactDict();
  auto plain = MatchLm(dict, "shijiejie", BuildGrammar());
  ASSERT_EQ(plain[0].text, "是界界");
  auto contextual = MatchLm(dict, "shijiejie", BuildGrammar({{u"世界节", 8}}));
  ASSERT_EQ(contextual[0].text, "世界节");
  ASSERT_EQ(contextual[0].segments.size(), 3u);
}

TEST(lattice, equal_length_segmentations_compete_by_score) {
  Dict dict;
  dict.AddEntry("gai", "改", 800);
  dict.AddEntry("fan gan", "反感", 500);
  dict.AddEntry("fang an", "方案", 600);
  auto plain = MatchLm(dict, "gaifangan", BuildGrammar());
  ASSERT_EQ(plain[0].text, "改方案");
  ASSERT(Contains(plain, "改反感"));
  auto forced = MatchLm(dict, "gaifan'gan", BuildGrammar());
  ASSERT_EQ(forced[0].text, "改反感");
}

TEST(lattice, long_ambiguous_input_uses_dictionary_paths) {
  // ke|neng 和 ken|eng 相同长度，ke|ne|ng 中的 ng 只能和后面的词组成词条。
  // 9 处独立歧义已有 512 种等长切分，按枚举顺序截断会丢掉最佳路径。
  Dict dict;
  dict.AddEntry("ke neng", "可能", 720);
  dict.AddEntry("ken", "肯", 600);
  dict.AddEntry("eng", "嗯", 730);
  dict.AddEntry("ke", "可", 690);
  dict.AddEntry("ne", "呢", 870);
  dict.AddEntry("ng hao de", "嗯好的", 342);
  std::string raw, expected;
  for (int i = 0; i < 9; ++i) {
    raw += "keneng";
    expected += "可能";
  }
  auto paths = MatchLm(dict, raw + "nghaodex", BuildGrammar());
  ASSERT(!paths.empty());
  ASSERT_EQ(paths.front().text, expected + "嗯好的");
  ASSERT_EQ(paths.front().consumed, static_cast<int>(raw.size()) + 7);
  ASSERT_EQ(paths.front().segments.size(), 10u);
  ASSERT_EQ(paths.front().segments.back().first, "ng hao de");
}

TEST(lattice, apostrophes_never_duplicate_a_path_or_erase_history) {
  const auto lm = BuildGrammar({{u"世界", 8}});
  LatticeOptions opts;
  opts.beam = 2;
  auto plain = MatchLm(GetNoExactDict(), "shijie", lm, &opts);
  auto split = MatchLm(GetNoExactDict(), "shi'''jie", lm, &opts);
  ASSERT_EQ(Texts(plain), Texts(split));
  ASSERT_EQ(split.front().text, "世界");
  ASSERT_EQ(split.front().consumed, 9);
  ASSERT_EQ(split.front().score, plain.front().score);
  ASSERT(MatchLm(GetNoExactDict(), "'''", lm).empty());
}

TEST(lattice, partial_consumption_on_garbage_tail) {
  const std::string grammar = BuildGrammar({{u"世界", 8}});
  auto cands = MatchLm(GetDict(), "shijiex", grammar);
  ASSERT(!cands.empty());
  ASSERT_EQ(cands[0].text, "世界");
  ASSERT_EQ(cands[0].consumed, 6);
}

TEST(lattice, apostrophe_forces_boundary) {
  const std::string grammar = BuildGrammar({{u"世界", 8}});
  auto cands = MatchLm(GetDict(), "shi'jie", grammar);
  ASSERT(!cands.empty());
  ASSERT_EQ(cands[0].text, "世界");
  ASSERT_EQ(cands[0].consumed, 7);  // raw 长度含 apostrophe
}

TEST(lattice, user_boost_lifts_exact_row) {
  // 精确行按有效分（静态 + boost）排序：使节(566+350) 翻到 世界(782) 前。
  UserFreq user_freq;
  user_freq.Commit("shi jie", "使节");
  user_freq.Commit("shi jie", "使节");
  const std::string grammar = BuildGrammar({{u"世界", 8}});
  auto cands = MatchLm(GetDict(), "shijie", grammar, nullptr, &user_freq);
  ASSERT_EQ(cands[0].text, "使节");
}

TEST(lattice, disabled_model_uses_unigram) {
  LatticeOptions opts;
  opts.enabled = false;
  const std::string grammar = BuildGrammar({{u"世界", 8}});
  auto cands = MatchLm(GetDict(), "shijie", grammar, &opts);
  // unigram DP：世界(782) 仍第一，但顺序完全由 score 域决定，
  // 且词格专属的列不出现 —— 与未加载 LM 一致。
  ASSERT_EQ(cands[0].text, "世界");
}

TEST(lattice, respects_max_candidates) {
  Grammar grammar;
  const std::string data = BuildGrammar({{u"世界", 8}});
  ASSERT(grammar.Load(data.data(), data.size()));
  LatticeOptions options;  // nbest=6
  Matcher matcher(GetDict(), {}, 2, 1100);
  matcher.SetLm(&grammar, &options);
  auto cands = matcher.Match("nihaoshijie");
  ASSERT(cands.size() <= 2u);
}

TEST(lattice, engine_level_query_with_lm) {
  EngineImpl engine(Config::FromJson("{}"));
  const char* dict_text = "shi\t世:900,是:950\njie\t界:870\nshi jie\t世界:782\n";
  ASSERT(engine.LoadDict(dict_text, std::strlen(dict_text)));
  const std::string grammar = BuildGrammar({{u"世界", 8}});
  ASSERT(engine.LoadLm(grammar.data(), grammar.size()));
  // JSON 协议不变：candidates[].{text,consumed,score,segments}。
  const std::string json = engine.Query("shijie");
  ASSERT(json.find("\"世界\"") != std::string::npos);
  ASSERT(json.find("\"segments\"") != std::string::npos);
  ASSERT(json.find("\"consumed\":6") != std::string::npos);
}

TEST(lattice, lattice_options_parse_from_config) {
  Config cfg = Config::FromJson(
      R"({"lattice": {"enabled": true, "beam": 16, "nbest": 4,
                       "grammar_weight": 1.5}})");
  ASSERT(cfg.lattice.enabled);
  ASSERT_EQ(cfg.lattice.beam, 16);
  ASSERT_EQ(cfg.lattice.nbest, 4);
  ASSERT(cfg.lattice.grammar_weight == 1.5);
  Config off = Config::FromJson(R"({"lattice": false})");
  ASSERT(!off.lattice.enabled);
}

TEST(lattice, prefix_consumes_only_its_own_keys) {
  auto paths = MatchLm(GetDict(), "nihao", BuildGrammar({{u"你好", 8}}));
  for (const auto& c : paths) {
    if (c.text == "你") {
      ASSERT_EQ(c.consumed, 2);
      return;
    }
  }
  ASSERT(false);
}

TEST(lattice, exclusion_keeps_direct_rows_and_unigram) {
  Dict dict;
  std::string data = "ni hao\t甲乙:980!,丙丁:700\nma\t吗:820\n";
  ASSERT(dict.Load(data.data(), data.size()));
  auto lm = BuildGrammar({{u"甲乙吗", 8}});
  ASSERT_EQ(MatchLm(dict, "nihao", lm)[0].text, "甲乙");
  auto assembled = MatchLm(dict, "nihaoma", lm);
  ASSERT_EQ(assembled[0].text, "丙丁吗");
  ASSERT(!Contains(assembled, "甲乙吗"));
  ASSERT_EQ(Matcher(dict, {}, 10, 1100).Match("nihaoma")[0].text, "甲乙吗");
}

TEST(lattice, exclusion_does_not_take_a_slot_or_reenter_through_fallback) {
  Dict dict;
  dict.AddEntry("ni hao", "甲乙", 980, true);
  dict.AddEntry("ma", "吗", 820);
  auto lm = BuildGrammar();
  auto prefix = MatchLm(dict, "nihaoma", lm);
  ASSERT_EQ(prefix.size(), 1u);
  ASSERT_EQ(prefix[0].text, "甲乙");
  ASSERT_EQ(prefix[0].consumed, 5);
  dict.AddEntry("ni hao", "你好", 700);
  LatticeOptions opts;
  opts.max_entries_per_edge = 1;
  ASSERT_EQ(MatchLm(dict, "nihaoma", lm, &opts).front().text, "你好吗");
}

TEST(lattice, particle_position_and_unrelated_grammar) {
  Dict dict;
  std::string data = "ba\t吧:850,爸:840\nhao\t好:920\nma\t马:850,吗:800\n";
  ASSERT(dict.Load(data.data(), data.size()));
  auto lm = BuildGrammar();
  ASSERT_EQ(MatchLm(dict, "bahao", lm)[0].text, "吧好");
  LatticeOptions opts;
  opts.opens_sentence = true;
  ASSERT_EQ(MatchLm(dict, "bahao", lm, &opts)[0].text, "爸好");
  ASSERT_EQ(MatchLm(dict, "haoma", lm)[0].text, "好吗");
}

TEST(lattice, invalid_reload_clears_model_through_c_api) {
  void* context = np_create("{}");
  const char* dict = "shi\t世:900,是:950\njie\t界:870,节:860\n";
  ASSERT(np_load_dict(context, dict, std::strlen(dict)));
  const std::string before = np_query(context, "shijie");
  const auto lm = BuildGrammar({{u"世界", 8}});
  ASSERT(np_load_lm(context, lm.data(), lm.size()));
  ASSERT(before != np_query(context, "shijie"));
  ASSERT(!np_load_lm(context, nullptr, 0));
  ASSERT_EQ(before, std::string(np_query(context, "shijie")));
  np_destroy(context);
}
