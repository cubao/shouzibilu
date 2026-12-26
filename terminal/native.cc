// GPL-3.0. Data sources and attribution: README.md, "数据来源与许可".
// Dictionary and grammar adapted from Wanxiang (CC BY 4.0).
#include "native.h"

extern "C" {
extern const char sz_dictionary[], sz_dictionary_end[];
extern const char sz_grammar[], sz_grammar_end[];
}

namespace szvim {
std::unique_ptr<Engine> BundledEngine(naive_pinyin::Config cfg, bool lm,
                                     const std::string& dictionary_path) {
  auto engine = std::make_unique<Engine>(std::move(cfg));
  if (dictionary_path.empty()) {
    if (!engine->LoadDict(sz_dictionary, sz_dictionary_end - sz_dictionary))
      throw std::runtime_error("invalid embedded dictionary");
  } else if (!engine->LoadDictFile(dictionary_path, dictionary_path + ".npdict")) {
    throw std::runtime_error("cannot load dictionary: " + dictionary_path);
  }
  if (lm) engine->LoadLm(sz_grammar, sz_grammar_end - sz_grammar);
  return engine;
}
}  // namespace szvim
