#include "config.h"

#include "shuangpin.h"

#include <cmath>
#include <limits>
#include <stdexcept>
#include <string>

#include <yyjson.h>

namespace naive_pinyin {
namespace {

struct DocGuard {
  yyjson_doc* doc = nullptr;
  ~DocGuard() {
    if (doc) yyjson_doc_free(doc);
  }
};

const yyjson_val* Field(const yyjson_val* object, const char* name) {
  return object && yyjson_is_obj(object) ? yyjson_obj_get(object, name) : nullptr;
}

std::string StringValue(const yyjson_val* value, const char* field) {
  if (!value || !yyjson_is_str(value))
    throw std::runtime_error(std::string(field) + " must be a string");
  return yyjson_get_str(value);
}

bool BoolValue(const yyjson_val* value, const char* field) {
  if (!value || !yyjson_is_bool(value))
    throw std::runtime_error(std::string(field) + " must be a boolean");
  return yyjson_get_bool(value);
}

double NumberValue(const yyjson_val* value, const char* field) {
  if (!value || !yyjson_is_num(value))
    throw std::runtime_error(std::string(field) + " must be a number");
  const double result = yyjson_get_num(value);
  if (!std::isfinite(result))
    throw std::runtime_error(std::string(field) + " must be a finite number");
  return result;
}

int IntValue(const yyjson_val* value, const char* field) {
  const double result = NumberValue(value, field);
  if (result < static_cast<double>(std::numeric_limits<int>::min()) ||
      result > static_cast<double>(std::numeric_limits<int>::max()) ||
      std::trunc(result) != result)
    throw std::runtime_error(std::string(field) + " must be an integer");
  return static_cast<int>(result);
}

void ParseFuzzy(const yyjson_val* value, Config* cfg) {
  if (!yyjson_is_arr(value)) throw std::runtime_error("fuzzy must be an array");
  yyjson_arr_iter iter = yyjson_arr_iter_with(value);
  yyjson_val* pair = nullptr;
  while ((pair = yyjson_arr_iter_next(&iter))) {
    if (!yyjson_is_arr(pair) || yyjson_arr_size(pair) != 2)
      throw std::runtime_error("fuzzy entries must be [from, to] pairs");
    const std::string from = StringValue(yyjson_arr_get(pair, 0), "fuzzy source");
    const std::string to = StringValue(yyjson_arr_get(pair, 1), "fuzzy target");
    auto valid_part = [](const std::string& part) {
      if (part.empty()) return false;
      for (char ch : part) {
        if (ch < 'a' || ch > 'z') return false;
      }
      return true;
    };
    if (!valid_part(from) || !valid_part(to) || from == to)
      throw std::runtime_error(
          "fuzzy pair sides must be different lowercase pinyin parts");
    cfg->fuzzy.emplace_back(from, to);
  }
}

void ParseUserWords(const yyjson_val* value, Config* cfg) {
  if (!yyjson_is_arr(value)) throw std::runtime_error("user_words must be an array");
  yyjson_arr_iter iter = yyjson_arr_iter_with(value);
  yyjson_val* entry = nullptr;
  while ((entry = yyjson_arr_iter_next(&iter))) {
    if (!yyjson_is_obj(entry)) throw std::runtime_error("user_words entries must be objects");
    UserWord word;
    word.pinyin = StringValue(Field(entry, "pinyin"), "user_words.pinyin");
    word.word = StringValue(Field(entry, "word"), "user_words.word");
    if (const auto* freq = Field(entry, "freq")) word.freq = NumberValue(freq, "user_words.freq");
    cfg->user_words.push_back(std::move(word));
  }
}

void ParseUserFreq(const yyjson_val* value, Config* cfg) {
  if (!yyjson_is_arr(value)) throw std::runtime_error("user_freq must be an array");
  yyjson_arr_iter iter = yyjson_arr_iter_with(value);
  yyjson_val* entry = nullptr;
  while ((entry = yyjson_arr_iter_next(&iter))) {
    if (!yyjson_is_obj(entry)) throw std::runtime_error("user_freq entries must be objects");
    UserFreqEntry freq;
    freq.pinyin = StringValue(Field(entry, "pinyin"), "user_freq.pinyin");
    freq.word = StringValue(Field(entry, "word"), "user_freq.word");
    if (const auto* count = Field(entry, "count")) freq.count = IntValue(count, "user_freq.count");
    cfg->user_freq.push_back(std::move(freq));
  }
}

void ParseUserBoost(const yyjson_val* value, Config* cfg) {
  if (!yyjson_is_obj(value)) throw std::runtime_error("user_boost must be an object");
  if (const auto* first = Field(value, "first"))
    cfg->user_boost.first = IntValue(first, "user_boost.first");
  if (const auto* inc = Field(value, "inc"))
    cfg->user_boost.inc = IntValue(inc, "user_boost.inc");
  if (const auto* max = Field(value, "max"))
    cfg->user_boost.max = IntValue(max, "user_boost.max");
  if (cfg->user_boost.first < 0 || cfg->user_boost.inc < 0 || cfg->user_boost.max < 0)
    throw std::runtime_error("user_boost values must be non-negative");
}

void ParseLattice(const yyjson_val* value, Config* cfg) {
  if (yyjson_is_bool(value)) {
    cfg->lattice.enabled = yyjson_get_bool(value);
    return;
  }
  if (!yyjson_is_obj(value)) throw std::runtime_error("lattice must be a boolean or an object");
  auto set_bool = [&](const char* name, bool* target) {
    if (const auto* field = Field(value, name)) *target = BoolValue(field, name);
  };
  auto set_int = [&](const char* name, int* target) {
    if (const auto* field = Field(value, name)) *target = IntValue(field, name);
  };
  auto set_real = [&](const char* name, double* target) {
    if (const auto* field = Field(value, name)) *target = NumberValue(field, name);
  };
  set_bool("enabled", &cfg->lattice.enabled);
  set_int("beam", &cfg->lattice.beam);
  set_int("nbest", &cfg->lattice.nbest);
  set_int("max_entries_per_edge", &cfg->lattice.max_entries_per_edge);
  set_int("max_alternates", &cfg->lattice.max_alternates);
  set_real("bigram_weight", &cfg->lattice.bigram_weight);
  set_real("trigram_weight", &cfg->lattice.trigram_weight);
  set_real("phrase_bonus", &cfg->lattice.phrase_bonus);
  set_real("unigram_char_span", &cfg->lattice.unigram_char_span);
  set_real("unigram_char_floor", &cfg->lattice.unigram_char_floor);
  set_real("unigram_phrase_span", &cfg->lattice.unigram_phrase_span);
  set_real("personal_weight", &cfg->lattice.personal_weight);
  set_real("personal_max", &cfg->lattice.personal_max);
  if (cfg->lattice.beam <= 0 || cfg->lattice.nbest <= 0 ||
      cfg->lattice.max_entries_per_edge <= 0 || cfg->lattice.max_alternates < 0) {
    throw std::runtime_error(
        "lattice beam/nbest/max_entries_per_edge must be positive, "
        "max_alternates non-negative");
  }
}

}  // namespace

Config Config::FromJson(const std::string& json_str) {
  DocGuard guard;
  guard.doc = yyjson_read(json_str.data(), json_str.size(), 0);
  if (!guard.doc) throw std::runtime_error("invalid config json");
  const yyjson_val* root = yyjson_doc_get_root(guard.doc);
  if (!yyjson_is_obj(root)) throw std::runtime_error("config json must be an object");

  Config cfg;
  if (const auto* sp = Field(root, "shuangpin")) {
    if (yyjson_is_str(sp)) {
      cfg.shuangpin_map = ShuangpinMap(yyjson_get_str(sp));
    } else if (yyjson_is_obj(sp)) {
      if (const auto* map = Field(sp, "map")) {
        if (!yyjson_is_obj(map)) throw std::runtime_error("shuangpin.map must be an object");
        yyjson_obj_iter iter = yyjson_obj_iter_with(map);
        yyjson_val* key = nullptr;
        while ((key = yyjson_obj_iter_next(&iter))) {
          const auto* val = yyjson_obj_iter_get_val(key);
          cfg.shuangpin_map[yyjson_get_str(key)] = StringValue(val, "shuangpin.map value");
        }
      }
    }
  }
  if (const auto* fuzzy = Field(root, "fuzzy")) ParseFuzzy(fuzzy, &cfg);
  if (const auto* max = Field(root, "max_candidates")) {
    cfg.max_candidates = IntValue(max, "max_candidates");
    if (cfg.max_candidates <= 0) throw std::runtime_error("max_candidates must be positive");
  }
  if (const auto* penalty = Field(root, "segment_penalty")) {
    cfg.segment_penalty = IntValue(penalty, "segment_penalty");
    if (cfg.segment_penalty < 0)
      throw std::runtime_error("segment_penalty must be non-negative");
  }
  if (const auto* words = Field(root, "user_words")) ParseUserWords(words, &cfg);
  if (const auto* boost = Field(root, "user_boost")) ParseUserBoost(boost, &cfg);
  if (const auto* freq = Field(root, "user_freq")) ParseUserFreq(freq, &cfg);
  if (const auto* lattice = Field(root, "lattice")) ParseLattice(lattice, &cfg);
  return cfg;
}

}  // namespace naive_pinyin
