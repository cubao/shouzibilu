#include "engine.h"

#include <algorithm>
#include <cstdlib>

#include <yyjson.h>

#include "matcher.h"
#include "syllable.h"
#include "dict_file.h"

namespace naive_pinyin {

namespace {

std::string WriteJson(yyjson_mut_doc* doc) {
  if (!doc) return "{}";
  size_t length = 0;
  char* data = yyjson_mut_write(doc, YYJSON_WRITE_NOFLAG, &length);
  std::string result = data ? std::string(data, length) : "{}";
  std::free(data);
  yyjson_mut_doc_free(doc);
  return result;
}

std::string ErrorJson(const std::string& input) {
  yyjson_mut_doc* doc = yyjson_mut_doc_new(nullptr);
  yyjson_mut_val* root = yyjson_mut_obj(doc);
  yyjson_mut_doc_set_root(doc, root);
  yyjson_mut_obj_add_str(doc, root, "error",
                         "invalid input: expected pinyin keys or syllable separator");
  yyjson_mut_obj_add_strncpy(doc, root, "input", input.data(), input.size());
  return WriteJson(doc);
}

}  // namespace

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

bool EngineImpl::LoadDictFile(const std::string& path,
                              const std::string& cache_path) {
  if (!::naive_pinyin::LoadDictFile(&dict_, path, cache_path, nullptr)) return false;
  // Keep file loading equivalent to LoadDict, including configured words and
  // restored user-frequency entries.
  for (const UserWord& w : config_.user_words) {
    int score = static_cast<int>(w.freq);
    score = std::clamp(score, 0, 1000);
    dict_.AddEntry(w.pinyin, w.word, score);
  }
  for (const UserFreqEntry& e : config_.user_freq) {
    if (!dict_.HasEntry(e.pinyin, e.word)) dict_.AddEntry(e.pinyin, e.word, 500);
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
  yyjson_doc* doc = yyjson_read(segments_json.data(), segments_json.size(), 0);
  if (!doc) return;  // 静默忽略
  yyjson_val* root = yyjson_doc_get_root(doc);
  if (yyjson_is_arr(root)) {
    yyjson_arr_iter iter = yyjson_arr_iter_with(root);
    yyjson_val* seg = nullptr;
    while ((seg = yyjson_arr_iter_next(&iter))) {
      yyjson_val* key = yyjson_obj_get(seg, "key");
      yyjson_val* word = yyjson_obj_get(seg, "word");
      if (yyjson_is_str(key) && yyjson_is_str(word))
        user_freq_.Commit(yyjson_get_str(key), yyjson_get_str(word));
    }
  }
  yyjson_doc_free(doc);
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
    return ErrorJson(input);
  }

  yyjson_mut_doc* doc = yyjson_mut_doc_new(nullptr);
  yyjson_mut_val* out = yyjson_mut_obj(doc);
  yyjson_mut_doc_set_root(doc, out);
  yyjson_mut_obj_add_strncpy(doc, out, "input", input.data(), input.size());
  yyjson_mut_val* candidates = yyjson_mut_obj_add_arr(doc, out, "candidates");
  for (const MatchCandidate& c : Lookup(input)) {
    yyjson_mut_val* candidate = yyjson_mut_arr_add_obj(doc, candidates);
    yyjson_mut_obj_add_strncpy(doc, candidate, "text", c.text.data(), c.text.size());
    yyjson_mut_obj_add_int(doc, candidate, "consumed", c.consumed);
    yyjson_mut_obj_add_real(doc, candidate, "score", c.score);
    yyjson_mut_val* segs = yyjson_mut_obj_add_arr(doc, candidate, "segments");
    for (const auto& [key, word] : c.segments) {
      yyjson_mut_val* segment = yyjson_mut_arr_add_obj(doc, segs);
      yyjson_mut_obj_add_strncpy(doc, segment, "key", key.data(), key.size());
      yyjson_mut_obj_add_strncpy(doc, segment, "word", word.data(), word.size());
    }
  }
  return WriteJson(doc);
}

std::string EngineImpl::Segment(const std::string& input) const {
  if (!ValidInput(input)) {
    return ErrorJson(input);
  }

  auto result = Split(input);
  yyjson_mut_doc* doc = yyjson_mut_doc_new(nullptr);
  yyjson_mut_val* out = yyjson_mut_obj(doc);
  yyjson_mut_doc_set_root(doc, out);
  yyjson_mut_obj_add_strncpy(doc, out, "input", input.data(), input.size());
  yyjson_mut_val* boundaries = yyjson_mut_obj_add_arr(doc, out, "boundaries");
  for (int boundary : result.boundaries) yyjson_mut_arr_add_int(doc, boundaries, boundary);
  yyjson_mut_val* path = yyjson_mut_obj_add_arr(doc, out, "path");
  for (int index : result.path) yyjson_mut_arr_add_int(doc, path, index);
  return WriteJson(doc);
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
