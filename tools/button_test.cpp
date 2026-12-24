// The mark button (airwatch_v2/airwatch_button.h) on a PC: what a press means,
// also when the board only looks at the pin now and then.
//   g++ -std=c++17 -O1 -Wall -Wextra -fsanitize=address,undefined -o /tmp/button_test tools/button_test.cpp && /tmp/button_test
#include <cstdio>
#include <vector>
#include "../airwatch_v2/airwatch_button.h"

static int wrong = 0;
static const ButtonTimes T{40, 800, 400, 3000, 15000};   // as in the sketch

struct Press { uint32_t down, up; };

// Plays the presses from t0 and returns the events in order. The pin is looked
// at every `every` ms, except between blindFrom and blindTo (a job that does
// not look at all).
static std::vector<ButtonEvent> play(uint32_t t0, const std::vector<Press>& presses, uint32_t until,
                                     uint32_t every = 5, bool roadOk = false, uint32_t blindFrom = 0, uint32_t blindTo = 0,
                                     bool interrupt = true) {
  ButtonState b;
  std::vector<ButtonEvent> out;
  for (uint32_t i = 0; i * every <= until; ++i) {
    const uint32_t rel = i * every;
    if (rel >= blindFrom && rel < blindTo) continue;
    bool raw = false;
    uint32_t downAt = 0;                            // as the interrupt notes it: the latest time the pin went down
    for (const Press& p : presses) {
      raw = raw || (rel >= p.down && rel < p.up);
      if (interrupt && rel >= p.down) downAt = t0 + p.down ? t0 + p.down : 1;
    }
    const ButtonEvent e = buttonStep(b, T, raw, t0 + rel, roadOk, downAt);
    if (e != BTN_NONE) out.push_back(e);
  }
  return out;
}

static void expect(const std::vector<ButtonEvent>& got, const std::vector<ButtonEvent>& want, const char* what) {
  if (got != want) {
    ++wrong;
    std::printf("WRONG: %s: got", what);
    for (ButtonEvent e : got) std::printf(" %d", e);
    std::printf(", want");
    for (ButtonEvent e : want) std::printf(" %d", e);
    std::printf("\n");
  }
}

int main() {
  const uint32_t D = 60000;   // well after power-up
  expect(play(D, {{100, 300}}, 2000), {BTN_POLICE}, "a tap");
  expect(play(D, {{100, 300}, {450, 600}}, 2000), {BTN_POLICE}, "two taps: still one mark");
  expect(play(D, {{100, 200}, {300, 400}, {500, 600}}, 2000), {BTN_MUTE}, "three taps: mute");
  expect(play(D, {{100, 1100}}, 2500), {BTN_NOTHING}, "a hold: nothing there");
  expect(play(D, {{100, 4000}}, 6000), {BTN_NOTHING}, "a long hold: once");
  expect(play(D, {{100, 120}}, 2000), {}, "a 20 ms glitch is not a press");
  expect(play(D, {{100, 300}, {1500, 2500}}, 4000), {BTN_POLICE, BTN_NOTHING}, "a tap, then a hold");
  // right after power-up
  expect(play(0, {{1000, 4500}}, 6000, 5, true), {BTN_ROAD}, "held 3 s in the first 15 s: road access");
  expect(play(0, {{1000, 2200}}, 4000, 5, true), {BTN_NOTHING}, "held 1.2 s in the first 15 s: nothing there");
  expect(play(0, {{1000, 1200}}, 3000, 5, true), {BTN_POLICE}, "a tap in the first 15 s");
  expect(play(0, {{1000, 4500}}, 6000, 5, false), {BTN_NOTHING}, "road access not on offer: an ordinary hold");
  expect(play(D, {{1000, 4500}}, 6000, 5, true), {BTN_NOTHING}, "after the window: an ordinary hold");

  // Looked at only every 150 ms (inside a long job that keeps calling serviceCore): the same answers
  expect(play(D, {{100, 400}}, 2000, 150), {BTN_POLICE}, "a tap, slow looks");
  expect(play(D, {{100, 1100}}, 2500, 150), {BTN_NOTHING}, "a hold, slow looks");
  // A job that does not look at all for 700 ms. A 900 ms hold that began in it
  // used to be seen as 200 ms, a tap, and saved as POLICE.
  expect(play(D, {{100, 1000}}, 3000, 5, false, 50, 750), {BTN_NOTHING}, "a hold that began unseen is still a hold");
  expect(play(D, {{100, 1000}}, 3000, 5, false, 50, 750, false), {BTN_POLICE}, "... which takes the interrupt's note (without it: a tap)");
  expect(play(D, {{100, 1000}}, 3000, 5, false, 50, 1300), {}, "wholly unseen: lost (the pin is not watched then)");
  for (uint32_t every : {5u, 150u})
    for (bool irq : {true, false}) {
      expect(play(D, {{100, 300}}, 2000, every, false, 0, 0, irq), {BTN_POLICE}, "a tap, with and without the interrupt");
      expect(play(D, {{100, 1100}}, 2500, every, false, 0, 0, irq), {BTN_NOTHING}, "a hold, with and without the interrupt");
    }
  // an old note is not this press: a press seen 20 s after the note is timed from when it was seen
  {
    ButtonState b;
    ButtonEvent got = BTN_NONE;
    for (uint32_t rel = 0; rel <= 2000 && got == BTN_NONE; rel += 5)
      got = buttonStep(b, T, rel >= 100 && rel < 400, D + rel, false, D - 20000);
    expect({got}, {BTN_POLICE}, "a stale note is ignored");
  }
  // ... and one let go while unseen: timed by when the pin changed as far as it was seen, never as police
  expect(play(D, {{100, 1000}}, 3000, 5, false, 300, 1200), {BTN_NOTHING}, "a hold let go unseen");
  // across the 49-day wrap of millis()
  expect(play(0xFFFFFE00u, {{100, 1100}}, 2500), {BTN_NOTHING}, "a hold across the wrap");
  expect(play(0xFFFFFE00u, {{100, 300}}, 2000), {BTN_POLICE}, "a tap across the wrap");
  if (wrong) { std::printf("%d wrong\n", wrong); return 1; }
  std::puts("mark button: taps, holds, mute and road access, also when the pin is looked at late; every case right");
  return 0;
}
