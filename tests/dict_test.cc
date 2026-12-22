#include "../naive_pinyin/src/dict.h"
#include "../naive_pinyin/src/dict_file.h"

#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>

#include "test_framework.h"

using naive_pinyin::Dict;

namespace {

const Dict::Node* Walk(const Dict::Node* node, const char* syl) {
  auto it = node->children.find(syl);
  return it == node->children.end() ? nullptr : it->second.get();
}

}  // namespace

TEST(dict, load_and_lookup) {
  const char* text =
      "# comment\n"
      "\n"
      "ni\t你:920,尼:800\n"
      "ni hao\t你好:758,尼号:490\n"
      "zhong hua ren min gong he guo\t中华人民共和国:782\n";
  Dict dict;
  ASSERT(dict.Load(text, std::strlen(text)));
  ASSERT_EQ(dict.num_entries(), 5u);
  ASSERT_EQ(dict.max_key_length(), 7);

  const Dict::Node* ni = Walk(dict.root(), "ni");
  ASSERT(ni != nullptr);
  ASSERT_EQ(ni->entries.size(), 2u);
  ASSERT_EQ(ni->entries[0].word, "你");
  ASSERT_EQ(ni->entries[0].score, 920);

  const Dict::Node* hao = Walk(ni, "hao");
  ASSERT(hao != nullptr);
  ASSERT_EQ(hao->entries.size(), 2u);
  ASSERT_EQ(hao->entries[0].word, "你好");

  ASSERT(Walk(dict.root(), "xyz") == nullptr);
}

TEST(dict, skips_malformed_lines) {
  const char* text =
      "no-tab-here\n"
      "\t\n"
      "ni\t你:920\n";
  Dict dict;
  ASSERT(dict.Load(text, std::strlen(text)));
  ASSERT_EQ(dict.num_entries(), 1u);
}

TEST(dict, add_entry_updates_and_keeps_order) {
  Dict dict;
  dict.AddEntry("ni hao", "你好", 100);
  dict.AddEntry("ni hao", "尼号", 500);
  ASSERT_EQ(dict.num_entries(), 2u);
  // 更新已有词：分数提升后重排
  dict.AddEntry("ni hao", "你好", 900);
  ASSERT_EQ(dict.num_entries(), 2u);
  const Dict::Node* node = Walk(Walk(dict.root(), "ni"), "hao");
  ASSERT_EQ(node->entries.size(), 2u);
  ASSERT_EQ(node->entries[0].word, "你好");
  ASSERT_EQ(node->entries[0].score, 900);
}

TEST(dict, empty_load_fails) {
  Dict dict;
  ASSERT(!dict.Load("", 0));
  ASSERT(!dict.Load(nullptr, 0));
}

TEST(dict, binary_roundtrip_preserves_scores_and_exclusions) {
  const char* text = "de\t得:123.5!,的:900\nni hao\t你好:758\n";
  Dict original;
  ASSERT(original.Load(text, std::strlen(text)));
  std::string binary = original.SerializeBinary(42);
  Dict restored;
  ASSERT(restored.LoadBinary(binary.data(), binary.size()));
  ASSERT_EQ(restored.num_entries(), original.num_entries());
  const Dict::Node* de = Walk(restored.root(), "de");
  ASSERT(de != nullptr);
  ASSERT_EQ(de->entries[0].word, "的");
  ASSERT_EQ(de->entries[1].word, "得");
  ASSERT_EQ(de->entries[1].score, 124);
  ASSERT(de->entries[1].sentence_excluded);
}

TEST(dict, file_loader_builds_and_reuses_cache) {
  namespace fs = std::filesystem;
  const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
  fs::path source = fs::temp_directory_path() /
                    ("shouzibilu-dict-" + std::to_string(stamp) + ".dict.txt");
  fs::path cache = source;
  cache += ".npdict";
  {
    std::ofstream out(source);
    out << "de\t得:900\n";
  }
  Dict first;
  std::string error;
  ASSERT(naive_pinyin::LoadDictFile(&first, source.string(), cache.string(), &error));
  ASSERT(fs::exists(cache));
  Dict second;
  ASSERT(naive_pinyin::LoadDictFile(&second, source.string(), cache.string(), &error));
  ASSERT_EQ(second.num_entries(), 1u);
  ASSERT_EQ(Walk(second.root(), "de")->entries[0].word, "得");
  std::error_code ignored;
  fs::remove(source, ignored);
  fs::remove(cache, ignored);
}
