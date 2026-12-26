// Engine 实现（内部头）
#pragma once

#include "config.h"
#include "dict.h"
#include "grammar.h"
#include "matcher.h"
#include "user_freq.h"
#include <naive_pinyin/naive_pinyin.h>

namespace naive_pinyin {

class EngineImpl : public Engine {
 public:
  explicit EngineImpl(Config config);

  bool LoadDict(const char* data, size_t size) override;
  bool LoadDictFile(const std::string& path,
                   const std::string& cache_path = {}) override;
  std::string Query(const std::string& input) const override;
  std::string Segment(const std::string& input) const override;

  // 编辑器走类型化接口，C API 只在对外边界做一次 JSON 序列化。
  struct Preedit {
    std::vector<int> boundaries;
    std::vector<int> path;
  };
  bool CanTypeSemicolon(const std::string& raw, size_t caret) const;
  bool ValidInput(const std::string& input) const;
  Preedit Split(const std::string& input) const;
  std::vector<MatchCandidate> Lookup(const std::string& input,
                                     bool opens_sentence = false) const;
  void Commit(const MatchCandidate& candidate);

  // 加载万象搭配模型，失败时清空模型并退回 unigram DP。
  bool LoadLm(const char* data, size_t size);

  // 提交一个候选的分段（动态调频）。segments_json 形如
  // [{"key":"ni hao","word":"你好"}, ...]，解析失败静默忽略。
  void Commit(const std::string& segments_json);

  // 学习自造词：词典没有则注册（基础分 500），并记一次提交。
  void LearnWord(const std::string& key, const std::string& word);

  // 导出叠加层 JSON（持久化用）。
  std::string DumpUser() const { return user_freq_.Dump(); }

 protected:
  // A memory-constrained host may supply just the rows reachable by this
  // query. The returned trie only needs to live until Lookup returns.
  virtual const Dict& DictionaryFor(const std::string&) const { return dict_; }

 private:
  bool HasSemicolonFinal(char initial) const;
  Config config_;
  Dict dict_;
  UserFreq user_freq_;
  Grammar grammar_;
};

}  // namespace naive_pinyin
