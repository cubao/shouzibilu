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
#include <filesystem>
#include <memory>
#include <vector>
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

namespace fs = std::filesystem;

void Save(Document& file, const Editor& e, Text& message, const std::string& destination = "") {
  file.Write(e.text(), destination);
  message = U"Written " + Decode(file.path());
}

struct Buffer {
  std::unique_ptr<Document> file;
  std::unique_ptr<Editor> editor;
  std::unique_ptr<DirectoryView> directory;
  Text message;
  bool IsDirectory() const { return directory != nullptr; }
};

class Workspace {
 public:
  Workspace(const std::string& path, bool english, bool vim, std::string punct)
      : english_(english), vim_(vim), punct_(std::move(punct)) {
    std::error_code ec;
    if (!path.empty() && fs::is_directory(path, ec))
      AddDirectory(path);
    else
      AddFile(path);
  }

  Buffer& Current() { return *tabs_[active_]; }
  const Buffer& Current() const { return *tabs_[active_]; }
  size_t active() const { return active_; }
  size_t size() const { return tabs_.size(); }
  bool quit() const { return quit_; }
  void Quit() { quit_ = true; }

  void Attach(Buffer* buffer) {
    if (!buffer->editor) return;
    buffer->editor->SetFileCommandHandler([this, buffer](View command) {
      Execute(buffer, command);
    });
    buffer->editor->SetTabHandler([this, buffer](bool forward) {
      if (tabs_[active_].get() == buffer) Switch(forward);
    });
  }

  void AddFile(const std::string& path) {
    auto buffer = std::make_unique<Buffer>();
    buffer->file = std::make_unique<Document>(path);
    buffer->editor = std::make_unique<Editor>(buffer->file->saved(), english_);
    Configure(*buffer->editor);
    Buffer* raw = buffer.get();
    tabs_.push_back(std::move(buffer));
    Attach(raw);
  }

  void AddDirectory(const std::string& path) {
    auto buffer = std::make_unique<Buffer>();
    buffer->directory = std::make_unique<DirectoryView>(path);
    tabs_.push_back(std::move(buffer));
    active_ = tabs_.size() - 1;
  }

  void Switch(bool forward) {
    if (tabs_.size() < 2) {
      Current().message = U"Only one tab";
      return;
    }
    if (forward)
      active_ = (active_ + 1) % tabs_.size();
    else
      active_ = (active_ + tabs_.size() - 1) % tabs_.size();
  }

  void CloseCurrent(bool force) {
    auto& buffer = Current();
    if (!force && buffer.editor && buffer.file->saved() != buffer.editor->text()) {
      buffer.message = U"Unsaved changes. :w to save, :q! to discard";
      return;
    }
    tabs_.erase(tabs_.begin() + active_);
    if (tabs_.empty()) {
      quit_ = true;
      return;
    }
    if (active_ >= tabs_.size()) active_ = tabs_.size() - 1;
  }

  void Open(const std::string& path) {
    std::error_code ec;
    if (fs::is_directory(path, ec)) {
      Current().message.clear();
      Current().directory = std::make_unique<DirectoryView>(path);
      Current().file.reset();
      Current().editor.reset();
      return;
    }
    auto buffer = std::make_unique<Buffer>();
    buffer->file = std::make_unique<Document>(path);
    buffer->editor = std::make_unique<Editor>(buffer->file->saved(), english_);
    Configure(*buffer->editor);
    Buffer* raw = buffer.get();
    tabs_[active_] = std::move(buffer);
    Attach(raw);
  }

  DirectoryView::Action DirectoryKey(const std::string& key, std::string* path) {
    auto action = Current().directory->Key(key, path);
    if (action == DirectoryView::Action::NextTab) Switch(true);
    else if (action == DirectoryView::Action::PreviousTab) Switch(false);
    else if (action == DirectoryView::Action::Open && path) Open(*path);
    else if (action == DirectoryView::Action::Quit) quit_ = true;
    return action;
  }

 private:
  void Configure(Editor& editor) {
    Options options = editor.options();
    options.vim = vim_;
    options.punct = punct_;
    editor.Configure(std::move(options));
  }

  std::string CurrentDirectory(const Buffer& buffer) const {
    if (!buffer.IsDirectory() && buffer.file && !buffer.file->path().empty()) {
      std::error_code ec;
      auto absolute = fs::absolute(buffer.file->path(), ec);
      if (!ec) return absolute.parent_path().string();
    }
    if (buffer.directory) return buffer.directory->root().string();
    return fs::current_path().string();
  }

