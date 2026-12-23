// GPL-3.0. Shared Chinese punctuation mapping for the editor and macOS input method.
#pragma once

#include <string_view>

#include "utf8.h"

namespace szvim {

// Map one US keyboard punctuation key according to the requested style.
// Quote state is kept by the caller so each input session can preserve it.
Text PunctuationFor(char32_t ch, std::string_view style, bool& single_open,
                    bool& double_open);

}  // namespace szvim
