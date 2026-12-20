// GPL-3.0. A local Terminal.app fallback for terminals without key releases.
// Use only modifier flags and aggregate change counts. No key codes or event tap.
#pragma once
#include <cstdint>
#include <string>

namespace szvim {
struct ModifierSample {
  enum Mask { None, Shift, Control, Chord } mask;
  uint32_t changes, other;
};

class ModifierTap {
 public:
  explicit ModifierTap(ModifierSample initial) : prev_(initial) {}

  std::string Update(ModifierSample now) {
    auto before = prev_;
    prev_ = now;
    if (before.other == now.other && before.changes == now.changes && before.mask == now.mask)
      return {};
    // Exactly one flagsChanged per edge. Even a shortcut consumed by the
    // system (e.g. Ctrl+Space) must invalidate the tap.
    bool clean = before.other == now.other && now.changes - before.changes == 1;
    bool released = clean && pending_ && now.mask == ModifierSample::None;
    pending_ = clean && before.mask == ModifierSample::None &&
               (now.mask == ModifierSample::Shift || now.mask == ModifierSample::Control);
    if (released) return before.mask == ModifierSample::Control ? "Control" : "Shift";
    return {};
  }

 private:
  ModifierSample prev_;
  bool pending_ = false;
};
}  // namespace szvim
