// Learning the home spot (airwatch_v2/airwatch_homespot.h) on a PC.
// Positions are made up (0.0005 degrees of latitude is about 56 m).
//   g++ -std=c++17 -O1 -Wall -Wextra -fsanitize=address,undefined -o /tmp/homespot_test tools/homespot_test.cpp && /tmp/homespot_test
#include <cstdio>
#include "../airwatch_v2/airwatch_homespot.h"

static int wrong = 0;
static void check(bool got, bool want, const char* what) {
  if (got != want) { ++wrong; std::printf("WRONG: %s: got %d, want %d\n", what, got, want); }
}

constexpr uint32_t LEARN_MS = 8000, MOVE_MS = 300000;     // HOME_LEARN_MS, HOME_MOVE_MS
constexpr float LAT = 10.0f, LON = 20.0f;                 // "home" in this test
constexpr float M = 1.0f / 111320.0f;                     // one metre of latitude

// Plays one fix a second from t0; jumpAt..jumpAt+jumpFor seconds the fix is offM
// metres north. Returns the second at which the position had held needMs (-1: never),
// and where the count stood then.
static int heldAt(uint32_t t0, int seconds, uint32_t needMs, int jumpAt, int jumpFor, float offM, float* lat = nullptr) {
  HomeSpotVote v;
  for (int s = 0; s <= seconds; ++s) {
    const bool jump = s >= jumpAt && s < jumpAt + jumpFor;
    const float la = LAT + (jump ? offM * M : 0.0f) + (s % 3) * 2.0f * M;   // a few metres of ordinary wander
    if (homeVoteHeld(v, t0 + s * 1000u, la, LON) >= needMs) { if (lat) *lat = v.lat; return s; }
  }
  return -1;
}

int main() {
  // distances
  check(metersBetween(LAT, LON, LAT, LON) == 0.0f, true, "no distance to itself");
  const float d100 = metersBetween(LAT + 100 * M, LON, LAT, LON);
  check(d100 > 99.0f && d100 < 101.0f, true, "100 m north");
  const float dEast = metersBetween(60.0f, LON + 0.001f, 60.0f, LON);
  check(dEast > 54.0f && dEast < 57.5f, true, "0.001 degrees east at latitude 60 is about 56 m");

  // learning: a steady position holds after 8 s
  check(heldAt(600000, 60, LEARN_MS, 999, 0, 0) == 8, true, "steady: learned after 8 s");
  // the first two fixes are 400 m off (the receiver has just woken): not learned from them
  float at = 0;
  const int s = heldAt(600000, 60, LEARN_MS, 0, 2, 400.0f, &at);
  check(s == 10, true, "two bad fixes first: the count starts when they are over");
  check(metersBetween(at, LON, LAT, LON) < 10.0f, true, "... and from the real position");
  // one bad fix at the very second the stop is long enough
  check(heldAt(600000, 60, LEARN_MS, 8, 1, 400.0f, &at) == 17, true, "a jump at the 8th second: 8 s more, from the real position");
  check(metersBetween(at, LON, LAT, LON) < 10.0f, true, "... the jump itself is never the answer");
  // a jump every 6 s never lets 8 s build up
  {
    HomeSpotVote v;
    bool ever = false;
    for (int t = 0; t <= 120; ++t)
      if (homeVoteHeld(v, 600000 + t * 1000u, LAT + ((t % 6) == 5 ? 400.0f * M : 0.0f), LON) >= LEARN_MS) ever = true;
    check(ever, false, "a position that keeps jumping is not learned");
  }
  // "you moved": five minutes at one far place, not one far fix after five minutes parked
  check(heldAt(600000, 400, MOVE_MS, 999, 0, 0) == 300, true, "steady for five minutes");
  {
    HomeSpotVote v;                                       // parked at home 6 min, then one fix 400 m off
    uint32_t held = 0;
    for (int t = 0; t <= 360; ++t) held = homeVoteHeld(v, 600000 + t * 1000u, LAT, LON);
    check(held >= MOVE_MS, true, "parked long enough for a move to count");
    held = homeVoteHeld(v, 600000 + 361 * 1000u, LAT + 400.0f * M, LON);
    check(held == 0, true, "one fix 400 m away: its own count, from zero");
    held = homeVoteHeld(v, 600000 + 362 * 1000u, LAT, LON);
    check(held == 0, true, "back again: from zero again");
  }
  // slow wander inside the hold distance does not restart it; a real change of place does
  {
    HomeSpotVote v;
    homeVoteHeld(v, 1000, LAT, LON);
    check(homeVoteHeld(v, 5000, LAT + 25.0f * M, LON) == 4000, true, "25 m off: the same place");
    check(homeVoteHeld(v, 6000, LAT + 35.0f * M, LON) == 0, true, "35 m off: a new count");
    homeVoteClear(v);
    check(homeVoteHeld(v, 9000, LAT + 35.0f * M, LON) == 0, true, "cleared (drove on, Wi-Fi weak): from zero");
    HomeSpotVote w;                                       // across the 49-day wrap of millis()
    homeVoteHeld(w, 0xFFFFF000u, LAT, LON);
    check(homeVoteHeld(w, 0xFFFFF000u + 9000u, LAT, LON) == 9000, true, "across the wrap");
  }

  // refining: a fifth close by, half way when outside the join distance, nothing within 10 m
  check(homeRefineShare(5.0f, 75.0f) == 0.0f, true, "5 m: left alone");
  check(homeRefineShare(40.0f, 75.0f) == 0.2f, true, "40 m: a fifth");
  check(homeRefineShare(75.0f, 75.0f) == 0.2f, true, "at the join distance: a fifth");
  check(homeRefineShare(200.0f, 75.0f) == 0.5f, true, "200 m: half way");
  {
    // 290 m off (outside the 150 m home area, inside the 300 m "moved" distance):
    // power-ups until the board is within 150 m (joins once stopped) and 75 m (joins at once)
    float d = 290.0f;
    int ups = 0, near = 0, inside = 0;
    while (d > 75.0f && ups < 20) {
      d -= d * homeRefineShare(d, 75.0f);
      ++ups;
      if (!near && d <= 150.0f) near = ups;
      if (!inside && d <= 75.0f) inside = ups;
    }
    check(near == 1, true, "290 m off: joins again after one power-up (it was three)");
    check(inside == 2, true, "... and at once after two (it was seven)");
  }

  if (wrong) { std::printf("%d wrong\n", wrong); return 1; }
  std::puts("home spot: every case right");
  return 0;
}