  void Execute(Buffer* buffer, View command) {
    auto i = command.find(' ');
    View word = command.substr(0, i);
    auto arg = i == View::npos ? i : command.find_first_not_of(' ', i);
    try {
      if (word == U":q!" || word == U":qa!") {
        CloseCurrent(true);
      } else if (word == U":q" || word == U":qa") {
        CloseCurrent(false);
      } else if (word == U":Te" || word == U":Le" || word == U":Texplore" ||
                 word == U":Lexplore") {
        AddDirectory(CurrentDirectory(*buffer));
      } else if (word == U":w" || word == U":wq" || word == U":x") {
        if (!buffer->editor) {
          buffer->message = U"Directory view cannot be written";
        } else {
          Save(*buffer->file, *buffer->editor, buffer->message,
               arg == View::npos ? "" : Encode(command.substr(arg)));
          if (word != U":w") CloseCurrent(false);
        }
      } else if (word == U":e" || word == U":edit") {
        if (arg == View::npos) throw std::runtime_error("Missing file name");
        Open(Encode(command.substr(arg)));
      } else if (word.size() > 1) {
        buffer->message = U"Unknown command. Use :Te, :Le, :w, :q, :q! or :wq";
      }
    } catch (const std::exception& error) {
      buffer->message = Decode(error.what());
    }
  }

  bool english_ = false, vim_ = true, quit_ = false;
  std::string punct_ = "zh";
  std::vector<std::unique_ptr<Buffer>> tabs_;
  size_t active_ = 0;
};

}  // namespace

int Run(const std::string& path, Engine& engine, const KeyboardLayout& layout, bool english,
        bool vim, const std::string& punct) {
  DisplayLocale locale;
  Workspace workspace(path, english, vim, punct);
  Terminal terminal;
  Keyboard keyboard(layout);
  Screen screen;
  bool dirty = true;
  bool discard_exit = false;
  size_t drawn_tab = static_cast<size_t>(-1);
  while (!stopping && !workspace.quit()) {
    auto& buffer = workspace.Current();
    if (drawn_tab != workspace.active()) {
      screen.Reset();
      drawn_tab = workspace.active();
      dirty = true;
      discard_exit = false;
    }
    if (dirty || resized) {
      resized = 0;
      if (buffer.editor)
        screen.Draw(*buffer.editor, *buffer.file, buffer.message, workspace.active(), workspace.size());
      else
        screen.Draw(*buffer.directory, buffer.message, workspace.active(), workspace.size());
    }
    auto event = keyboard.Read(buffer.editor &&
                               (buffer.editor->mode() == Mode::Insert ||
                                buffer.editor->mode() == Mode::Search));
    if (event.key == "EOF") return 1;
    dirty = !event.key.empty();  // no redraw on modifier presses / key releases
    if (!dirty) continue;
    buffer.message.clear();
    if (buffer.directory) {
      try {
        buffer.directory->ClearMessage();
        if (event.key == "Paste")
          buffer.directory->Paste(Decode(event.paste));
        else {
          std::string opened;
          workspace.DirectoryKey(event.key, &opened);
        }
      } catch (const std::exception& error) {
        buffer.message = Decode(error.what());
      }
      if (workspace.quit()) return 0;
      continue;
    }
    auto& e = *buffer.editor;
    if (!vim && (event.key == "Ctrl+S" || event.key == "Command+S" ||
                 event.key == "Ctrl+X" || event.key == "Command+X")) {
      try {
        if (event.key == "Ctrl+S" || event.key == "Command+S") {
          Save(*buffer.file, e, buffer.message);
          discard_exit = false;
        } else if (!e.composition().raw.empty()) {
          buffer.message = U"Finish the current input before exiting";
          discard_exit = false;
        } else if (buffer.file->saved() == e.text()) {
          return 0;
        } else if (discard_exit) {
          return 0;
        } else {
          discard_exit = true;
          buffer.message = U"Unsaved changes. Save with Ctrl/Cmd+S, or press Ctrl/Cmd+X again to discard";
        }
      } catch (const std::exception& err) {
        buffer.message = Decode(err.what());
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
      if (workspace.quit()) return 0;
    } catch (const std::exception& err) {
      buffer.message = Decode(err.what());
    }
  }
  return 128 + stopping;
}
}  // namespace szvim
