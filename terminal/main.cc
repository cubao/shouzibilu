// 手自笔录 · GPL-3.0. Parse settings before touching the terminal.
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <stdexcept>
#include <string>
#include <utility>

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
  --no-lm                   disable the bigram language model
  -h, --help                show this help

  Flags override SHOUZIBILU_SHUANGPIN and SHOUZIBILU_KEYBOARDLAYOUT.
  Use US QWERTY input for remapping. Pasted text is never translated.
  szvim --shuangpin xiaohe --layout dvorak-mod notes.txt
  szvim --export-layout qwerty > my-keys.json
  szvim --layout ./my-keys.json

  i/a/I/A/o/O insert, Esc normal, tap Control or Shift to switch language (F2 fallback).
  Space or 1-9 selects. Page with , . or [ ] or PgUp PgDn (no wrap).
  v character, V line, Ctrl+V block, gv reselect, * search selection, / ? search, n N next.
  ciw change word, . repeat last change, u undo, :set nu! toggle line numbers.
  :set noet / :set et literal Tab / spaces (ts=sw=4). :w [file] save, :q, :wq, :q! discard.
  GPL-3.0. Dictionary: msime-dictionary dict-v2.1.21.
  Bigram subset: Chinese Wikipedia contributors, CC BY-SA 4.0.)");
}

std::string Default(const char* name, const char* fallback) {
  auto value = std::getenv(name);
  return value && *value ? value : fallback;
}

int Start(int argc, char** argv) {
  bool english = false, vim = true, lm = true, flags = true;
  std::string path, output;
  auto scheme = Default("SHOUZIBILU_SHUANGPIN", "full");
  auto layout = Default("SHOUZIBILU_KEYBOARDLAYOUT", "qwerty");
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
      if (eq == arg.npos && i + 1 < argc && *argv[i + 1] && *argv[i + 1] != '-') return argv[++i];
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
      vim = false;
    else if (arg == "--no-lm")
      lm = false;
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
  if (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO))
    throw std::invalid_argument("an interactive terminal is required");
  auto engine = szvim::BundledEngine(std::move(config), lm);
  return szvim::Run(path, *engine, keys, english, vim);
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
