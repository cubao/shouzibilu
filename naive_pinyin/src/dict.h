// 词典：音节 key 的 trie + 候选列表
#pragma once

#include <memory>
#include <string>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace naive_pinyin {

struct DictEntry {
  std::string word;
  int score = 0;  // 0..1000，越高越常用
  bool sentence_excluded = false;  // v3: 分数尾随 !，仍允许直接选词
};

// 紧凑文本格式（每行）：
//   空格分隔拼音<TAB>词:分数,词:分数,...
// 如 "ni hao\t你好:758,尼号:490"
class Dict {
 public:
  struct Node {
    std::unordered_map<std::string, std::unique_ptr<Node>> children;
    std::vector<DictEntry> entries;  // 按分数降序
  };

  bool Load(const char* data, size_t size);

  // Load the compact, versioned binary form emitted by SerializeBinary.
  // Binary data is appended to the current trie, matching Load's semantics.
  bool LoadBinary(const char* data, size_t size);

  // Serialize the current trie into a compact, self-contained cache file.
  std::string SerializeBinary(uint64_t source_fingerprint = 0) const;

  // 添加/更新一个词条（用户自定义词）。key 为空格分隔音节串。
  void AddEntry(const std::string& key, const std::string& word, int score,
                bool sentence_excluded = false);

  // 是否已存在该 (key, word) 词条。
  bool HasEntry(const std::string& key, const std::string& word) const;

  const Node* root() const { return &root_; }
  int max_key_length() const { return max_key_length_; }
  size_t num_entries() const { return num_entries_; }

 private:
  Node root_;
  int max_key_length_ = 1;
  size_t num_entries_ = 0;
};

}  // namespace naive_pinyin
