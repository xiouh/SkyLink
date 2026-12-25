// This PC's controller (Xbox-style, through XInput) and the keyboard, for the friend who joins.
#pragma once

#include "wire.h"

namespace skylink {

class LocalPad {
 public:
  LocalPad();
  // The controller a button was last pressed on; false when none is plugged in (then `out` is a pad at rest).
  bool Read(PadState& out);
  void Vibrate(const Rumble& rumble);

 private:
  int current_ = -1;
  unsigned long long next_scan_ms_ = 0;
  bool present_[4] = {};
  void* get_state_ = nullptr;
  void* set_state_ = nullptr;
};

// The keys as a controller, the games' usual ones: WASD, Space A, Backspace B, L X, P Y, Q / E triggers, 1 / 3 shoulders,
// arrows the right stick (with Shift the D-pad), Tab Back, Enter Start.
PadState ReadKeyboard();
// Both at once: buttons added up, the stick that is pushed further counts.
PadState Merge(const PadState& a, const PadState& b);

}  // namespace skylink
