#include "engine.h"

#include <nlohmann/json.hpp>

#include "matcher.h"
#include "syllable.h"

namespace naive_pinyin {

std::unique_ptr<Engine> Engine::CreateFromJson(const std::string& config_json,
                                               std::string* error) {
  try {
    Config cfg = Config::FromJson(config_json);
    return std::unique_ptr<Engine>(new EngineImpl(std::move(cfg)));
  } catch (const std::exception& e) {
    if (error) *error = e.what();
    return nullptr;
  }
}

EngineImpl::EngineImpl(Config config)
    : config_(std::move(config)), user_freq_(config_.user_boost) {}

bool EngineImpl::LoadDict(const char* data, size_t size) {
  if (!dict_.Load(data, size)) return false;
  // 用户自定义词并入词典（freq 直接作为 0..1000 的分数）。
  for (const UserWord& w : config_.user_words) {
    int score = static_cast<int>(w.freq);
    if (score < 0) score = 0;
    if (score > 1000) score = 1000;
    dict_.AddEntry(w.pinyin, w.word, score);
  }
  // 回传的调频叠加层：词典没有的 (key,word) 视为自造词注册进 trie。
  for (const UserFreqEntry& e : config_.user_freq) {
    if (!dict_.HasEntry(e.pinyin, e.word)) {
      dict_.AddEntry(e.pinyin, e.word, 500);
    }
  }
  user_freq_.Load(config_.user_freq);
  return true;
}

bool EngineImpl::LoadLm(const char* data, size_t size) {
  return bigram_.Load(data, size);
}

bool EngineImpl::LoadTrigram(const char* data, size_t size) {
  return trigram_.Load(data, size);
}

void EngineImpl::Commit(const std::string& segments_json) {
  nlohmann::json j;
  try {
    j = nlohmann::json::parse(segments_json);
  } catch (const nlohmann::json::exception&) {
    return;  // 静默忽略
  }
  if (!j.is_array()) return;
  for (const auto& seg : j) {
    if (!seg.contains("key") || !seg.at("key").is_string() ||
        !seg.contains("word") || !seg.at("word").is_string()) continue;
    user_freq_.Commit(seg.at("key").get<std::string>(),
                      seg.at("word").get<std::string>());
  }
}

void EngineImpl::LearnWord(const std::string& key, const std::string& word) {
  if (!dict_.HasEntry(key, word)) {
    dict_.AddEntry(key, word, 500);
  }
  user_freq_.Commit(key, word);
}

void EngineImpl::Commit(const MatchCandidate& candidate) {
  for (const auto& seg : candidate.segments) user_freq_.Commit(seg.first, seg.second);
}

std::vector<MatchCandidate> EngineImpl::Lookup(const std::string& input,
                                               bool opens_sentence) const {
  Matcher matcher(dict_, config_.fuzzy, config_.max_candidates,
                  config_.segment_penalty,
                  config_.shuangpin_map.empty() ? nullptr
                                                : &config_.shuangpin_map,
                  &user_freq_);
  auto options = config_.lattice;
  options.opens_sentence = opens_sentence;
  if (options.enabled && !bigram_.empty()) {
    matcher.SetLm(&bigram_, trigram_.empty() ? nullptr : &trigram_,
                  &options);
  }
  return matcher.Match(input);
}

bool EngineImpl::CanTypeSemicolon(const std::string& raw, size_t caret) const {
  if (!caret || caret > raw.size() || config_.shuangpin_map.empty()) return false;
  auto start = raw.rfind('\'', caret - 1) + 1;
  return (caret - start) % 2 && HasSemicolonFinal(raw[caret - 1]);
}

bool EngineImpl::HasSemicolonFinal(char initial) const {
  return config_.shuangpin_map.count(std::string{initial, ';'});
}

bool EngineImpl::ValidInput(const std::string& input) const {
  size_t start = 0;
  for (size_t i = 0; i < input.size(); ++i) {
    char ch = input[i];
    if (ch == '\'') {
      start = i + 1;
    } else if (ch < 'a' || ch > 'z') {
      if (ch != ';' || !((i - start) % 2) || !HasSemicolonFinal(input[i - 1])) return false;
    }
  }
  return true;
}

std::string EngineImpl::Query(const std::string& input) const {
  if (!ValidInput(input)) {
    return nlohmann::json{{"error", "invalid input: expected pinyin keys or syllable separator"},
                          {"input", input}}.dump();
  }

  nlohmann::json out;
  out["input"] = input;
  out["candidates"] = nlohmann::json::array();
  for (const MatchCandidate& c : Lookup(input)) {
    nlohmann::json segs = nlohmann::json::array();
    for (const auto& [key, word] : c.segments) {
      segs.push_back({{"key", key}, {"word", word}});
    }
    out["candidates"].push_back({
        {"text", c.text},
        {"consumed", c.consumed},
        {"score", c.score},
        {"segments", segs},
    });
  }
  return out.dump();
}

std::string EngineImpl::Segment(const std::string& input) const {
  if (!ValidInput(input)) {
    return nlohmann::json{{"error", "invalid input: expected pinyin keys or syllable separator"},
                          {"input", input}}.dump();
  }

  auto result = Split(input);
  return nlohmann::json{{"input", input}, {"boundaries", result.boundaries},
                        {"path", result.path}}.dump();
}

EngineImpl::Preedit EngineImpl::Split(const std::string& input) const {
  Segmentation seg = config_.shuangpin_map.empty()
                         ? SegmentFullPinyin(input)
                         : SegmentShuangpin(input, config_.shuangpin_map);

  // 组词光标站位：从 0 出发经音节边可达的所有位置（DAG 全边界），
  // 外加末尾本身（末尾可能有半截音节，够不成边）。
  const int n = seg.length;
  std::vector<bool> reach(n + 1, false);
  reach[0] = true;
  std::vector<int> stack = {0};
  while (!stack.empty()) {
    int u = stack.back();
    stack.pop_back();
    for (const SyllableEdge& e : seg.edges_from[u]) {
      if (!reach[e.end]) {
        reach[e.end] = true;
        stack.push_back(e.end);
      }
    }
  }

  Preedit out;
  for (int i = 0; i <= n; ++i) {
    if (reach[i]) out.boundaries.push_back(i);
  }
  if (!reach[n]) out.boundaries.push_back(n);

  // 主切分路径（preedit 分词显示用）：贪心最长边，落单字母/ apostrophe 自成一站。
  auto& path = out.path;
  path.push_back(0);
  for (int i = 0; i < n;) {
    if (seg.boundary[i]) {  // apostrophe：跳到其后
      path.push_back(i + 1);
      ++i;
      continue;
    }
    int best = -1;
    for (const SyllableEdge& e : seg.edges_from[i]) best = std::max(best, e.end);
    if (best <= i) {
      path.push_back(i + 1);  // 落单字母
      ++i;
    } else {
      path.push_back(best);
      i = best;
    }
  }
  return out;
}

}  // namespace naive_pinyin
