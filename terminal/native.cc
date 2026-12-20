// GPL-3.0. Data sources and attribution: README.md, "数据来源与许可".
// Bigram subset derived from Chinese Wikipedia contributors (CC BY-SA 4.0).
#include "native.h"

extern "C" {
extern const char sz_dictionary[], sz_dictionary_end[];
extern const char sz_bigram[], sz_bigram_end[];
}

namespace szvim {
std::unique_ptr<Engine> BundledEngine(naive_pinyin::Config cfg, bool lm) {
  auto engine = std::make_unique<Engine>(std::move(cfg));
  if (!engine->LoadDict(sz_dictionary, sz_dictionary_end - sz_dictionary))
    throw std::runtime_error("invalid embedded dictionary");
  if (lm) engine->LoadLm(sz_bigram, sz_bigram_end - sz_bigram);
  return engine;
}
}  // namespace szvim
