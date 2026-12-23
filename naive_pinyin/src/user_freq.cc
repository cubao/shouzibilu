#include "user_freq.h"

#include <algorithm>
#include <cstdlib>
#include <limits>

#include <yyjson.h>

namespace naive_pinyin {

namespace {
std::string Encode(const std::string& key, const std::string& word) {
  return key + "\t" + word;
}
}  // namespace

void UserFreq::Commit(const std::string& key, const std::string& word) {
  auto& count = counts_[Encode(key, word)];
  if (count < std::numeric_limits<int>::max()) ++count;
}

int UserFreq::Count(const std::string& key, const std::string& word) const {
  auto it = counts_.find(Encode(key, word));
  return it == counts_.end() ? 0 : it->second;
}

int UserFreq::Boost(const std::string& key, const std::string& word) const {
  int count = Count(key, word);
  if (count <= 0) return 0;
  long long boost = params_.first + (count - 1LL) * params_.inc;
  return static_cast<int>(std::min<long long>(boost, params_.max));
}

void UserFreq::Load(const std::vector<UserFreqEntry>& entries) {
  for (const auto& e : entries) {
    if (e.count > 0) counts_[Encode(e.pinyin, e.word)] = e.count;
  }
}

std::string UserFreq::Dump() const {
  yyjson_mut_doc* doc = yyjson_mut_doc_new(nullptr);
  yyjson_mut_val* out = yyjson_mut_arr(doc);
  yyjson_mut_doc_set_root(doc, out);
  for (const auto& [encoded, count] : counts_) {
    size_t tab = encoded.find('\t');
    yyjson_mut_val* entry = yyjson_mut_arr_add_obj(doc, out);
    yyjson_mut_obj_add_strncpy(doc, entry, "pinyin", encoded.data(), tab);
    yyjson_mut_obj_add_strncpy(doc, entry, "word", encoded.data() + tab + 1,
                               encoded.size() - tab - 1);
    yyjson_mut_obj_add_int(doc, entry, "count", count);
  }
  size_t length = 0;
  char* data = yyjson_mut_write(doc, YYJSON_WRITE_NOFLAG, &length);
  std::string result = data ? std::string(data, length) : "[]";
  std::free(data);
  yyjson_mut_doc_free(doc);
  return result;
}

}  // namespace naive_pinyin
