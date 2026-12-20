// GPL-3.0. Replay only modifier flags and aggregate changes, independent of macOS.
#include "../terminal/modifier.h"

#include "test_framework.h"

namespace {
using namespace szvim;
using M = ModifierSample;

TEST(terminal, modifier_taps) {
  ModifierTap tap({M::None, 10, 12});
  ASSERT(tap.Update({M::Control, 11, 12}).empty());
  ASSERT(tap.Update({M::Control, 11, 12}).empty());
  ASSERT_EQ(tap.Update({M::None, 12, 12}), "Control");
  ASSERT(tap.Update({M::Shift, 13, 12}).empty());
  ASSERT_EQ(tap.Update({M::None, 14, 12}), "Shift");
  ASSERT(tap.Update({M::None, 14, 12}).empty());
}

TEST(terminal, consumed_chords_never_become_taps) {
  ModifierTap tap({M::Control, 0, 10});  // activated with Control already held
  ASSERT(tap.Update({M::None, 1, 10}).empty());
  ASSERT(tap.Update({M::Control, 2, 10}).empty());
  ASSERT(tap.Update({M::None, 3, 11}).empty());  // OS consumed Ctrl+Space
  ASSERT(tap.Update({M::Shift, 4, 11}).empty());
  ASSERT(tap.Update({M::Chord, 5, 11}).empty());
  ASSERT(tap.Update({M::Shift, 6, 11}).empty());
  ASSERT(tap.Update({M::None, 7, 11}).empty());
  ASSERT(tap.Update({M::Control, 8, 11}).empty());
  ASSERT(tap.Update({M::None, 11, 11}).empty());  // extra modifier between samples
  ASSERT(tap.Update({M::Shift, 12, 11}).empty());
  ASSERT(tap.Update({M::Shift, 12, 12}).empty());  // mouse click or another key
  ASSERT(tap.Update({M::None, 13, 12}).empty());
}
}  // namespace
