#include "../naive_pinyin/src/grammar.h"

#include <fstream>
#include <iterator>
#include <string>

#include "grammar_fixture.h"
#include "test_framework.h"

using grammar_test::BuildGrammar;
using naive_pinyin::Grammar;

TEST(grammar, strongest_cross_boundary_match) {
  const std::string data = BuildGrammar({
      {u"大海", 2}, {u"海洋", 3}, {u"大海洋", 5}, {u"海上", 4},
      {u"海边", 6}, {u"热爱大海洋馆", 9}, {u"海洋馆$", 7}});
  Grammar model;
  ASSERT(model.Load(data.data(), data.size()));
  ASSERT_EQ(model.Score("", "海", "洋", false), 3);
  ASSERT_EQ(model.Score("", "海", "上", false), 4);
  ASSERT_EQ(model.Score("", "海", "边", false), 6);
  ASSERT_EQ(model.Score("", "海", "外", false), 0);
  ASSERT_EQ(model.Score("", "洋", "海", false), 0);
  ASSERT_EQ(model.Score("", "大", "海洋馆", false), 5);
  ASSERT_EQ(model.Score("", "大", "海洋馆", true), 7);
  ASSERT_EQ(model.Score("热爱", "大", "海洋馆", true), 9);
  ASSERT_EQ(model.Score("", "大海洋", "馆", false), 0);
  ASSERT_EQ(model.Score("", "", "海洋馆", true), 0);
}

TEST(grammar, utf8_boundaries_and_long_words) {
  const std::string data = BuildGrammar({{u"一二", 2}, {u"一二三", 4},
                                         {u"一二三四五六", 7}, {u"六七", 1}});
  Grammar model;
  ASSERT(model.Load(data.data(), data.size()));
  ASSERT_EQ(model.Score("𠀀", "一", "二三", false), 4);
  ASSERT_EQ(model.Score("一", "𠀀", "二", false), 0);
  ASSERT_EQ(model.Score("", "一", "二A三", false), 2);
  ASSERT_EQ(model.Score("", "一", "二𠀀三", false), 2);
  ASSERT_EQ(model.Score("", "一", "二三四五六七", true), 7);
  ASSERT_EQ(model.Score("", "零一二三四五", "六七", false), 7);
  ASSERT_EQ(model.Score("", "一", "", false), 0);
}

TEST(grammar, malformed_data_clears_old_model) {
  Grammar model;
  const std::string valid = BuildGrammar({{u"人们", 3}, {u"人民", 5}});
  auto rejects = [&](std::string bad) {
    ASSERT(model.Load(valid.data(), valid.size()));
    ASSERT(!model.Load(bad.data(), bad.size()));
    ASSERT(model.empty());
    ASSERT_EQ(model.Score("", "人", "民", false), 0);
  };
  rejects("");
  rejects(valid.substr(0, valid.size() - 1));
  rejects(valid + "x");
  rejects(BuildGrammar({}));
  rejects(BuildGrammar({{u"你好", 0}}));
  rejects(BuildGrammar({{u"你A", 2}}));
  rejects(BuildGrammar({{u"你$好", 2}}));
  rejects(BuildGrammar({{u"你好", 1}, {u"你好", 2}}));
  std::string bad = valid;
  bad[6] = '2';
  rejects(bad);
  bad = valid;
  bad.replace(8, 4, 4, '\xff');
  rejects(bad);
  bad = valid;
  const auto rows = 8 + 0x6000 * 4;
  std::swap(bad[rows], bad[rows + 3]);
  rejects(bad);
}

TEST(grammar, bundled_wanxiang_table) {
  std::ifstream input("data/wanxiang.gram.bin", std::ios::binary);
  ASSERT(input.good());
  std::string data((std::istreambuf_iterator<char>(input)), {});
  Grammar model;
  ASSERT(model.Load(data.data(), data.size()));
  ASSERT(model.Score("", "海", "上", false) > 0);
  ASSERT(model.Score("我", "喜欢", "这", false) > 0);
}
