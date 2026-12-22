// No repeat MAYBE beeps while stopped (airwatch_v2/airwatch_hush.h), on a PC:
// the board's own code against drive 240's stop and the edge cases.
//   g++ -std=c++17 -O1 -Wall -Wextra -fsanitize=address,undefined -o /tmp/hush_test tools/hush_test.cpp && /tmp/hush_test
#include <cstdio>
#pragma GCC diagnostic ignored "-Wunused-function"   // the shared headers carry matchers this test doesn't use
#include "../airwatch_v2/airwatch_match.h"
#include "../airwatch_v2/airwatch_sigs.h"
#include "../airwatch_v2/airwatch_hush.h"

static int wrong = 0;
static void check(bool got, bool want, const char* what) {
  if (got != want) { ++wrong; std::printf("WRONG: %s (got %s)\n", what, got ? "held back" : "beeps"); }
}

int main() {
  const float LAT = 37.5f, LON = -77.5f;
  const float FT = 1.0f / 364000.0f;                    // about a foot of latitude here
  const uint8_t A[6] = {0x4C, 0xD5, 0x46, 0xEA, 0xDA, 0x60}, B[6] = {0x60, 0x25, 0xED, 0xFF, 0xAF, 0x60};
  const uint32_t S = 1000, M = 60 * S;

  {  // drive 240, 8:05-8:12 PM: stopped, two faint state networks drop in and out
    BeepMemory m{};
    uint32_t t0 = 10 * M;
    int beeps = 0, held = 0;
    struct { const uint8_t* mac; uint32_t at; int8_t best; } ev[] = {
      {A, t0 + 0, -90}, {B, t0 + 12 * S, -85}, {A, t0 + 81 * S, -95}, {A, t0 + 430 * S, -90}, {B, t0 + 434 * S, -90}};
    for (auto& e : ev) {
      if (beepHush(m, e.mac, e.at, true, LAT + 100 * FT, LON, e.best)) ++held;
      else { ++beeps; beepNote(m, e.mac, e.at, true, LAT, LON, e.best); }
    }
    if (beeps != 2 || held != 3) { ++wrong; std::printf("WRONG: drive 240 stop gave %d beeps, %d held (want 2, 3)\n", beeps, held); }
  }
  {  // the edge cases, each from one beep at the stop
    BeepMemory m{};
    beepNote(m, A, 0, true, LAT, LON, -80);
    check(beepHush(m, A, 70 * S, true, LAT, LON, -82), true, "same spot, a minute later");
    check(beepHush(m, A, 70 * S, true, LAT + 900 * FT, LON, -82), true, "900 ft away: still here");
    check(beepHush(m, A, 70 * S, true, LAT + 1100 * FT, LON, -82), false, "1,100 ft away: new here");
    check(beepHush(m, A, 16 * M, true, LAT, LON, -82), false, "16 minutes later");
    check(beepHush(m, A, 70 * S, false, LAT, LON, -82), false, "moving (or no fix)");
    check(beepHush(m, A, 70 * S, true, LAT, LON, -71), true, "9 dB stronger: not enough");
    check(beepHush(m, A, 70 * S, true, LAT, LON, -70), false, "10 dB stronger: getting closer");
    check(beepHush(m, A, 70 * S, true, LAT, LON, -127), true, "no signal of its own (traffic sent to it)");
    check(beepHush(m, B, 70 * S, true, LAT, LON, -82), false, "a different device");
    const uint8_t A2[6] = {0x4E, 0xD5, 0x46, 0xEA, 0xDA, 0x60};      // another radio of A (derived address)
    check(beepHush(m, A2, 70 * S, true, LAT, LON, -82), macsAreSiblings(A, A2), "another radio of the same router");
    if (!macsAreSiblings(A, A2)) { ++wrong; std::printf("WRONG: test pair is not siblings\n"); }
  }
  {  // its best signal over the whole encounter counts as "before", not just at the beep
    BeepMemory m{};
    beepNote(m, A, 0, true, LAT, LON, -90);
    check(beepHush(m, A, 60 * S, true, LAT, LON, -78), false, "12 dB over the beep's signal");
    beepEncounterBest(m, A, -80);                                  // it got to -80 before it went
    check(beepHush(m, A, 60 * S, true, LAT, LON, -78), true, "2 dB over that encounter's best");
  }
  {  // no fix when it beeped: nothing to compare with, so it is never held back
    BeepMemory m{};
    beepNote(m, A, 0, false, 0, 0, -80);
    check(beepHush(m, A, 60 * S, true, LAT, LON, -82), false, "beeped without a GPS fix");
  }
  {  // a full memory replaces the oldest beep
    BeepMemory m{};
    uint8_t mac[6] = {0x00, 0x00, 0x22, 0x33, 0x44, 0x55};      // unrelated devices: no two are radios of one router
    for (int i = 0; i <= static_cast<int>(HUSH_SLOTS); ++i) { mac[1] = static_cast<uint8_t>(i); beepNote(m, mac, i * S, true, LAT, LON, -80); }
    mac[1] = 0;
    check(beepHush(m, mac, 100 * S, true, LAT, LON, -80), false, "the oldest of 65 beeps (replaced)");
    mac[1] = 1;
    check(beepHush(m, mac, 100 * S, true, LAT, LON, -80), true, "the second oldest (kept)");
  }
  if (wrong) { std::printf("%d wrong\n", wrong); return 1; }
  std::printf("no repeat beeps while stopped: drive 240's stop gives 2 beeps instead of 5; every edge case right\n");
  return 0;
}
