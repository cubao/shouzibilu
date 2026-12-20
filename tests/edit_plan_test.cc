// GPL-3.0. These tests need no AppKit and run on Linux too.
#include "edit_plan.h"

#include <random>

#include "test_framework.h"

namespace {
using namespace szvim;

Text Apply(View source, const EditPlan& plan) {
  auto edits = plan.patches();
  Text text(source);
  size_t end = source.size();
  for (auto i = edits.rbegin(); i != edits.rend(); ++i) {
    auto r = i->original;
    ASSERT(r.start <= r.end && r.end <= end);
    text.replace(r.start, r.end - r.start, plan.replacement(i->edited));
    end = r.start;
  }
  return text;
}

TEST(edit_plan, utf16_crlf_and_empty_lines) {
  EditPlan d(U"甲😀\r\n\r\n字\r\n");
  ASSERT_EQ(d.text(), U"甲😀\n\n字\n");
  ASSERT_EQ(d.offset(2), 3u);
  ASSERT_EQ(d.offset(3), 5u);
  ASSERT(!d.index(2) && !d.index(4));
  ASSERT_EQ(*d.index(7), 4u);
  ASSERT_EQ(d.line(2).start, 0u);
  ASSERT_EQ(d.line(3).start, 3u);
  ASSERT_EQ(d.line(3).end, 3u);
  ASSERT_EQ(d.line(6).start, 6u);
  d.Replace({4, 4}, U"𠀀\n");
  ASSERT_EQ(d.replacement(d.patches().at(0).edited), U"𠀀\r\n");
}

TEST(edit_plan, edits_keep_exact_positions_even_inside_repetitions) {
  EditPlan d(U"甲哈哈哈哈，世界");
  d.Replace({2, 2}, U"哈");
  d.Replace({7, 8}, U"人");
  auto edits = d.patches();
  ASSERT_EQ(edits.size(), 2u);
  ASSERT_EQ(edits[0].original.start, 2u);
  ASSERT_EQ(edits[0].original.end, 2u);
  ASSERT_EQ(edits[1].original.start, 6u);
  ASSERT_EQ(Apply(U"甲哈哈哈哈，世界", d), d.text());
  d.Replace({7, 8}, U"世");
  d.Replace({2, 3}, U"");
  ASSERT(d.patches().empty());
}

TEST(edit_plan, pasted_unchanged_runs_keep_their_formatting) {
  EditPlan d(U"old 中间有样式 old");
  d.Replace({0, d.text().size()}, U"new 中间有样式 new");
  auto edits = d.patches();
  ASSERT_EQ(edits.size(), 2u);
  ASSERT_EQ(edits[0].original.end, 3u);
  ASSERT_EQ(edits[1].original.start, 10u);
  ASSERT_EQ(Apply(U"old 中间有样式 old", d), d.text());
}

TEST(edit_plan, restored_run_retains_insertion_anchor) {
  EditPlan d(U"开头 哈哈哈");
  d.Replace({0, 1}, U"起");
  d.Replace({3, 6}, U"");
  d.Replace({3, 3}, U"哈哈哈");
  d.Replace({4, 4}, U"哈");
  ASSERT_EQ(d.patches().size(), 2u);
  ASSERT_EQ(d.patches()[1].original.start, 4u);
}

TEST(edit_plan, observe_editor_and_undo) {
  Text original = U"aa\n中😀\nfoo";
  Editor e(original, true);
  EditPlan d(original);
  Engine engine(naive_pinyin::Config{});
  e.SetEditObserver([&](Range r, View v) {
    ASSERT_EQ(d.text(), e.text());
    d.Replace(r, v);
  });
  for (const char* key : {"V", "j", ">", "g", "g", "Ctrl+V", "j", "I", "!", "Escape", "u",
                          "u", "c", "i", "w", "X", "Escape", "w", ".", "u", "u"}) {
    e.Key(key, engine);
    ASSERT_EQ(d.text(), e.text());
    ASSERT_EQ(Apply(original, d), e.text());
    if (std::string(key) == ">") ASSERT_EQ(d.patches().size(), 2u);
  }
  ASSERT(!d.dirty());
}

TEST(edit_plan, randomized_splices_roundtrip) {
  std::mt19937 random(42);
  auto sample = [&]() {
    Text text;
    for (size_t i = random() % 30; i; --i) text += U"字😀\naaaa\tb"[random() % 9];
    return text;
  };
  for (int attempt = 0; attempt < 200; ++attempt) {
    auto original = sample();
    EditPlan d(original);
    Text expected = original;
    for (int step = 0; step < 20; ++step) {
      auto i = random() % (expected.size() + 1), j = random() % (expected.size() + 1);
      if (i > j) std::swap(i, j);
      auto value = sample();
      d.Replace({i, j}, value);
      expected.replace(i, j - i, value);
      ASSERT_EQ(Apply(original, d), expected);
    }
  }
}
}  // namespace
