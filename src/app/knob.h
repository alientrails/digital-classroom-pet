// Turns the raw "is the knob pushed in?" signal into clean press / hold events.
#pragma once
#include <stdint.h>

enum class KnobEvent { None, Press, Hold };

class Knob {
public:
  // Call often (about every 10 ms).
  KnobEvent sample(bool down, uint32_t now);

private:
  static constexpr uint32_t DEBOUNCE_MS = 50;   // ignore electrical chatter
  static constexpr uint32_t REPEAT_MS = 600;    // ignore an accidental double press
  static constexpr uint32_t HOLD_MS = 3000;     // long hold opens Settings
  bool raw = false, stable = false, holdSent = false, pressedBefore = false;
  uint32_t rawSince = 0, downAt = 0, lastPress = 0;
};
