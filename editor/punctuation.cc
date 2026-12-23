// GPL-3.0. Shared Chinese punctuation mapping for the editor and macOS input method.
#include "punctuation.h"

namespace szvim {
namespace {

Text One(char32_t ch) { return Text(1, ch); }

}  // namespace

Text PunctuationFor(char32_t ch, std::string_view style, bool& single_open,
                    bool& double_open) {
  if (style == "en") return One(ch);
  if (ch == '\'') {
    single_open = !single_open;
    const char32_t pair[] = {style == "tw" ? U'『' : U'‘', style == "tw" ? U'』' : U'’'};
    return One(pair[single_open]);
  }
  if (ch == '"') {
    double_open = !double_open;
    const char32_t pair[] = {style == "tw" ? U'「' : U'“', style == "tw" ? U'」' : U'”'};
    return One(pair[double_open]);
  }

  // Follow the common US-keyboard Chinese IME conventions. `$` uses the
  // Chinese yuan sign, `^` is an ellipsis, and the backslash key is the
  // ideographic comma. Symbols without a dedicated Chinese punctuation
  // counterpart stay ASCII so text such as `#todo` remains unchanged.
  switch (ch) {
    case '`': return U"·";
    case '~': return U"～";
    case '!': return U"！";
    case '$': return U"￥";
    case '^': return U"……";
    case '(': return U"（";
    case ')': return U"）";
    case '_': return U"——";
    case '[': return U"【";
    case '{': return U"｛";
    case ']': return U"】";
    case '}': return U"｝";
    case '\\': return U"、";
    case '|': return U"｜";
    case ';': return U"；";
    case ':': return U"：";
    case ',': return U"，";
    case '<': return U"《";
    case '.': return U"。";
    case '>': return U"》";
    case '?': return U"？";
    default: return One(ch);
  }
}

}  // namespace szvim
