#include <naive_pinyin/c_api.h>

#include <cstdlib>
#include <string>

#include <naive_pinyin/naive_pinyin.h>

#include <yyjson.h>

#include "engine.h"
#include "shuangpin.h"

using naive_pinyin::Engine;
using naive_pinyin::EngineImpl;

const char* np_shuangpin_schemes() {
  static const std::string json = [] {
    yyjson_mut_doc* doc = yyjson_mut_doc_new(nullptr);
    yyjson_mut_val* list = yyjson_mut_arr(doc);
    yyjson_mut_doc_set_root(doc, list);
    for (const auto& s : naive_pinyin::ShuangpinSchemes()) {
      yyjson_mut_val* entry = yyjson_mut_arr_add_obj(doc, list);
      yyjson_mut_obj_add_str(doc, entry, "name", s.name.c_str());
      yyjson_mut_obj_add_str(doc, entry, "label", s.label.c_str());
      yyjson_mut_val* initials = yyjson_mut_obj_add_obj(doc, entry, "initials");
      // The strings in the scheme are static. Give the one-byte object keys
      // their own storage too, until the whole array has been serialized.
      for (const auto& [initial, key] : s.initials) {
        yyjson_mut_obj_add(initials, yyjson_mut_strncpy(doc, &key, 1),
                           yyjson_mut_str(doc, initial.c_str()));
      }
      yyjson_mut_val* finals = yyjson_mut_obj_add_obj(doc, entry, "finals");
      for (const auto& [final, key] : s.finals) {
        yyjson_mut_val* values = yyjson_mut_obj_getn(finals, &key, 1);
        if (!values) {
          values = yyjson_mut_arr(doc);
          yyjson_mut_obj_add(finals, yyjson_mut_strncpy(doc, &key, 1), values);
        }
        yyjson_mut_arr_add_str(doc, values, final.c_str());
      }
    }
    size_t length = 0;
    char* data = yyjson_mut_write(doc, YYJSON_WRITE_NOFLAG, &length);
    std::string result = data ? std::string(data, length) : "[]";
    std::free(data);
    yyjson_mut_doc_free(doc);
    return result;
  }();
  return json.c_str();
}

void* np_create(const char* config_json) {
  if (!config_json) return nullptr;
  auto engine = Engine::CreateFromJson(config_json);
  return engine.release();
}

int np_load_dict(void* ctx, const char* buf, int len) {
  if (!ctx || !buf || len <= 0) return 0;
  return static_cast<Engine*>(ctx)->LoadDict(buf, static_cast<size_t>(len))
             ? 1
             : 0;
}

int np_load_lm(void* ctx, const char* buf, int len) {
  if (!ctx) return 0;
  return static_cast<EngineImpl*>(ctx)->LoadLm(
      buf, len > 0 ? static_cast<size_t>(len) : 0);
}

const char* np_query(void* ctx, const char* input) {
  if (!ctx || !input) return nullptr;
  // wasm 单线程，JS 侧调用后立即拷贝，静态缓冲区安全。
  static std::string result;
  result = static_cast<Engine*>(ctx)->Query(input);
  return result.c_str();
}

const char* np_segment(void* ctx, const char* input) {
  if (!ctx || !input) return nullptr;
  static std::string result;
  result = static_cast<Engine*>(ctx)->Segment(input);
  return result.c_str();
}

void np_commit(void* ctx, const char* segments_json) {
  if (!ctx || !segments_json) return;
  static_cast<EngineImpl*>(ctx)->Commit(segments_json);
}

void np_learn_word(void* ctx, const char* key, const char* word) {
  if (!ctx || !key || !word) return;
  static_cast<EngineImpl*>(ctx)->LearnWord(key, word);
}

const char* np_dump_user(void* ctx) {
  if (!ctx) return nullptr;
  static std::string result;
  result = static_cast<EngineImpl*>(ctx)->DumpUser();
  return result.c_str();
}

void np_destroy(void* ctx) { delete static_cast<Engine*>(ctx); }
