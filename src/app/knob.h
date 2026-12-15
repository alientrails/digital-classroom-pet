// Turns the raw "is the knob pushed in?" signal into clean events:
//   Count   the knob has now been held for seconds() whole seconds
//   Press   the knob was let go, after seconds() whole seconds (0 = a quick press)
#pragma once
#include <stdint.h>

enum class KnobEvent { None, Press, Count };

class Knob {
public:
  // Call often (about every 10 ms).
  KnobEvent sample(bool down, uint32_t now);
  int seconds() const { return held; }

private:
  static constexpr uint32_t DEBOUNCE_MS = 50;   // ignore electrical chatter
  static constexpr uint32_t REPEAT_MS = 600;    // ignore an accidental double press
  bool raw = false, stable = false, pressedBefore = false;
  int held = 0;
  uint32_t rawSince = 0, downAt = 0, lastPress = 0;
};
