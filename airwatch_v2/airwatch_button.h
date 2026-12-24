// AirWatch: the mark button. Plain C++ (no Arduino calls), so
// tools/button_test.cpp runs this same code on a PC.
//
//   tap (released before longPressMs) = "police" mark, once no further tap
//     follows within tapGapMs; 2 taps = still one mark; 3+ taps = mute
//   held to longPressMs = "nothing is there" mark (at once)
//   the first roadWindowMs after power-up: held roadHoldMs = road access
//     (let go between longPressMs and that: "nothing is there")
//
// buttonStep() only watches the pin and says what the press meant; the sketch
// acts on it from loop(). That split is the point: the watching also runs
// inside long jobs (a block of the full record being written, a log dump),
// which call serviceCore() but not loop(). It used to run from loop() only, so
// a tap during the once-a-minute write was never seen, and a "nothing there"
// hold that began in it was seen late, as a short press: a POLICE mark.
// For the jobs that do not even call serviceCore() (a mark being compressed),
// an interrupt notes when the pin went down (downAt), so a hold is timed from
// then, not from when the board next looked.
#pragma once
#include <stdint.h>

struct ButtonTimes {
  uint32_t debounceMs, longPressMs, tapGapMs, roadHoldMs, roadWindowMs;
};

struct ButtonState {
  bool     lastRaw     = false;
  bool     pressed     = false;   // debounced state
  bool     fired       = false;   // this press already did something
  bool     roadPress   = false;   // press began inside the road window
  uint32_t rawSince    = 0;
  uint32_t pressStart  = 0;
  uint32_t lastRelease = 0;
  uint8_t  taps        = 0;
};

enum ButtonEvent : uint8_t {
  BTN_NONE = 0,
  BTN_POLICE,     // a tap, or two
  BTN_NOTHING,    // held
  BTN_MUTE,       // three taps or more
  BTN_ROAD,       // held long, right after power-up
};

// An interrupt's note of the pin going down is only believed this long.
constexpr uint32_t BUTTON_DOWN_NOTE_MS = 10000;

// raw: the pin reads pressed. roadOk: road access is on offer (see roadWindowOpen).
// downAt: when an interrupt last saw the pin go down (0 = no interrupt, or never).
static inline ButtonEvent buttonStep(ButtonState& b, const ButtonTimes& t, bool raw, uint32_t now, bool roadOk,
                                     uint32_t downAt = 0) {
  if (raw != b.lastRaw) {
    // Down long enough to be a press, and let go before it was looked at a
    // second time (slow looks): still a press.
    const bool     once = b.lastRaw && !b.pressed && (now - b.rawSince) >= t.debounceMs;
    const uint32_t held = now - b.rawSince;
    b.lastRaw  = raw;
    b.rawSince = (raw && downAt != 0 && (now - downAt) <= BUTTON_DOWN_NOTE_MS) ? downAt : now;
    if (once) {
      if (held >= t.longPressMs) {
        b.taps = 0;
        return BTN_NOTHING;
      }
      if (b.taps < 255) ++b.taps;
      b.lastRelease = now;
    }
    return BTN_NONE;
  }
  if ((now - b.rawSince) < t.debounceMs) return BTN_NONE;

  if (raw && !b.pressed) {
    b.pressed    = true;
    b.fired      = false;
    b.pressStart = b.rawSince;
    b.roadPress  = roadOk && b.taps == 0 && (b.pressStart < t.roadWindowMs);
  } else if (raw && b.pressed && !b.fired) {
    const uint32_t held = now - b.pressStart;
    if (b.roadPress) {
      if (held < t.roadHoldMs) return BTN_NONE;
      b.fired = true;
      b.taps  = 0;
      return BTN_ROAD;
    }
    if (held >= t.longPressMs) {
      b.fired = true;
      b.taps  = 0;                                 // a hold ends any tap sequence
      return BTN_NOTHING;
    }
  } else if (!raw && b.pressed) {
    b.pressed = false;
    if (!b.fired) {
      // how long it was really held: to when the pin let go, not to when this ran
      const uint32_t held = b.rawSince - b.pressStart;
      if (held >= t.longPressMs) {                 // a hold this never saw while it was down (or a short road hold)
        b.taps = 0;
        return BTN_NOTHING;
      }
      if (b.taps < 255) ++b.taps;
      b.lastRelease = b.rawSince;
    }
  } else if (!raw && !b.pressed && b.taps > 0 && (now - b.lastRelease) >= t.tapGapMs) {
    const ButtonEvent e = (b.taps >= 3) ? BTN_MUTE : BTN_POLICE;
    b.taps = 0;
    return e;
  }
  return BTN_NONE;
}
