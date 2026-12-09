#include "knob.h"

KnobEvent Knob::sample(bool down, uint32_t now) {
  if (down != raw) { raw = down; rawSince = now; }

  // Accept a change only after it has held steady.
  if (raw != stable && now - rawSince >= DEBOUNCE_MS) {
    stable = raw;
    if (stable) {
      downAt = now;
      holdSent = false;
    } else if (!holdSent && (!pressedBefore || now - lastPress >= REPEAT_MS)) {
      // A press counts on release, because until then it might become a hold.
      pressedBefore = true;
      lastPress = now;
      return KnobEvent::Press;
    }
  }
  if (stable && !holdSent && now - downAt >= HOLD_MS) {
    holdSent = true;
    return KnobEvent::Hold;
  }
  return KnobEvent::None;
}
