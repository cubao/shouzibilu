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
    // On macOS the live flags can change immediately while the event
    // counters catch up much later, sometimes for both edges at once.
    // Count transitions from the flags. Counters can veto a chord, but a
    // missing or delayed counter update must not suppress a complete tap.
    uint32_t edges = now.changes - before.changes;
    bool other = before.other != now.other;
    if (before.mask == now.mask) {
      if (other || (!lagging_ && edges > 1)) pending_ = false;
      return {};
    }
    bool released = !other && (lagging_ || edges <= 2) && pending_ && now.mask == ModifierSample::None;
    pending_ = !other && before.mask == ModifierSample::None &&
               (now.mask == ModifierSample::Shift || now.mask == ModifierSample::Control);
    lagging_ = pending_ && !edges;
    if (released) return before.mask == ModifierSample::Control ? "Control" : "Shift";
    return {};
  }

 private:
  ModifierSample prev_;
  bool pending_ = false;
  bool lagging_ = false;
};
}  // namespace szvim
