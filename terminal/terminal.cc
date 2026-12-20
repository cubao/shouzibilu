// 手自笔录 · GPL-3.0. POSIX front end. No shell commands or external IME.
#include <locale.h>
#include <termios.h>
#include <unistd.h>

#ifdef __APPLE__
#include <xlocale.h>
#endif

#include <csignal>
#include <cstdio>
#include <cwchar>
#include <utility>

#include "keyboard.h"
#include "native.h"
#include "screen.h"

namespace szvim {
namespace {
constexpr auto help = R"(szvim [--english] [--ziranma] [--no-lm] [--] [file]
  UTF-8 text, built-in full pinyin (or --ziranma double pinyin).
  i/a/I/A/o/O insert, Esc cancel/normal, Shift tap or Ctrl+Space toggle.
  v select, * search selection, / ? search, n N repeat, u undo.
  :w [file] save, :q quit, :wq save & quit, :q! discard.
  GPL-3.0. Dictionary: msime-dictionary dict-v2.1.21.
  Bigram subset: Chinese Wikipedia contributors, CC BY-SA 4.0.
)";

volatile sig_atomic_t stopping = 0;
void Stop(int sig) { stopping = sig; }
void Resize(int) {}

// wcwidth returns -1 for all Chinese characters under LC_ALL=C. Choose
// a UTF-8 locale for this thread only, then restore the embedding host.
struct DisplayLocale {
  locale_t locale = nullptr;
  locale_t previous = nullptr;
  DisplayLocale() {
    for (auto name : {"", "C.UTF-8", "en_US.UTF-8", "UTF-8"}) {
      locale = newlocale(LC_CTYPE_MASK, name, nullptr);
      if (!locale) continue;
      previous = uselocale(locale);
      if (previous && wcwidth(L'你') == 2) return;
      if (previous) uselocale(previous);
      freelocale(locale);
      locale = nullptr;
    }
  }
  ~DisplayLocale() {
    if (!locale) return;
    uselocale(previous);
    freelocale(locale);
  }
};

struct Terminal {
  termios original{};
  struct sigaction old[4]{};
  int signals[4] = {SIGHUP, SIGINT, SIGTERM, SIGWINCH};

  Terminal() {
    if (tcgetattr(STDIN_FILENO, &original) != 0) throw std::runtime_error("tcgetattr failed");
    auto raw = original;
    cfmakeraw(&raw);
    raw.c_cc[VMIN] = 1;
    raw.c_cc[VTIME] = 0;
    if (tcsetattr(STDIN_FILENO, TCSANOW, &raw) != 0) throw std::runtime_error("tcsetattr failed");
    stopping = 0;
    for (int i = 0; i < 4; ++i) {
      struct sigaction action{};
      sigemptyset(&action.sa_mask);
      action.sa_handler = signals[i] == SIGWINCH ? Resize : Stop;
      sigaction(signals[i], &action, &old[i]);
    }
    // Alternate screen, bracketed paste, push kitty protocol flags 1+2+4+8+16.
    std::fputs("\033[?1049h\033[?2004h\033[>31u", stdout);
    std::fflush(stdout);
  }
  ~Terminal() {
    std::fputs("\033[<u\033[?2004l\033[0m\033[0 q\033[?25h\033[?1049l", stdout);
    std::fflush(stdout);
    tcsetattr(STDIN_FILENO, TCSANOW, &original);
    for (int i = 0; i < 4; ++i) sigaction(signals[i], &old[i], nullptr);
  }
};

bool Execute(View command, Document& file, const Editor& e, Text& message) {
  auto i = command.find(' ');
  View word = command.substr(0, i);
  auto arg = i == View::npos ? i : command.find_first_not_of(' ', i);
  if (word == U":q!") return true;
  if (word == U":q") {
    if (file.saved() == e.text()) return true;
    message = U"Unsaved changes. :w to save, :q! to discard";
  } else if (word == U":w" || word == U":wq" || word == U":x") {
    file.Write(e.text(), arg == View::npos ? "" : Encode(command.substr(arg)));
    message = U"Written " + Decode(file.path());
    return word != U":w";
  } else if (word.size() > 1)
    message = U"Unknown command. Use :w, :q, :q! or :wq";
  return false;
}

int Edit(Document& file, Engine& engine, bool english) {
  Editor e(file.saved(), english);
  Terminal terminal;
  Keyboard keyboard;
  Screen screen;
  Text command, message;
  while (!stopping) {
    screen.Draw(e, file, command, message);
    auto event = keyboard.Read();
    if (event.key == "EOF") return 1;
    if (event.key.empty()) continue;
    message.clear();
    try {
      if (!command.empty()) {
        if (event.key == "Escape")
          command.clear();
        else if (event.key == "Backspace")
          command.pop_back();
        else if (event.key == "Enter") {
          auto cmd = std::exchange(command, {});
          if (Execute(cmd, file, e, message)) return 0;
        } else if (event.key == "Paste") {
          if (event.paste.find_first_of("\r\n") == std::string::npos)
            command += Decode(event.paste);
        } else {
          auto ch = Decode(event.key);
          if (ch.size() == 1) command += ch;
        }
      } else if (event.key == ":" && e.mode() == Mode::Normal && !e.pending()) {
        command = U":";
      } else if (event.key == "Paste") {
        if (!event.paste.empty()) e.Paste(Decode(event.paste));
      } else
        e.Key(event.key, engine);
    } catch (const std::exception& err) {
      message = Decode(err.what());
    }
  }
  return 128 + stopping;
}
}  // namespace

int Run(const std::vector<std::string>& args) {
  bool english = false, ziranma = false, lm = true, flags = true;
  std::string path;
  for (const auto& arg : args) {
    if (flags && (arg == "--help" || arg == "-h")) {
      std::fputs(help, stdout);
      return 0;
    }
    if (flags && arg == "--")
      flags = false;
    else if (flags && arg == "--english")
      english = true;
    else if (flags && arg == "--ziranma")
      ziranma = true;
    else if (flags && arg == "--no-lm")
      lm = false;
    else if ((flags && arg.find('-') == 0) || !path.empty()) {
      std::fputs(help, stderr);
      return 2;
    } else
      path = arg;
  }
  if (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO)) {
    std::fputs("szvim requires an interactive terminal. See --help.\n", stderr);
    return 2;
  }
  try {
    DisplayLocale locale;
    Document file(path);
    auto engine = BundledEngine(R"({"max_candidates":50})", ziranma, lm);
    return Edit(file, *engine, english);
  } catch (const std::exception& err) {
    std::fprintf(stderr, "szvim: %s\n", err.what());
    return 1;
  }
}
}  // namespace szvim
