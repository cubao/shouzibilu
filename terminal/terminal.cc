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
volatile sig_atomic_t stopping = 0, resized = 0;
void Stop(int sig) { stopping = sig; }
void Resize(int) { resized = 1; }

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
    // Alternate screen, bracketed paste, focus reporting, kitty flags 1+2+4+8+16.
    std::fputs("\033[?1049h\033[?2004h\033[?1004h\033[>31u", stdout);
    std::fflush(stdout);
  }
  ~Terminal() {
    std::fputs("\033[<u\033[?1004l\033[?2004l\033[0m\033[0 q\033[?25h\033[?1049l", stdout);
    std::fflush(stdout);
    tcsetattr(STDIN_FILENO, TCSANOW, &original);
    for (int i = 0; i < 4; ++i) sigaction(signals[i], &old[i], nullptr);
  }
};

void Save(Document& file, const Editor& e, Text& message, const std::string& destination = "") {
  file.Write(e.text(), destination);
  message = U"Written " + Decode(file.path());
}

bool Execute(View command, Document& file, const Editor& e, Text& message) {
  auto i = command.find(' ');
  View word = command.substr(0, i);
  auto arg = i == View::npos ? i : command.find_first_not_of(' ', i);
  if (word == U":q!") return true;
  if (word == U":q") {
    if (file.saved() == e.text()) return true;
    message = U"Unsaved changes. :w to save, :q! to discard";
  } else if (word == U":w" || word == U":wq" || word == U":x") {
    Save(file, e, message, arg == View::npos ? "" : Encode(command.substr(arg)));
    return word != U":w";
  } else if (word.size() > 1)
    message = U"Unknown command. Use :set, :w, :q, :q! or :wq";
  return false;
}

}  // namespace

int Run(const std::string& path, Engine& engine, const KeyboardLayout& layout, bool english,
        bool vim) {
  DisplayLocale locale;
  Document file(path);
  Editor e(file.saved(), english);
  if (!vim) {
    Options options;
    options.vim = false;
    e.Configure(options);
  }
  Terminal terminal;
  Keyboard keyboard(layout);
  Screen screen;
  Text message;
  bool quit = false;
  e.SetFileCommandHandler([&](View command) { quit = Execute(command, file, e, message); });
  bool dirty = true;
  bool discard_exit = false;
  while (!stopping) {
    if (dirty || resized) {
      resized = 0;
      screen.Draw(e, file, message);
    }
    auto event = keyboard.Read(e.mode() == Mode::Insert || e.mode() == Mode::Search);
    if (event.key == "EOF") return 1;
    dirty = !event.key.empty();  // no redraw on modifier presses / key releases
    if (!dirty) continue;
    message.clear();
    if (!vim && (event.key == "Ctrl+S" || event.key == "Command+S" ||
                 event.key == "Ctrl+X" || event.key == "Command+X")) {
      try {
        if (event.key == "Ctrl+S" || event.key == "Command+S") {
          Save(file, e, message);
          discard_exit = false;
        } else if (!e.composition().raw.empty()) {
          message = U"Finish the current input before exiting";
          discard_exit = false;
        } else if (file.saved() == e.text()) {
          return 0;
        } else if (discard_exit) {
          return 0;
        } else {
          discard_exit = true;
          message = U"Unsaved changes. Save with Ctrl/Cmd+S, or press Ctrl/Cmd+X again to discard";
        }
      } catch (const std::exception& err) {
        message = Decode(err.what());
        discard_exit = false;
      }
      continue;
    }
    discard_exit = false;
    try {
      if (event.key == "Paste")
        e.Paste(Decode(event.paste));
      else
        e.Key(event.key, engine);
      if (quit) return 0;
    } catch (const std::exception& err) {
      message = Decode(err.what());
    }
  }
  return 128 + stopping;
}
}  // namespace szvim
