// GPL-3.0. Tests use a tiny deterministic dictionary; terminal/e2e use real data.
#include "editor.h"

#include <naive_pinyin/c_api.h>

#include "json_test.h"
#include "punctuation.h"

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

TEST(editor, punctuation_covers_keyboard_symbols_and_styles) {
  bool single_open = true, double_open = true;
  ASSERT_EQ(PunctuationFor('$', "zh", single_open, double_open), U"￥");
  ASSERT_EQ(PunctuationFor('^', "zh", single_open, double_open), U"……");
  ASSERT_EQ(PunctuationFor('\\', "zh", single_open, double_open), U"、");
  ASSERT_EQ(PunctuationFor('/', "zh", single_open, double_open), U"/");
  ASSERT_EQ(PunctuationFor('=', "zh", single_open, double_open), U"=");
  ASSERT_EQ(PunctuationFor('^', "en", single_open, double_open), U"^");

  bool tw_single = true, tw_double = true;
  ASSERT_EQ(PunctuationFor('\'', "tw", tw_single, tw_double), U"『");
  ASSERT_EQ(PunctuationFor('\'', "tw", tw_single, tw_double), U"』");
  ASSERT_EQ(PunctuationFor('"', "tw", tw_single, tw_double), U"「");
  ASSERT_EQ(PunctuationFor('"', "tw", tw_single, tw_double), U"」");
}

