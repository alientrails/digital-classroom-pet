#include "knob.h"

KnobEvent Knob::sample(bool down, uint32_t now) {
  if (down != raw) { raw = down; rawSince = now; }

  // Accept a change only after it has held steady.
  if (raw != stable && now - rawSince >= DEBOUNCE_MS) {
    stable = raw;
    if (stable) {
      downAt = now;
      held = 0;
    } else if (held > 0 || !pressedBefore || now - lastPress >= REPEAT_MS) {
      pressedBefore = true;
      lastPress = now;
      return KnobEvent::Press;
    }
  }
  if (stable && now - downAt >= (uint32_t)(held + 1) * 1000) {
    held++;
    return KnobEvent::Count;
  }
  return KnobEvent::None;
}
