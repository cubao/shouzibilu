// GPL-3.0
#pragma once

#include "editor.h"

namespace szvim {
class KeyboardLayout;
std::unique_ptr<Engine> BundledEngine(naive_pinyin::Config config, bool lm,
                                     const std::string& dictionary_path = {});
int Run(const std::string& path, Engine& engine, const KeyboardLayout& layout, bool english,
        bool vim = true, const std::string& punct = "zh");
}  // namespace szvim
