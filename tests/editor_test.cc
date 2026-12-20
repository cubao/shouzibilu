// GPL-3.0. Tests use a tiny deterministic dictionary; terminal/e2e use real data.
#include "editor.h"

#include <naive_pinyin/c_api.h>

#include <nlohmann/json.hpp>

#include "test_framework.h"

namespace {
using namespace szvim;
struct Fixture {
  Engine engine{naive_pinyin::Config::FromJson(R"({"max_candidates":50})")};
  Editor e;
  explicit Fixture(Text text = {}) : e(std::move(text)) {
    const std::string data =
        "ni\t你:900,尼:800,妮:700,泥:650,拟:620,逆:600,倪:500,腻:490,呢:480,匿:400\n"
        "hao\t好:900,号:800\nni hao\t你好:850\nshi jie\t世界:850\n";
    ASSERT(engine.LoadDict(data.data(), data.size()));
  }
  void Key(const std::string& key) { e.Key(key, engine); }
  void Type(View sequence) {
    for (char32_t c : sequence) {
      if (c == 27)
        Key("Escape");
      else if (c == '\n')
        Key("Enter");
      else
        Key(Encode(Text(1, c)));
    }
  }
};

TEST(editor, normal_and_pending_keys_bypass_ime) {
  Fixture f(U"你好 abc");
  f.Key("Shift");
  f.Type(U"llfr");
  ASSERT(!f.e.english());
  ASSERT(f.e.composition().raw.empty());
  f.Type(U"ra");
  ASSERT_EQ(f.e.text(), U"你好aabc");
  f.Type(U"0diw");
  ASSERT_EQ(f.e.text(), U"好aabc");
  f.Type(U"i");
  f.Key("Shift");
  f.Type(U"hello\x1b");
  f.Type(U"0xi");
  ASSERT(f.e.english());
  ASSERT_EQ(f.e.text(), U"ello好aabc");
}

TEST(editor, composition_and_grouped_undo) {
  Fixture f(U"abc");
  f.Type(U"ccnihao !");
  ASSERT_EQ(f.e.text(), U"你好！");
  f.Type(U"\033u");
  ASSERT_EQ(f.e.text(), U"abc");
  f.Type(U"onihao \033u");
  ASSERT_EQ(f.e.text(), U"abc");
  f.Type(U"ini\033");
  ASSERT(f.e.mode() == Mode::Insert);
  ASSERT(f.e.composition().raw.empty());
  f.Type(U"nihaoA");
  ASSERT_EQ(f.e.text(), U"你好Aabc");
  f.Key("Ctrl+C");
  ASSERT(f.e.mode() == Mode::Normal);
}

TEST(editor, paging_and_raw) {
  Fixture f;
  f.Type(U"ini. ");
  ASSERT_EQ(f.e.text(), U"匿");
  f.Type(U"nihao\n");
  ASSERT_EQ(f.e.text(), U"匿nihao");
  f.Type(U"ni");
  f.Key("Shift");
  ASSERT(f.e.composition().raw.empty());
  f.Type(U"hao");
  ASSERT_EQ(f.e.text(), U"匿nihaohao");
}

TEST(editor, learn_only_in_insert) {
  Fixture f;
  f.Type(U"inihao");
  f.Key("ArrowLeft");
  f.Type(U"2");
  ASSERT_EQ(f.e.composition().raw, "hao");
  f.Type(U"2\033");
  ASSERT_EQ(f.e.text(), U"尼号");
  ASSERT_EQ(f.engine.Lookup("nihao").front().text, "尼号");
  auto before = f.engine.DumpUser();
  f.Type(U"/nihao \n");
  ASSERT_EQ(f.engine.DumpUser(), before);
  ASSERT_EQ(f.e.Highlight(), U"尼号");
}

TEST(editor, insert_selection_and_externally_edited_document) {
  Fixture f(U"前后");
  f.Type(U"i");
  f.e.Sync({}, 0, 1);
  f.Type(U"nihao \033");
  ASSERT_EQ(f.e.text(), U"你好后");
  f.e.Sync(Text(U"粘贴"), 2, 2);
  f.Type(U"u");
  ASSERT_EQ(f.e.text(), U"你好后");
  f.Type(U"u");
  ASSERT_EQ(f.e.text(), U"前后");
}

TEST(editor, replaces_only_characters_at_dom_caret) {
  Fixture f(U"a\nb");
  f.e.Sync({}, 1, 1);
  f.Type(U"rx");
  ASSERT_EQ(f.e.text(), U"a\nb");
  f.e.Sync({}, 3, 3);
  f.Type(U"rx");
  ASSERT_EQ(f.e.text(), U"a\nb");
}

TEST(editor, linewise_register_and_indent) {
  Fixture f(U"one\ntwo\nthree");
  f.Type(U"jyyGp");
  ASSERT_EQ(f.e.text(), U"one\ntwo\nthree\ntwo");
  f.Type(U"dd");
  ASSERT_EQ(f.e.text(), U"one\ntwo\nthree");
  f.Type(U"P");
  ASSERT_EQ(f.e.text(), U"one\ntwo\ntwo\nthree");
  f.Type(U"gg>j");
  ASSERT_EQ(f.e.text(), U"    one\n    two\ntwo\nthree");
  f.Type(U"<<");
  ASSERT_EQ(f.e.text(), U"one\n    two\ntwo\nthree");
  f.Type(U"Gcggni \033");
  ASSERT_EQ(f.e.text(), U"你");
  f.Type(U"u");
  ASSERT_EQ(f.e.text(), U"one\n    two\ntwo\nthree");
}

TEST(editor, operators_and_pairs) {
  Fixture f(U"我说：“你（好）呀”abc");
  f.Type(U"f（%");
  ASSERT_EQ(f.e.cursor(), 7u);
  f.Type(U"di(");
  ASSERT_EQ(f.e.text(), U"我说：“你（）呀”abc");
  f.Type(U"da\"");
  ASSERT_EQ(f.e.text(), U"我说：abc");
  f.Type(U"ciwhao \033");
  ASSERT_EQ(f.e.text(), U"我说：好");
  f.Type(U"u");
  ASSERT_EQ(f.e.text(), U"我说：abc");

  Fixture g(U"one [two [3]] end");
  g.Type(U"daw");
  ASSERT_EQ(g.e.text(), U"[two [3]] end");
  g.Type(U"d%");
  ASSERT_EQ(g.e.text(), U" end");
  g.Type(U"udt3");
  ASSERT_EQ(g.e.text(), U"3]] end");
  g.Type(U"$dF]");
  ASSERT_EQ(g.e.text(), U"3]d");
}

TEST(editor, visual_literal_search_and_reverse_selection) {
  Fixture f(U"𠀀.*😀\n𠀀.*😀");
  f.Type(U"vlll");
  ASSERT(f.e.mode() == Mode::Visual);
  ASSERT_EQ(f.e.Selection().end, 4u);
  f.Type(U"*");
  ASSERT(f.e.mode() == Mode::Normal);
  ASSERT_EQ(f.e.cursor(), 5u);
  ASSERT_EQ(f.e.Highlight(), U"𠀀.*😀");
  f.Type(U"N");
  ASSERT_EQ(f.e.cursor(), 0u);
  f.Type(U"nlllvhhh*");
  ASSERT_EQ(f.e.cursor(), 0u);
  f.Key("Escape");
  ASSERT(f.e.Highlight().empty());
  f.Type(U"n");
  ASSERT_EQ(f.e.cursor(), 5u);
  f.Type(U"vllld");
  ASSERT_EQ(f.e.text(), U"𠀀.*😀\n");
  f.Type(U"u");
  ASSERT_EQ(f.e.text(), U"𠀀.*😀\n𠀀.*😀");
}

TEST(editor, visual_word_search_and_cancel) {
  Fixture f(U"one 你好 one");
  f.Type(U"viw*");
  ASSERT_EQ(f.e.cursor(), 7u);
  f.Type(U"/nihao ");
  ASSERT_EQ(f.e.cursor(), 4u);
  f.Key("Ctrl+[");
  ASSERT_EQ(f.e.cursor(), 7u);
  ASSERT(f.e.Highlight().empty());
  f.Type(U"?nihao \n");
  ASSERT_EQ(f.e.cursor(), 4u);
  f.Type(U"viwy$p");
  ASSERT_EQ(f.e.text(), U"one 你好 one你");
}

TEST(editor, no_vim_and_dynamic_mapping) {
  Fixture f;
  Options o;
  o.vim = false;
  f.e.Configure(o);
  f.Type(U",check nihao ");
  ASSERT_EQ(f.e.text(), U"✅你好");
  f.Key("Escape");
  ASSERT(f.e.mode() == Mode::Insert);
  f.Type(U"ni");
  o.vim = true;
  f.e.Configure(o);
  ASSERT(f.e.mode() == Mode::Normal);
  ASSERT(f.e.composition().raw.empty());
  f.Type(U"0x");
  ASSERT_EQ(f.e.text(), U"你好");
}

TEST(editor, wasm_bridge_uses_utf16_and_rebinds_engine) {
  using nlohmann::json;
  void* e = np_editor_create();
  auto ctx = np_create("{}");
  auto step = [&](const json& request) {
    return json::parse(np_editor_step(e, ctx, request.dump().c_str()));
  };
  step({{"text", "😀文😀文"}, {"start", 0}});
  ASSERT(!step({{"key", "u"}}).contains("text"));
  auto r = step({{"key", "v"}});
  ASSERT_EQ(r["end"], 2);
  ASSERT_EQ(step({{"key", "l"}})["end"], 3);
  np_destroy(ctx);
  ctx = np_create("{}");
  ASSERT_EQ(step({{"key", "*"}})["start"], 3);
  ASSERT_EQ(step({{"key", "x"}})["text"], "😀文文");
  ASSERT(np_editor_step(e, ctx, "bad") == nullptr);
  ASSERT(np_editor_step(e, nullptr, "{}") == nullptr);
  np_editor_destroy(e);
  np_destroy(ctx);
}
}  // namespace
