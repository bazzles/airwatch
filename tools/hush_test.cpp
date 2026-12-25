// No repeat MAYBE beeps while stopped (airwatch_v2/airwatch_hush.h), on a PC:
// the board's own code against drive 240's stop and the edge cases.
//   g++ -std=c++17 -O1 -Wall -Wextra -fsanitize=address,undefined -o /tmp/hush_test tools/hush_test.cpp && /tmp/hush_test
#include <cstdio>
#pragma GCC diagnostic ignored "-Wunused-function"   // the shared headers carry matchers this test doesn't use
#include "../airwatch_v2/airwatch_match.h"
#include "../airwatch_v2/airwatch_sigs.h"
#include "../airwatch_v2/airwatch_hush.h"
#include "../airwatch_v2/airwatch_track.h"

// the firmware's TIER_ order
constexpr uint8_t MINOR = 1, MAYBE = 2, POLICE = 3;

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
      if (beepHush(m, e.mac, e.at, true, LAT + 100 * FT, LON, e.best, MAYBE)) ++held;
      else { ++beeps; beepNote(m, e.mac, e.at, true, LAT, LON, e.best, MAYBE); }
    }
    if (beeps != 2 || held != 3) { ++wrong; std::printf("WRONG: drive 240 stop gave %d beeps, %d held (want 2, 3)\n", beeps, held); }
  }
  {  // the edge cases, each from one beep at the stop
    BeepMemory m{};
    beepNote(m, A, 0, true, LAT, LON, -80, MAYBE);
    check(beepHush(m, A, 70 * S, true, LAT, LON, -82, MAYBE), true, "same spot, a minute later");
    check(beepHush(m, A, 70 * S, true, LAT + 900 * FT, LON, -82, MAYBE), true, "900 ft away: still here");
    check(beepHush(m, A, 70 * S, true, LAT + 1100 * FT, LON, -82, MAYBE), false, "1,100 ft away: new here");
    check(beepHush(m, A, 16 * M, true, LAT, LON, -82, MAYBE), false, "16 minutes later");
    check(beepHush(m, A, 70 * S, false, LAT, LON, -82, MAYBE), false, "moving (or no fix)");
    check(beepHush(m, A, 70 * S, true, LAT, LON, -71, MAYBE), true, "9 dB stronger: not enough");
    check(beepHush(m, A, 70 * S, true, LAT, LON, -70, MAYBE), false, "10 dB stronger: getting closer");
    check(beepHush(m, A, 70 * S, true, LAT, LON, -127, MAYBE), true, "no signal of its own (traffic sent to it)");
    check(beepHush(m, B, 70 * S, true, LAT, LON, -82, MAYBE), false, "a different device");
    const uint8_t A2[6] = {0x4E, 0xD5, 0x46, 0xEA, 0xDA, 0x60};      // another radio of A (derived address)
    check(beepHush(m, A2, 70 * S, true, LAT, LON, -82, MAYBE), macsAreSiblings(A, A2), "another radio of the same router");
    if (!macsAreSiblings(A, A2)) { ++wrong; std::printf("WRONG: test pair is not siblings\n"); }
  }
  {  // its best signal over the whole encounter counts as "before", not just at the beep
    BeepMemory m{};
    beepNote(m, A, 0, true, LAT, LON, -90, MAYBE);
    check(beepHush(m, A, 60 * S, true, LAT, LON, -78, MAYBE), false, "12 dB over the beep's signal");
    beepEncounterBest(m, A, -80);                                  // it got to -80 before it went
    check(beepHush(m, A, 60 * S, true, LAT, LON, -78, MAYBE), true, "2 dB over that encounter's best");
  }
  {  // no fix when it beeped: nothing to compare with, so it is never held back
    BeepMemory m{};
    beepNote(m, A, 0, false, 0, 0, -80, MAYBE);
    check(beepHush(m, A, 60 * S, true, LAT, LON, -82, MAYBE), false, "beeped without a GPS fix");
  }
  {  // a full memory replaces the oldest beep
    BeepMemory m{};
    uint8_t mac[6] = {0x00, 0x00, 0x22, 0x33, 0x44, 0x55};      // unrelated devices: no two are radios of one router
    for (int i = 0; i <= static_cast<int>(HUSH_SLOTS); ++i) { mac[1] = static_cast<uint8_t>(i); beepNote(m, mac, i * S, true, LAT, LON, -80, MAYBE); }
    mac[1] = 0;
    check(beepHush(m, mac, 100 * S, true, LAT, LON, -80, MAYBE), false, "the oldest of 65 beeps (replaced)");
    mac[1] = 1;
    check(beepHush(m, mac, 100 * S, true, LAT, LON, -80, MAYBE), true, "the second oldest (kept)");
  }
  const uint8_t A2[6] = {0x4E, 0xD5, 0x46, 0xEA, 0xDA, 0x60};        // another radio of A (derived address)
  {  // a quieter sound never holds back a more serious one
    BeepMemory m{};
    beepNote(m, A, 0, true, LAT, LON, -127, MINOR);                 // first only traffic sent to it: a tick
    check(beepHush(m, A, 2 * S, true, LAT, LON, -45, MAYBE), false, "MINOR tick, then a MAYBE");
    check(beepHush(m, A, 2 * S, true, LAT, LON, -127, MAYBE), false, "MINOR tick, then a MAYBE with no signal");
    check(beepHush(m, A2, 2 * S, true, LAT, LON, -45, MAYBE), false, "MINOR tick, then a MAYBE on its other radio");
    check(beepHush(m, A, 2 * S, true, LAT, LON, -127, MINOR), true, "MINOR tick, then another");
    beepNote(m, A, 2 * S, true, LAT, LON, -45, MAYBE);
    check(beepHush(m, A, 60 * S, true, LAT, LON, -45, MAYBE), true, "that MAYBE again");
    check(beepHush(m, A, 60 * S, true, LAT, LON, -45, MINOR), true, "a tick after the MAYBE");
    beepNote(m, B, 0, true, LAT, LON, -80, POLICE);
    check(beepHush(m, B, 60 * S, true, LAT, LON, -80, MAYBE), true, "a MAYBE after its POLICE sound");
  }
  {  // a tick at the same stop leaves the MAYBE's record (and its 15 minutes) as it was ...
    BeepMemory m{};
    beepNote(m, A, 0, true, LAT, LON, -80, MAYBE);
    beepNote(m, A, 10 * M, true, LAT, LON, -80, MINOR);
    check(beepHush(m, A, 14 * M, true, LAT, LON, -80, MAYBE), true, "MAYBE, tick, MAYBE within 15 minutes");
    check(beepHush(m, A, 16 * M, true, LAT, LON, -80, MAYBE), false, "a tick does not stretch the 15 minutes");
    // ... and one somewhere else starts afresh: that place has only had a tick
    beepNote(m, A, 11 * M, true, LAT + 5000 * FT, LON, -80, MINOR);
    check(beepHush(m, A, 12 * M, true, LAT + 5000 * FT, LON, -80, MAYBE), false, "only a tick at the new place");
  }
  {  // a beep with no signal of its own, then the device itself
    BeepMemory m{};
    beepNote(m, A, 0, true, LAT, LON, -127, MAYBE);
    check(beepHush(m, A, 60 * S, true, LAT, LON, -127, MAYBE), true, "traffic sent to it, again");
    check(beepHush(m, A, 60 * S, true, LAT, LON, -85, MAYBE), false, "now heard itself");
    check(beepHush(m, A2, 3 * S, true, LAT, LON, -85, MAYBE), true, "its other radio, after a beep with no signal");
  }
  {  // the strongest signal belongs to the place it beeped at, not to the whole drive
    BeepMemory m{};
    beepNote(m, A, 0, true, LAT, LON, -50, MAYBE);
    beepNote(m, A, 5 * M, true, LAT + 5000 * FT, LON, -85, MAYBE);
    check(beepHush(m, A, 6 * M, true, LAT + 5000 * FT, LON, -60, MAYBE), false, "25 dB over its beep at this place");
    check(beepHush(m, A, 6 * M, true, LAT + 5000 * FT, LON, -80, MAYBE), true, "5 dB over it");
  }
  {  // either radio's strongest signal counts, whichever was noted first
    BeepMemory m{};
    beepNote(m, A, 0, true, LAT, LON, -90, MAYBE);
    beepNote(m, A2, 5 * S, true, LAT, LON, -60, MAYBE);
    check(beepHush(m, A, 60 * S, true, LAT, LON, -60, MAYBE), true, "no closer than its other radio was");
    check(beepHush(m, A, 60 * S, true, LAT, LON, -50, MAYBE), false, "10 dB closer than its other radio was");
  }
  {  // a beep held back is asked about again (here: "held back" = still silent)
    BeepMemory m{};
    beepNote(m, A, 0, true, LAT, LON, -85, MAYBE);
    const uint32_t back = 2 * M;                                    // it returns, faint: held back
    auto silent = [&](const uint8_t* mac, float ft, int8_t best, uint8_t tier = MAYBE, bool fix = true, bool along = true) {
      return !beepRecheck(m, mac, back, fix, LAT + ft * FT, LON, best, tier, along);
    };
    check(beepHush(m, A, back, true, LAT, LON, -84, MAYBE), true, "back, faint");
    check(silent(A, 0, -84), true, "asked again, no closer");
    check(silent(A, 0, -76), true, "asked again, 9 dB closer");
    check(silent(A, 0, -75), false, "asked again, 10 dB closer");
    check(silent(A, 900, -84), true, "pulling away, 900 ft on");
    check(silent(A, 1100, -84), false, "still there 1,100 ft on: it came along");
    check(silent(A, 1100, -84, MAYBE, true, false), true, "1,100 ft from its beep, but only just heard again");
    check(silent(A, 1100, -84, MAYBE, false), true, "no GPS fix now");
    check(silent(B, 0, -50), true, "a device with no beep on record");
    check(silent(A2, 0, -50), false, "its other radio, closer");
    beepNote(m, A2, back + 5 * S, true, LAT, LON, -75, MAYBE);      // the other radio has now beeped
    check(silent(A, 0, -50), true, "its other radio already beeped this time");
    check(silent(A2, 0, -50), true, "it beeped itself this time");
  }
  {  // its other radio is compared with how strong it got, not with its first faint frame
    BeepMemory m{};
    beepNote(m, A, 0, true, LAT, LON, -90, MAYBE);
    beepEncounterBest(m, A, -60);
    check(!beepRecheck(m, A2, 60 * S, true, LAT, LON, -78, MAYBE, false), true, "its other radio, weaker than it was");
  }
  {  // two radios of one router, both held back, both come along: one beep, not two
    // The router beeped at a stop; 1,500 ft on, moving, both radios are due in
    // the same pass. The first plays; the second is refused by the rate limit.
    // Played again unasked 1.5 s later (as a refused beep of a device not held
    // back is), it beeped a second time for the one router: only beepHush stood
    // in the way, and that says "beep" whenever the car is moving.
    const uint8_t A2[6] = {0x4E, 0xD5, 0x46, 0xEA, 0xDA, 0x60};
    BeepMemory m{};
    beepNote(m, A, 0, true, LAT, LON, -80, MAYBE);
    const uint32_t since = 10 * M, now = 11 * M;
    const float there = LAT + 1500 * FT;
    check(!beepRecheck(m, A, since, true, there, LON, -80, MAYBE, true), false, "the first radio is due");
    check(!beepRecheck(m, A2, since, true, there, LON, -80, MAYBE, true), false, "the second radio is due in the same pass");
    beepNote(m, A, now, true, there, LON, -80, MAYBE);                   // the first one plays
    if (refusedBeep(true, true) != REFUSED_ASK_AGAIN) { ++wrong; std::printf("WRONG: a refused held-back beep is asked about again\n"); }
    check(heldBackAsk(true, true, false, 3 * S, S), true, "the second is asked again, even 3 s after its last frame");
    check(beepHush(m, A2, now + 1500, false, there, LON, -80, MAYBE), false, "(moving: beepHush alone would let it beep)");
    check(!beepRecheck(m, A2, since, true, there, LON, -80, MAYBE, true), true, "asked again: its other radio has beeped this time");
    // two routers that have nothing to do with each other: the second still gets its late beep
    beepNote(m, B, 0, true, LAT, LON, -80, MAYBE);
    check(!beepRecheck(m, B, since, true, there, LON, -80, MAYBE, true), false, "another router, refused and asked again: still due");
  }
  {  // what sounds after a recheck is not held back by beepHush itself
    BeepMemory m{};
    beepNote(m, A, 0, true, LAT, LON, -85, MAYBE);
    for (int best = -127; best <= -30; ++best)
      for (int ft = 0; ft <= 2000; ft += 100)
        for (uint32_t at = 2 * M; at <= 20 * M; at += M)
          if (beepRecheck(m, A, 2 * M, true, LAT + ft * FT, LON, static_cast<int8_t>(best), MAYBE, true) &&
              beepHush(m, A, at, true, LAT + ft * FT, LON, static_cast<int8_t>(best), MAYBE)) {
            check(true, false, "due by beepRecheck, refused by beepHush");
            ft = 9999; best = 99; break;
          }
  }
  {  // the 49-day clock wrap between the beep and the return
    BeepMemory m{};
    beepNote(m, A, 0xFFFFF000u, true, LAT, LON, -85, MAYBE);
    check(!beepRecheck(m, A, 5 * S, true, LAT, LON, -60, MAYBE, false), false, "closer, across the clock wrap");
  }
  {  // a beep waiting for a louder sound to finish has not been heard: it must not raise its own bar
    BeepMemory m{};
    beepNote(m, A, 0, true, LAT, LON, -80, MAYBE);                       // beeped here at -80, then dropped out
    check(beepHush(m, A, 60 * S, true, LAT, LON, -65, MAYBE), false, "back 15 dB stronger: due");
    // ... but a POLICE jingle is playing, so it is pending when the once-a-second look comes
    if (beepBarWhileHeard(true, false, true)) beepEncounterBest(m, A, -65);
    check(beepHush(m, A, 60 * S + 500, true, LAT, LON, -65, MAYBE), false, "the retry after the louder sound");
    // it goes before the sound was ever free: the next time it is still due
    if (beepBarAtEnd(true, false, true, false)) beepEncounterBest(m, A, -65);
    check(beepHush(m, A, 120 * S, true, LAT, LON, -65, MAYBE), false, "back after ending while still pending");
    // heard once, its return sound pending when it ended: its signal still counts
    if (beepBarAtEnd(true, false, true, true)) beepEncounterBest(m, A, -65);
    check(beepHush(m, A, 180 * S, true, LAT, LON, -65, MAYBE), true, "heard, then ended with a return sound pending");
  }
  {  // the other ways an alert makes no sound (covered, muted, ALERT_SOUND) raise the bar as before
    check(!beepBarWhileHeard(true, false, false), false, "not pending: counts while heard");
    check(!beepBarAtEnd(true, false, false, false), false, "never sounded but not pending: counts at the end");
    check(!beepBarWhileHeard(true, true, false), true, "held back: never counts");
    check(!beepBarAtEnd(true, true, false, true), true, "held back: never counts at the end");
    check(!beepBarWhileHeard(false, false, false), true, "no alert: does not count");
  }
  if (wrong) { std::printf("%d wrong\n", wrong); return 1; }
  std::printf("no repeat beeps while stopped: drive 240's stop gives 2 beeps instead of 5; every edge case right\n");
  return 0;
}