TEST(editor, bridge_accepts_public_punctuation_style_option) {
  auto editor = np_editor_create();
  auto ctx = np_create("{}");
  auto step = [&](const char* request) {
    return test_json::Json::Parse(np_editor_step(editor, ctx, request));
  };
  step(R"({"text":"","options":{"vim":false,"punctStyle":"zh"}})");
  ASSERT_EQ(step(R"({"key":"$"})") ["text"], "￥");
  step(R"({"options":{"punctStyle":"en"}})");
  ASSERT_EQ(step(R"({"key":"^"})") ["text"], "￥^");
  np_editor_destroy(editor);
  np_destroy(ctx);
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

TEST(editor, repeat_change_uses_the_current_object_and_committed_text) {
  Fixture f(U"one longer last");
  f.Type(U"ciwnihao \033");
  ASSERT_EQ(f.e.text(), U"你好 longer last");
  ASSERT_EQ(f.e.commits(), 1u);
  f.Type(U"w.w.");
  ASSERT_EQ(f.e.text(), U"你好 你好 你好");
  ASSERT_EQ(f.e.commits(), 1u);
  f.Type(U"uu");
  ASSERT_EQ(f.e.text(), U"你好 longer last");
  f.Type(U".");
  ASSERT_EQ(f.e.text(), U"你好 你好 last");
  f.Type(U"uggciw");
  f.Key("Control");
  f.Type(U"testz");
  f.Key("Backspace");
  f.Type(U"\033ww.");
  ASSERT_EQ(f.e.text(), U"test好 test last");
}

TEST(editor, repeat_changes_survive_navigation_undo_and_cancel) {
  Fixture f(U"one two three");
  f.Type(U"ciw");
  f.Key("Control");
  f.Type(U"Hello\033wi\033w.");
  ASSERT_EQ(f.e.text(), U"Hello Hello three");
  f.Type(U"u.");
  ASSERT_EQ(f.e.text(), U"Hello Hello three");
  f.Type(U"wciw");
  f.e.Paste(U"📚书");
  f.Type(U"\033gg.");
  ASSERT_EQ(f.e.text(), U"📚书 Hello 📚书");
  f.Type(U"u");
  ASSERT_EQ(f.e.text(), U"Hello Hello 📚书");
  f.Type(U"ggx.");
  ASSERT_EQ(f.e.text(), U"llo Hello 📚书");
  f.Type(U"r.l.");
  ASSERT_EQ(f.e.text(), U"..o Hello 📚书");
  f.Type(U"0i#\033w.");
  ASSERT_EQ(f.e.text(), U"#..#o Hello 📚书");
}

TEST(editor, dot_preserves_cancellation_of_a_block_insert) {
  Fixture f(U"ab\ncd\nef\n");
  f.Key("Ctrl+V");
  f.Type(U"jI");
  f.Key("Delete");  // deleting beyond the insertion cancels the other rows
  f.Type(U"X\033");
  ASSERT_EQ(f.e.text(), U"Xb\ncd\nef\n");
  f.Type(U"jj0.");
  ASSERT_EQ(f.e.text(), U"Xb\ncd\nXf\n");
  f.Type(U"u");
  ASSERT_EQ(f.e.text(), U"Xb\ncd\nef\n");
}

TEST(editor, repeat_ciw_on_an_empty_line_and_other_text_objects) {
  Fixture f(U"one\n\nlast");
  f.Type(U"ciwX\033j.j.");
  ASSERT_EQ(f.e.text(), U"X\nX\nX");
  f.Type(U"uu");
  ASSERT_EQ(f.e.text(), U"X\n\nlast");
  Fixture nested(U"(one)\n(two words)\nno pair\n(four)");
  nested.Type(U"ci(ni \033j.j.j.");
  ASSERT_EQ(nested.e.text(), U"(你)\n(你)\nno pair\n(你)");
  ASSERT_EQ(nested.e.commits(), 1u);
  nested.Type(U"ggcc!\033j.");
  ASSERT_EQ(nested.e.text(), U"！\n！\nno pair\n(你)");
}

TEST(editor, repeat_block_append_starts_at_the_left_edge) {
  Fixture f(U"ab\ncd\nef\ngh");
  f.Key("Ctrl+V");
  f.Type(U"jA##\033");
  ASSERT_EQ(f.e.cursor(), 0u);
  f.Type(U"jj.");
  ASSERT_EQ(f.e.text(), U"a##b\nc##d\ne##f\ng##h");
  f.Type(U"u");
  ASSERT_EQ(f.e.text(), U"a##b\nc##d\nef\ngh");
}

TEST(editor, gv_follows_changes_above_and_inside_the_selection) {
  Fixture f(U"x\na\nb\ny");
  f.Type(U"jVj>ggO#\033gv>");
  ASSERT_EQ(f.e.text(), U"#\nx\n        a\n        b\ny");
  f.Type(U"ggddgv<");
  ASSERT_EQ(f.e.text(), U"x\n    a\n    b\ny");
  f.Type(U"o#\033gv>");
  ASSERT_EQ(f.e.text(), U"x\n        a\n    #\n        b\ny");
  f.Type(U"uugv<");
  ASSERT_EQ(f.e.text(), U"x\na\nb\ny");
  f.Type(U"gvdugv>");
  ASSERT_EQ(f.e.text(), U"x\n    a\n    b\ny");
}

TEST(editor, gv_after_line_shift_preserves_rows_and_orientation) {
  Fixture f(U"a\nbc\nc\nd");
  f.Type(U"Vjj>>gv");
  ASSERT(f.e.mode() == Mode::VisualLine);
  ASSERT_EQ(f.e.text(), U"    a\n    bc\n    c\nd");
  ASSERT_EQ(f.e.Selection().end, f.e.text().find('d'));
  f.Type(U">Ggv<");
  ASSERT_EQ(f.e.text(), U"    a\n    bc\n    c\nd");
  f.Type(U"gv<");
  ASSERT_EQ(f.e.text(), U"a\nbc\nc\nd");
  f.Type(U"GVkk\033gggv");
  ASSERT(f.e.mode() == Mode::VisualLine && f.e.Reversed());
  ASSERT_EQ(f.e.Selection().start, 2u);
  ASSERT_EQ(f.e.Selection().end, f.e.text().size());
  f.Type(U"\033ggVj>.");
  ASSERT_EQ(f.e.text(), U"        a\n        bc\nc\nd");
  f.Type(U"u");
  ASSERT_EQ(f.e.text(), U"    a\n    bc\nc\nd");
}

TEST(editor, gv_restores_character_and_block_and_swaps) {
  Fixture f(U"abc\n123\nXYZ");
  f.Type(U"gv");
  ASSERT(f.e.mode() == Mode::Normal);
  f.Type(U"vl\033Ggv");
  ASSERT(f.e.mode() == Mode::Visual);
  ASSERT_EQ(f.e.Selection().end, 2u);
  f.Type(U"\033ggl");
  f.Key("Ctrl+V");
  f.Type(U"jjyGgv");
  ASSERT(f.e.mode() == Mode::VisualBlock);
  ASSERT_EQ(f.e.SelectionRanges()[1].start, 5u);
  f.Type(U"\033ggVgv");
  ASSERT(f.e.mode() == Mode::VisualBlock);
  f.Type(U"gv");
  ASSERT(f.e.mode() == Mode::VisualLine);
}

TEST(editor, both_paging_pairs_clamp_at_ends) {
  Fixture f;
  f.Type(U"ini[,,");
  ASSERT_EQ(f.e.composition().page, 0u);
  f.Type(U"]..]");
  f.Key("PageDown");
  ASSERT_EQ(f.e.composition().page, 1u);
  f.Type(U"[");
  f.Key("PageUp");
  ASSERT_EQ(f.e.composition().page, 0u);
  f.Type(U".,]1[]");
  ASSERT_EQ(f.e.text(), U"匿【】");
  f.Type(U"\033/ni].");
  ASSERT_EQ(f.e.composition().page, 1u);
  f.Type(U"[,,");
  ASSERT_EQ(f.e.composition().page, 0u);
}

TEST(editor, paging_keys_are_exact_and_require_candidates) {
  for (auto keys : {",.[]", "-=", "[]", "<>!?", "none", "pg"})
    ASSERT(ValidPagingKeys(keys));
  for (auto keys : {"", "x", "aa", "11", "-=-=", "[]-", ".,.[", ";:", "'/", "。", "  "})
    ASSERT(!ValidPagingKeys(keys));
  ASSERT_EQ(PagingDelta(",.[]", '.', 4), 1);
  ASSERT_EQ(PagingDelta("[]./", '.', 4), -4);
  ASSERT_EQ(PagingDelta("[]./", '/', 4), 4);
  ASSERT_EQ(PagingDelta("none", 'n'), 0);

  Fixture f;
  auto options = f.e.options();
  options.paging = "[]";
  f.e.Configure(options);
  f.Type(U"ini]1ni.");
  ASSERT_EQ(f.e.text(), U"匿你。");
  options.paging = ",.";
  f.e.Configure(options);
  f.Type(U"ni]");
  ASSERT_EQ(f.e.text(), U"匿你。你】");
  options.paging = "-=<>";
  f.e.Configure(options);
  f.Type(U"ni=-");
  ASSERT_EQ(f.e.composition().page, 0u);
  f.Type(U">");
  ASSERT_EQ(f.e.composition().page, 1u);
  f.Type(U"<=");
  ASSERT_EQ(f.e.composition().page, 1u);
  f.Type(U"\033ni");
  f.Key("Home");
  ASSERT(f.e.composition().candidates.empty());
  f.Type(U"=");
  ASSERT_EQ(f.e.text(), U"匿你。你】ni=");
  options.paging = "none";
  f.e.Configure(options);
  f.Type(U"ni");
  f.Key("PageDown");
  ASSERT_EQ(f.e.composition().page, 1u);
  f.Key("PageUp");
  f.Type(U",");
  ASSERT_EQ(f.e.text(), U"匿你。你】ni=你，");
}

TEST(editor, hyphenated_words_are_one_editable_literal_preedit) {
  Fixture f;
  f.Type(U"itime-to-go");
  ASSERT_EQ(f.e.composition().raw, "time-to-go");
  ASSERT(f.e.composition().candidates.empty());
  ASSERT(f.e.text().empty());
  f.Key("Enter");
  f.Type(U"ni-hao ");
  ASSERT_EQ(f.e.text(), U"time-to-goni-hao");
  ASSERT_EQ(f.e.commits(), 0u);
  f.Type(U"ni-");
  f.Key("ArrowLeft");
  ASSERT_EQ(f.e.composition().caret, 2u);
  ASSERT(f.e.composition().candidates.empty());
  f.Key("Delete");
  ASSERT(!f.e.composition().candidates.empty());
  ASSERT_EQ(f.e.composition().candidates.front().text, "你");
  f.Type(U"-X8.");
  ASSERT_EQ(f.e.text(), U"time-to-goni-haoni-X8。");
  ASSERT_EQ(f.e.commits(), 0u);
  f.Type(U"\033u");
  ASSERT(f.e.text().empty());
  f.Type(U"/ni-hao\n");
  ASSERT_EQ(f.e.search(), U"ni-hao");
  f.Type(U"\n");
  ASSERT_EQ(f.e.Highlight(), U"ni-hao");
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
  ASSERT(f.e.ModeName() == std::string("EDIT"));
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
  void* e = np_editor_create();
  auto ctx = np_create("{}");
  auto step = [&](const char* request) {
    return test_json::Json::Parse(np_editor_step(e, ctx, request));
  };
  step(R"({"text":"😀文😀文","start":0})");
  ASSERT(!step(R"({"key":"u"})").contains("text"));
  auto r = step(R"({"key":"v"})");
  ASSERT_EQ(r["end"], 2);
  ASSERT_EQ(step(R"({"key":"l"})")["end"], 3);
  np_destroy(ctx);
  ctx = np_create("{}");
  ASSERT_EQ(step(R"({"key":"*"})")["start"], 3);
  ASSERT_EQ(step(R"({"key":"x"})")["text"], "😀文文");
  ASSERT(np_editor_step(e, ctx, "bad") == nullptr);
  ASSERT(np_editor_step(e, nullptr, "{}") == nullptr);
  np_editor_destroy(e);
  np_destroy(ctx);
}

TEST(editor, control_taps_and_shortcuts) {
  Fixture f(U"foo");
  f.Key("Control");
  f.Type(U"r");
  f.Key("Control");
  f.Type(U"Vi");
  ASSERT_EQ(f.e.text(), U"Voo");
  ASSERT(!f.e.english());
  f.Key("Ctrl+Space");
  f.Key("Ctrl+V");
  ASSERT(!f.e.english() && f.e.mode() == Mode::Insert);
  f.Key("Control");
  ASSERT(f.e.english());
  f.Key("F2");
  f.Type(U"ni");
  ASSERT_EQ(f.e.composition().raw, "ni");
  f.Key("Ctrl+Space");
  ASSERT_EQ(f.e.composition().raw, "ni");
  f.Key("Control");
  ASSERT(f.e.english() && f.e.composition().raw.empty());
  f.Type(U"\033/");
  f.Key("Control");
  f.Type(U"nihao \n");
  ASSERT_EQ(f.e.Highlight(), U"你好");
  ASSERT(!f.e.english());
}

TEST(editor, settings_and_tab_stops) {
  Fixture f(U"中x\nbuild:");
  ASSERT(f.e.options().line_numbers && f.e.options().expand_tab);
  f.Type(U"A");
  f.Key("Tab");
  ASSERT_EQ(f.e.text(), U"中x \nbuild:");
  f.Key("Tab");
  ASSERT_EQ(f.e.text(), U"中x     \nbuild:");
  f.Type(U"\033:set nu! noet\n");
  ASSERT(!f.e.options().line_numbers && !f.e.options().expand_tab);
  f.Type(U":set\n");
  ASSERT_EQ(f.e.message(), U"nonumber noexpandtab ts=4 sw=4");
  f.Type(U":se number? et? ts? sw?\n");
  ASSERT_EQ(f.e.message(), U"nonumber noexpandtab tabstop=4 shiftwidth=4");
  f.Type(U":set nu sw=2\n");
  ASSERT(!f.e.options().line_numbers && !f.e.options().expand_tab);
  ASSERT(!f.e.message().empty());
  f.Type(U":set ts=8\n");
  ASSERT(!f.e.message().empty());
  f.Type(U"Go");
  f.Key("Tab");
  f.e.Paste(U"echo OK");
  f.Type(U"\033>>");
  ASSERT_EQ(f.e.text(), U"中x     \nbuild:\n\t\techo OK");
  f.Type(U"<<:set et number\n<<>>");
  ASSERT(f.e.options().line_numbers && f.e.options().expand_tab);
  ASSERT_EQ(f.e.text(), U"中x     \nbuild:\n    echo OK");
  f.Type(U":set nonu");
  ASSERT_EQ(f.e.command(), U":set nonu");
  ASSERT(f.e.mode() == Mode::Command);
  f.Key("Escape");
  ASSERT(f.e.options().line_numbers && f.e.command().empty());
  f.Type(U":");
  f.Key("Backspace");
  ASSERT(f.e.mode() == Mode::Normal);
  f.Type(U":");
  f.e.Paste(U"set noet\n");
  ASSERT_EQ(f.e.command(), U":");
  f.e.Paste(U"set invnumber invexpandtab");
  f.Key("Enter");
  ASSERT(!f.e.options().line_numbers && !f.e.options().expand_tab);
}

TEST(editor, visual_lines_include_empty_and_last_line) {
  Fixture f(U"a\nbcd\n\n末行");
  f.Type(U"jlVj");
  ASSERT(f.e.mode() == Mode::VisualLine);
  ASSERT_EQ(f.e.Selection().start, 2u);
  ASSERT_EQ(f.e.Selection().end, 7u);
  f.Type(U"o");
  ASSERT(f.e.Reversed());
  f.Type(U"yGp");
  ASSERT_EQ(f.e.text(), U"a\nbcd\n\n末行\nbcd\n");
  f.Type(U"uGVkd");
  ASSERT_EQ(f.e.text(), U"a\nbcd");
  f.Type(U"uggVjcnihao \033");
  ASSERT_EQ(f.e.text(), U"你好\n\n末行");
  f.Type(U"uggVj>");
  ASSERT_EQ(f.e.text(), U"    a\n    bcd\n\n末行");
  f.Type(U"uggVjv");
  ASSERT(f.e.mode() == Mode::Visual);
  ASSERT_EQ(f.e.Selection().end, 3u);
  f.Type(U"VV");
  ASSERT(f.e.mode() == Mode::Normal);
  f.Type(U"GVggd");
  ASSERT(f.e.text().empty());
  f.Type(U"u");
  ASSERT_EQ(f.e.text(), U"a\nbcd\n\n末行");
}

TEST(editor, visual_line_and_block_star) {
  Fixture f(U"一\n二\na\n一\n二");
  f.Type(U"Vj*");
  ASSERT_EQ(f.e.Highlight(), U"一\n二");
  ASSERT_EQ(f.e.cursor(), 6u);
  f.Key("Ctrl+V");
  f.Key("*");
  ASSERT_EQ(f.e.Highlight(), U"一");
  ASSERT_EQ(f.e.cursor(), 0u);
}

TEST(editor, block_operations_and_register) {
  Fixture f(U"abcd\n1234\nWXYZ");
  f.Type(U"l");
  f.Key("Ctrl+V");
  f.Type(U"ljj");
  auto ranges = f.e.SelectionRanges();
  ASSERT(f.e.mode() == Mode::VisualBlock);
  ASSERT_EQ(ranges.size(), 3u);
  ASSERT_EQ(ranges[0].start, 1u);
  ASSERT_EQ(ranges[1].start, 6u);
  ASSERT_EQ(ranges[2].end, 13u);
  ASSERT_EQ(f.e.Selection().start, f.e.Selection().end);
  f.Key("Control");
  ASSERT(!f.e.english());
  f.Type(U"od");
  ASSERT_EQ(f.e.text(), U"ad\n14\nWZ");
  f.Type(U"P");
  ASSERT_EQ(f.e.text(), U"abcd\n1234\nWXYZ");
  f.Type(U"uuGll");
  f.Key("Ctrl+V");
  f.Type(U"khkr#");
  ASSERT_EQ(f.e.text(), U"a##d\n1##4\nW##Z");
  f.Type(U"uggl");
  f.Key("Ctrl+V");
  f.Type(U"jlyGp");
  ASSERT_EQ(f.e.text(), U"abcd\n1234\nWbcXYZ\n 23");
  f.Type(U"u");
  f.Key("Ctrl+V");
  f.Key("Ctrl+V");
  ASSERT(f.e.mode() == Mode::Normal);
}

TEST(editor, block_replace_preserves_display_columns) {
  const Text doc = U"abcd!\n\tZ\n中文x\nA\tB";
  Fixture f(doc);
  f.Key("Ctrl+V");
  f.Type(U"llljjjr#");
  ASSERT_EQ(f.e.text(), U"####!\n####Z\n####x\n####B");
  f.Type(U"u");
  ASSERT_EQ(f.e.text(), doc);
  f.Type(U"gg");
  f.Key("Ctrl+V");
  f.Type(U"lljr中");
  ASSERT_EQ(f.e.text(), U"中中!\n中中Z\n中文x\nA\tB");
  f.Type(U"ugg");
  f.Key("Ctrl+V");
  f.Type(U"llr中");
  ASSERT_EQ(f.e.text(), U"中 d!\n\tZ\n中文x\nA\tB");
  f.Type(U"uggjjvlr!");
  ASSERT_EQ(f.e.text(), U"abcd!\n\tZ\n!!x\nA\tB");  // characterwise r
}

TEST(editor, block_right_endpoint_can_reach_a_short_rows_end) {
  Fixture f(U"abcd\n1\nxyz");
  f.Key("Ctrl+V");
  f.Type(U"jl");
  auto rows = f.e.SelectionRanges();
  ASSERT_EQ(rows[0].end, 2u);
  ASSERT_EQ(rows[1].end, 6u);
  f.Type(U"cnihao \033");
  ASSERT_EQ(f.e.text(), U"你好cd\n你好\nxyz");
  f.Type(U"uggll");
  f.Key("Ctrl+V");
  f.Type(U"jGd");  // G targets the first nonblank, not j's remembered column
  ASSERT_EQ(f.e.text(), U"d\n\n");
}

TEST(editor, block_insert_change_undo_and_ime) {
  Fixture f(U"abc\n123\n甲乙");
  f.Key("Ctrl+V");
  f.Type(U"jjInihao ");
  ASSERT_EQ(f.e.text(), U"你好abc\n123\n甲乙");
  f.Type(U"\033");
  ASSERT_EQ(f.e.text(), U"你好abc\n你好123\n你好甲乙");
  ASSERT_EQ(f.e.commits(), 1u);
  f.Type(U"ugg");
  f.Key("Ctrl+V");
  f.Type(U"ljjchao \033");
  ASSERT_EQ(f.e.text(), U"好c\n好3\n好乙");
  f.Type(U"uggl");
  f.Key("Ctrl+V");
  f.Type(U"jjA");
  f.Key("Control");
  f.Type(U"A!");
  f.Key("Backspace");
  f.Type(U"\033");
  ASSERT_EQ(f.e.text(), U"abAc\n12A3\n甲A乙");
  f.Type(U"ugg");
  f.Key("Ctrl+V");
  f.Type(U"jj$A;\033");
  ASSERT_EQ(f.e.text(), U"abc;\n123;\n甲乙;");
  f.Type(U"ugg");
  f.Key("Ctrl+V");
  f.Type(U"jjI");
  f.e.Paste(U"// ");
  f.Key("Escape");
  ASSERT_EQ(f.e.text(), U"// abc\n// 123\n// 甲乙");
  f.Type(U"u");
  ASSERT_EQ(f.e.text(), U"abc\n123\n甲乙");
}

TEST(editor, block_short_lines_tabs_and_wide_text) {
  Fixture f(U"abcd\n中xy\n\n1\n\tZ\n😀bb");
  f.Type(U"ll");
  f.Key("Ctrl+V");
  f.Type(U"jjj");
  auto rows = f.e.SelectionRanges();
  ASSERT_EQ(rows.size(), 4u);
  ASSERT_EQ(rows[0].start, 2u);
  ASSERT_EQ(rows[1].start, 6u);
  ASSERT_EQ(rows[2].start, rows[2].end);
  ASSERT_EQ(rows[3].start, rows[3].end);
  f.Type(U"d");
  ASSERT_EQ(f.e.text(), U"abd\n中y\n\n1\n\tZ\n😀bb");
  f.Type(U"uggll");
  f.Key("Ctrl+V");
  f.Type(U"jjjjjd");
  ASSERT_EQ(f.e.text(), U"abd\n中y\n\n1\n   Z\n😀b");
  f.Type(U"uggll");
  f.Key("Ctrl+V");
  f.Type(U"jjjI");
  f.Key("Control");
  f.Type(U"X\033");
  ASSERT_EQ(f.e.text(), U"abXcd\n中Xxy\n\n1\n\tZ\n😀bb");
  f.Type(U"uggll");
  f.Key("Ctrl+V");
  f.Type(U"jjjA!\033");
  ASSERT_EQ(f.e.text(), U"abc!d\n中x!y\n   !\n1  !\n\tZ\n😀bb");
}

TEST(editor, paste_over_lines_and_blocks) {
  Fixture f(U"abc\n123\nXYZ");
  f.Type(U"l");
  f.Key("Ctrl+V");
  f.Type(U"jj");
  f.e.Paste(U"你好");
  ASSERT_EQ(f.e.text(), U"a你好c\n1你好3\nX你好Z");
  f.Type(U"uggl");
  f.Key("Ctrl+V");
  f.Type(U"jj");
  f.e.Paste(U"一\n二\n三\n");
  ASSERT_EQ(f.e.text(), U"a一c\n1二3\nX三Z");
  f.Type(U"uggVj");
  f.e.Paste(U"hi");
  ASSERT_EQ(f.e.text(), U"hi\nXYZ");
  f.Type(U"uggVjyggl");
  f.Key("Ctrl+V");
  f.Type(U"jp");
  ASSERT_EQ(f.e.text(), U"aabcc\n11233\nXYZ");
  f.Type(U"u");
  ASSERT_EQ(f.e.text(), U"abc\n123\nXYZ");
}

TEST(editor, block_edges_inside_a_tab_preserve_other_cells) {
  const Text doc = U"abcd\n\tZ\n1234";
  Fixture f(doc);
  f.Type(U"l");
  f.Key("Ctrl+V");
  f.Type(U"jj");
  auto r = f.e.SelectionRanges()[1];
  ASSERT_EQ(r.trim_left, 1u);
  ASSERT_EQ(r.trim_right, 2u);
  f.Type(U"y");
  ASSERT_EQ(f.e.text(), doc);
  f.Key("Ctrl+V");
  f.Type(U"jjI");
  f.Key("Control");
  f.Type(U"X\033");
  ASSERT_EQ(f.e.text(), U"aXbcd\n X   Z\n1X234");
  f.Type(U"u");
  ASSERT_EQ(f.e.text(), doc);
  f.Type(U"ggl");
  f.Key("Ctrl+V");
  f.Type(U"jjA\033");
  ASSERT_EQ(f.e.text(), doc);
  f.Type(U"ggl");
  f.Key("Ctrl+V");
  f.Type(U"jjA!\033");
  ASSERT_EQ(f.e.text(), U"ab!cd\n  !  Z\n12!34");
  f.Type(U"uggl");
  f.Key("Ctrl+V");
  f.Type(U"jjc.\033");
  ASSERT_EQ(f.e.text(), U"a.cd\n .  Z\n1.34");
  f.Type(U"u");
  ASSERT_EQ(f.e.text(), doc);
  f.Type(U"ggVj>");
  ASSERT_EQ(f.e.text(), U"    abcd\n        Z\n1234");
  f.Type(U"ugg:set noet\nVj>");
  ASSERT_EQ(f.e.text(), U"\tabcd\n\t\tZ\n1234");
}

TEST(editor, bridge_returns_per_row_utf16_ranges_and_settings) {
  auto editor = np_editor_create();
  auto ctx = np_create("{}");
  auto step = [&](const char* request) {
    return test_json::Json::Parse(np_editor_step(editor, ctx, request));
  };
  auto start = step(
      R"({"text":"😀A\n𠀀B\n中C","start":0,"options":{"lineNumbers":false,"expandTab":false}})");
  ASSERT(!start["lineNumbers"].get<bool>() && !start["expandTab"].get<bool>());
  step(R"({"key":"Ctrl+V"})");
  step(R"({"key":"j"})");
  auto state = step(R"({"key":"j"})");
  ASSERT_EQ(state["mode"], "VISUAL BLOCK");
  ASSERT_EQ(state["ranges"], test_json::Json::Parse("[[0,2],[4,6],[8,9]]"));
  ASSERT_EQ(step(R"({"key":"x"})")["text"], "A\nB\nC");
  np_editor_destroy(editor);
  np_destroy(ctx);
}
}  // namespace
