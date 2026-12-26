// 手自笔录 · GPL-3.0. Parse settings before touching the terminal.
#include <unistd.h>

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

#include "document.h"
#include "layout.h"
#include "native.h"
#include "shuangpin.h"

namespace {
void Help() {
  std::puts(R"(szvim [options] [--] [file]   UTF-8 editor with offline Chinese input

  --shuangpin NAME          full (全拼, default) or a double pinyin scheme)");
  for (const auto& scheme : naive_pinyin::ShuangpinSchemes())
    std::printf("                            %-12s %s\n", scheme.name.c_str(), scheme.label.c_str());
  std::puts(R"(  --ziranma                 shorthand for --shuangpin ziranma
  --full                    override a double pinyin default with full pinyin
  --keyboard-layout NAME    qwerty (default), dvorak, dvorak-mod (dvorak4tzx),
                            colemak (colmak), or a path to a JSON layout
  --keyboardlayout, --layout    aliases for --keyboard-layout
  --export-layout NAME [FILE]   write a built-in layout as JSON (default stdout)
  --export-keyboard-layout, --export-keyboardlayout   aliases for --export-layout
  --novim                    ordinary editor mode without Vim commands
  --english                 start Insert in English
  --punct STYLE              zh (default), tw (traditional) or en (English)
  --paging-keys KEYS         previous/next pairs, e.g. ',.[]' (default), '[]',
                            '-=', '<>' or none for PgUp/PgDn only
  --no-lm                   disable the Wanxiang language model
  --dict PATH               use an external complete dictionary, with an automatic cache
  --fuzzy PAIRS              enable pairs such as in/ing,an/ang (repeatable)
  --no-fuzzy                 disable all fuzzy pairs
  -h, --help                show this help

  Flags override SHOUZIBILU_SHUANGPIN, SHOUZIBILU_KEYBOARDLAYOUT,
  SHOUZIBILU_PUNCT_STYLE, SHOUZIBILU_PAGING_KEYS and SHOUZIBILU_FUZZY.
  PAIRS may be comma, space or semicolon separated (quote values containing
  spaces), with /, =, : or | between the two pinyin parts.
  Use US QWERTY input for remapping. Pasted text is never translated.
  szvim --shuangpin xiaohe --layout dvorak-mod notes.txt
  szvim --export-layout qwerty > my-keys.json
  szvim --layout ./my-keys.json

  i/a/I/A/o/O insert, Esc normal, tap Control or Shift to switch language (F2 fallback).
  Space or 1-9 selects. PgUp/PgDn always page candidates (no wrap).
  Type time-to-go and press Enter or Space for literal text when '-' is unbound.
  v character, V line, Ctrl+V block, gv reselect, * search selection, / ? search, n N next.
  ciw change word, . repeat last change, u undo, :set nu! toggle line numbers.
  :set noet / :set et literal Tab / spaces (ts=sw=4). :w [file] save, :q, :wq, :q! discard.
  :Te / :Le open the current document directory. In a directory: Enter open/expand,
  n new file, r rename, d delete, gt/gT switch tabs.
  GPL-3.0. Toneless dictionary and compact grammar adapted from Wanxiang Lite and LTS.
  Data by amzxyz and contributors, https://github.com/amzxyz/rime-wanxiang-data
  CC BY 4.0 https://creativecommons.org/licenses/by/4.0/)");
}

std::string Default(const char* name, const char* fallback) {
  auto value = std::getenv(name);
  return value && *value ? value : fallback;
}

void AddFuzzyPair(const std::string& token,
                  std::vector<std::pair<std::string, std::string>>* pairs,
                  std::unordered_set<std::string>* seen) {
  if (token.empty()) return;
  const size_t separator = token.find_first_of("/=:|");
  if (separator == std::string::npos || separator == 0 ||
      separator + 1 >= token.size() ||
      token.find_first_of("/=:|", separator + 1) != std::string::npos) {
    throw std::invalid_argument(
        "fuzzy pairs must look like in/ing,an/ang");
  }
  const std::string from = token.substr(0, separator);
  const std::string to = token.substr(separator + 1);
  for (char ch : from + to) {
    if (ch < 'a' || ch > 'z') {
      throw std::invalid_argument(
          "fuzzy pairs must contain lowercase ASCII pinyin");
    }
  }
  if (from == to) {
    throw std::invalid_argument("fuzzy pair sides must differ");
  }
  const std::string key = from + "\n" + to;
  const std::string reverse = to + "\n" + from;
  if (seen->insert(key).second && !seen->count(reverse)) {
    pairs->emplace_back(from, to);
  }
}

std::vector<std::pair<std::string, std::string>> ParseFuzzy(
    const std::string& spec) {
  std::vector<std::pair<std::string, std::string>> pairs;
  if (spec.empty() || spec == "none" || spec == "off" || spec == "0")
    return pairs;
  std::unordered_set<std::string> seen;
  std::string token;
  auto flush = [&] {
    if (!token.empty()) AddFuzzyPair(token, &pairs, &seen);
    token.clear();
  };
  for (char ch : spec) {
    if (ch == ',' || ch == ';' || std::isspace(static_cast<unsigned char>(ch)))
      flush();
    else
      token.push_back(ch);
  }
  flush();
  return pairs;
}

int Start(int argc, char** argv) {
  bool english = false, lm = true, flags = true;
  std::string path, output, dictionary;
  auto scheme = Default("SHOUZIBILU_SHUANGPIN", "full");
  auto layout = Default("SHOUZIBILU_KEYBOARDLAYOUT", "qwerty");
  szvim::Options options;
  options.punct = Default("SHOUZIBILU_PUNCT_STYLE", "zh");
  options.paging = Default("SHOUZIBILU_PAGING_KEYS", szvim::kDefaultPagingKeys);
  const std::string fuzzy_env = Default("SHOUZIBILU_FUZZY", "");
  std::vector<std::pair<std::string, std::string>> fuzzy;
  bool fuzzy_set = false;
  for (int i = 1; i < argc; ++i) {
    std::string arg = argv[i];
    if (!flags || arg.empty() || arg[0] != '-') {
      if (arg.empty() || !path.empty()) throw std::invalid_argument("expected one file");
      path = arg;
      continue;
    }
    auto eq = arg.find('=');
    auto option = arg.substr(0, eq);
    auto value = [&]() -> std::string {
      if (eq != arg.npos && eq + 1 < arg.size()) return arg.substr(eq + 1);
      if (eq == arg.npos && i + 1 < argc && *argv[i + 1] &&
          (*argv[i + 1] != '-' ||
           (option == "--paging-keys" && szvim::ValidPagingKeys(argv[i + 1]))))
        return argv[++i];
      throw std::invalid_argument("missing value for " + option);
    };
    if (arg == "-h" || arg == "--help") {
      Help();
      return 0;
    } else if (arg == "--")
      flags = false;
    else if (arg == "--english")
      english = true;
    else if (arg == "--novim")
      options.vim = false;
    else if (arg == "--no-lm")
      lm = false;
    else if (option == "--punct" || option == "--punct-style" || option == "--punctuation")
      options.punct = value();
    else if (option == "--paging-keys")
      options.paging = value();
    else if (option == "--dict" || option == "--dictionary")
      dictionary = value();
    else if (arg == "--no-fuzzy") {
      fuzzy.clear();
      fuzzy_set = true;
    }
    else if (option == "--fuzzy") {
      auto values = ParseFuzzy(value());
      if (!fuzzy_set) {
        fuzzy.clear();
        fuzzy_set = true;
      }
      fuzzy.insert(fuzzy.end(), values.begin(), values.end());
    }
    else if (arg == "--ziranma" || arg == "--full" || arg == "--quanpin")
      scheme = arg.substr(2);
    else if (option == "--shuangpin")
      scheme = value();
    else if (option == "--keyboard-layout" || option == "--keyboardlayout" || option == "--layout")
      layout = value();
    else if (option == "--export-layout" || option == "--export-keyboard-layout" ||
             option == "--export-keyboardlayout")
      output = value();
    else
      throw std::invalid_argument("unknown option: " + arg);
  }
  if (options.punct != "zh" && options.punct != "tw" && options.punct != "en")
    throw std::invalid_argument("punct style must be zh, tw or en");
  if (!szvim::ValidPagingKeys(options.paging))
    throw std::invalid_argument(
        "--paging-keys expects pairs of distinct ASCII symbols (except apostrophe and semicolon) or none");
  if (!fuzzy_set) fuzzy = ParseFuzzy(fuzzy_env);
  if (!output.empty()) {
    auto json = szvim::KeyboardLayout::Export(output);
    if (path.empty()) {
      if (std::puts(json.c_str()) < 0 || std::fflush(stdout)) throw std::runtime_error("write failed");
    } else {
      szvim::Document("").Write(szvim::Decode(json), path);
    }
    return 0;
  }
  auto keys = szvim::KeyboardLayout(layout);
  naive_pinyin::Config config;
  config.max_candidates = 50;
  config.shuangpin_map = naive_pinyin::ShuangpinMap(scheme);
  config.fuzzy = std::move(fuzzy);
  if (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO))
    throw std::invalid_argument("an interactive terminal is required");
  auto engine = szvim::BundledEngine(std::move(config), lm, dictionary);
  return szvim::Run(path, *engine, keys, english, options);
}
}  // namespace

int main(int argc, char** argv) {
  try {
    return Start(argc, argv);
  } catch (const std::invalid_argument& e) {
    std::fprintf(stderr, "szvim: %s. See --help.\n", e.what());
    return 2;
  } catch (const std::exception& e) {
    std::fprintf(stderr, "szvim: %s\n", e.what());
    return 1;
  }
}
