// GPL-3.0. Legacy VT input and the kitty keyboard protocol.
// https://sw.kovidgoyal.net/kitty/keyboard-protocol/
#include "keyboard.h"

#ifdef __APPLE__
#include <CoreGraphics/CGEventSource.h>

#include "modifier.h"
#endif

#include <poll.h>
#include <unistd.h>

#include <cerrno>
#include <charconv>
#include <cstdlib>
#include <utility>

#include "utf8.h"

namespace szvim {
namespace {
std::string_view Take(std::string_view& s, char separator) {
  auto i = s.find(separator);
  auto head = s.substr(0, i);
  s = i == s.npos ? std::string_view{} : s.substr(i + 1);
  return head;
}

int Number(std::string_view s, int fallback = 0) {
  if (s.empty()) return fallback;
  int n = 0;
  auto r = std::from_chars(s.data(), s.data() + s.size(), n);
  return r.ec == std::errc{} && n >= 0 ? n : fallback;
}

}  // namespace

std::string Keyboard::Key(int code, int mods) const {
  if (mods & 4) {
    if (code == 'c' || code == '[') return "Escape";
    if (code == 's' || (code >= 32 && code < 127 && layout_[code] == "s")) return "Ctrl+S";
    if (code == 'x' || (code >= 32 && code < 127 && layout_[code] == "x")) return "Ctrl+X";
    if (!(mods & 1) && (code == 'v' || (code >= 32 && code < 127 && layout_[code] == "v")))
      return "Ctrl+V";
    return {};
  }
  if ((mods & 8) && !(mods & (1 | 2 | 4 | 16 | 32))) {
    if (code == 's' || (code >= 32 && code < 127 && layout_[code] == "s"))
      return "Command+S";
    if (code == 'x' || (code >= 32 && code < 127 && layout_[code] == "x"))
      return "Command+X";
  }
  if (mods & (2 | 8 | 16 | 32)) return {};  // Alt/other modifiers are not text.
  switch (code) {
    case 19: return "Ctrl+S";
    case 22: return "Ctrl+V";
    case 24: return "Ctrl+X";
    case 3:
    case 27: return "Escape";
    case 8:
    case 127: return "Backspace";
    case 9: return "Tab";
    case 10:
    case 13: return "Enter";
  }
  if (code < 32 || code > 0x10ffff || (code >= 0xd800 && code <= 0xf8ff)) return {};
  if (code < 127) return layout_[code];
  return Encode(Text(1, static_cast<char32_t>(code)));
}

namespace {
#ifdef __APPLE__
ModifierSample Sample() {
  constexpr auto source = kCGEventSourceStateHIDSystemState;
  auto flags = CGEventSourceFlagsState(source) &
               (kCGEventFlagMaskShift | kCGEventFlagMaskControl | kCGEventFlagMaskAlternate |
                kCGEventFlagMaskCommand | kCGEventFlagMaskSecondaryFn);
  auto mask = !flags                             ? ModifierSample::None
              : flags == kCGEventFlagMaskShift   ? ModifierSample::Shift
              : flags == kCGEventFlagMaskControl ? ModifierSample::Control
                                                 : ModifierSample::Chord;
  auto count = [](CGEventType type) { return CGEventSourceCounterForEventType(source, type); };
  return {mask, count(kCGEventFlagsChanged),
          count(kCGEventKeyDown) + count(kCGEventLeftMouseDown) + count(kCGEventRightMouseDown)};
}
#endif
}  // namespace

Keyboard::Keyboard(const KeyboardLayout& layout) : layout_(layout) {
#ifdef __APPLE__
  auto term = std::getenv("TERM_PROGRAM");
  auto session = std::getenv("TERM_SESSION_ID");
  // tmux and screen replace TERM_PROGRAM, while preserving Terminal.app's
  // TERM_SESSION_ID.  Keep the Quartz fallback for those local multiplexer
  // panes.  SSH markers still disable it, and the tty foreground-group check
  // below prevents sampling another pane or session.
  const bool terminal_app =
      term && (std::string_view(term) == "Apple_Terminal" ||
               ((std::string_view(term) == "tmux" || std::string_view(term) == "screen") &&
                session && *session));
  local_modifiers_ = terminal_app &&
                     !std::getenv("SSH_CONNECTION") && !std::getenv("SSH_TTY") &&
                     tcgetpgrp(STDIN_FILENO) == getpgrp();
#endif
}

int Keyboard::Byte(int timeout) {
  if (!pending_.empty()) {
    int ch = pending_.front();
    pending_.pop_front();
    return ch;
  }
  pollfd fd{STDIN_FILENO, POLLIN, 0};
  int ready = poll(&fd, 1, timeout);
  if (!ready) return -2;
  if (ready < 0 && errno == EINTR) return -3;
  unsigned char ch;
  return ready > 0 && read(STDIN_FILENO, &ch, 1) == 1 ? ch : -1;
}

Event Keyboard::Csi(const std::string& params, char final) {
  if (final == 'I' || final == 'O') {
    focused_ = final == 'I';
    modifier_ = 0;
    return {};
  }
  std::string_view parts(params);
  auto codes = Take(parts, ';');
  auto modifiers = Take(parts, ';');
  int code = Number(Take(codes, ':'));
  int mods = Number(Take(modifiers, ':'), 1) - 1;
  int action = Number(modifiers, 1);  // 1 press, 2 repeat, 3 release
  // A tap is a matching press/release with no other key between them.
  // Ignore Caps/Num Lock state. A chord cancels both modifier taps.
  const bool shift = code == 57441 || code == 57447;
  const bool control = code == 57442 || code == 57448;
  if (final == 'u' && (shift || control)) {
    // An ordinary CSI-u character does not prove that the terminal reports
    // modifier transitions. Switch away from local sampling only on one.
    local_modifiers_ = false;
    const bool alone = !(mods & (shift ? 62 : 59));
    if (action == 3) {
      if (std::exchange(modifier_, 0) == code && alone) return {shift ? "Shift" : "Control", {}};
    } else if (!alone || (modifier_ && modifier_ != code)) {
      modifier_ = 0;
    } else if (action == 1) {
      // Repeated notifications of the same down edge are idempotent.
      modifier_ = code;
    }
    return {};
  }
  modifier_ = 0;
  if (action == 3) return {};
  if (action == 2 && ((final == 'u' && (mods & 4)) || final == 'Q' || (final == '~' && code == 12)))
    return {};
  if (final == 'u') {
    if (!code) return {};
    if (mods & 4) return {Key(code, mods), {}};
    int shifted = Number(Take(codes, ':'));
    int text = Number(Take(parts, ':'));
    if (text)
      code = text;
    else if (mods & 1)
      code = shifted ? shifted : layout_.Shifted(code);
    return {Key(code, mods), {}};
  }
  if (final == '~' && code == 200) {
    pasting_ = true;
    return ReadPaste();
  }
  if (final == '~') {
    switch (code) {
      case 1:
      case 7: return {"Home", {}};
      case 4:
      case 8: return {"End", {}};
      case 3: return {"Delete", {}};
      case 5: return {"PageUp", {}};
      case 6: return {"PageDown", {}};
      case 12: return {"F2", {}};
    }
  }
  switch (final) {
    case 'Q': return {"F2", {}};
    case 'A': return {"ArrowUp", {}};
    case 'B': return {"ArrowDown", {}};
    case 'C': return {"ArrowRight", {}};
    case 'D': return {"ArrowLeft", {}};
    case 'H': return {"Home", {}};
    case 'F': return {"End", {}};
  }
  return {};
}

Event Keyboard::Escape() {
  int next = Byte(30);
  if (next == 'O') {
    // SS3 is ambiguous with a quick Esc, O (open a line above).
    // Consume only known SS3 sequences, replay the rest as ordinary keys.
    int b = Byte(30);
    if (b >= 0 && std::string_view("ABCDHFPQRS").find(char(b)) != std::string_view::npos)
      return Csi({}, static_cast<char>(b));
    if (b >= 0) pending_.push_front(b);
  }
  if (next != '[') {
    modifier_ = 0;
    if (next >= 0) pending_.push_front(next);
    return {"Escape", {}};
  }
  std::string params;
  while (params.size() < 128) {
    int b = Byte(50);
    if (b < 0) {
      pending_.push_front(next);
      return {"Escape", {}};
    }
    if (b == '[' && params.empty()) {  // Linux console F1..F5: CSI [ A..E
      modifier_ = 0;
      return {Byte(50) == 'B' ? "F2" : "", {}};
    }
    if (b >= 0x40 && b <= 0x7e) return Csi(params, static_cast<char>(b));
    params += static_cast<char>(b);
  }
  return {};
}

// A pause or SIGWINCH inside a bracketed paste must never turn its
// remaining bytes into Normal-mode commands.
Event Keyboard::ReadPaste() {
  constexpr std::string_view end = "\033[201~";
  for (;;) {
    int b = Byte();
    if (b == -1) return {"EOF", {}};
    if (b < 0) return {};
    paste_ += static_cast<char>(b);
    if (paste_.size() >= end.size() && !paste_.compare(paste_.size() - end.size(), end.size(), end))
      break;
  }
  pasting_ = false;
  std::string data = std::exchange(paste_, {});
  data.resize(data.size() - end.size());
  std::string normalized;
  for (size_t i = 0; i < data.size(); ++i) {
    if (data[i] == '\r') {
      if (i + 1 < data.size() && data[i + 1] == '\n') ++i;
      normalized += '\n';
    } else if (data[i] != 0)
      normalized += data[i];
  }
  return {"Paste", std::move(normalized)};
}

Event Keyboard::Read([[maybe_unused]] bool accepts_taps) {
  if (pasting_) return ReadPaste();
  int ch;
#ifdef __APPLE__
  // Sample only while this local, foreground Terminal.app pane waits for
  // Insert/Search input. Any byte, focus change or interrupt ends the tap.
  if (local_modifiers_ && focused_ && accepts_taps && tcgetpgrp(STDIN_FILENO) == getpgrp()) {
    ModifierTap tap(Sample());
    while ((ch = Byte(8)) == -2) {
      auto key = tap.Update(Sample());
      if (!key.empty()) return {key, {}};
    }
  } else
#endif
    ch = Byte();
  if (ch == -1) return {"EOF", {}};
  if (ch < 0) return {};
  if (ch == 27) return Escape();
  modifier_ = 0;
  if (ch < 128) return {Key(ch), {}};
  if (ch < 0xc2 || ch > 0xf4) return {};
  std::string utf8(1, static_cast<char>(ch));
  for (int i = ch < 0xe0 ? 1 : ch < 0xf0 ? 2 : 3; i > 0; --i) {
    int b = Byte(100);
    if (b < 0x80 || b > 0xbf) {
      if (b >= 0) pending_.push_front(b);
      return {};
    }
    utf8 += static_cast<char>(b);
  }
  return {utf8, {}};
}
}  // namespace szvim
