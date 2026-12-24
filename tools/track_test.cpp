// Tracking a lead, the cruiser cluster and the deaf-radio restart
// (airwatch_v2/airwatch_track.h) on a PC.
//   g++ -std=c++17 -O1 -Wall -Wextra -fsanitize=address,undefined -o /tmp/track_test tools/track_test.cpp && /tmp/track_test
#include <cstdio>
#include "../airwatch_v2/airwatch_track.h"

static int wrong = 0;
static void check(bool got, bool want, const char* what) {
  if (got != want) { ++wrong; std::printf("WRONG: %s: got %d, want %d\n", what, got, want); }
}

int main() {
  // matchers in airwatch_sigs.h this test has no use for
  (void)&matchBleNameMask; (void)&matchDerivedApPrefix; (void)&buildPrefixFirstOctetMap; (void)&matchWPS;

  // --- tracking: within its budget, and only while the lead is heard ---
  constexpr uint32_t S = 1000, T = 600 * S;
  check(trackWanted(T, T, T), true, "just heard, just begun");
  check(trackWanted(T + 9 * S, T, T + 8 * S), true, "9 s in, heard a second ago");
  check(trackWanted(T + 10 * S, T, T + 10 * S), false, "the budget is over, heard or not");
  check(trackWanted(T + 2900, T, T), true, "silent 2.9 s: still visited");
  check(trackWanted(T + 3 * S, T, T), false, "one frame, then silent 3 s: the sweep has its time back");
  check(trackWanted(T + 7 * S, T, T), false, "still 'in range' (8 s), no longer tracked");
  check(trackWanted(T + 6 * S, T, T + 5 * S), true, "heard again inside the budget: tracked again");
  check(trackWanted(T + 12 * S, T, T + 12 * S), false, "heard again after the budget: not");
  const uint32_t W = 0xFFFFF000u;                          // across the 49-day wrap of millis()
  check(trackWanted(W + 5 * S, W, W + 4 * S), true, "across the wrap: tracked");
  check(trackWanted(W + 5 * S, W, W + 1 * S), false, "across the wrap: gone quiet");
  check(trackWanted(W + 11 * S, W, W + 11 * S), false, "across the wrap: budget over");

  // --- cluster: two kinds of gear from two different things ---
  constexpr uint8_t ROUTER = 1, RADIO = 2, COMPUTER = 4, CAMERA = 8;
  {
    const uint8_t macs[][6] = {
      {0x00, 0x30, 0x44, 0x12, 0x34, 0x56},                // a router ...
      {0x00, 0x30, 0x44, 0x12, 0x34, 0x57},                // ... its second radio
      {0x02, 0x30, 0x44, 0x12, 0x34, 0x56},                // ... an extra network of it (derived address)
      {0x4C, 0xCC, 0x34, 0xAA, 0xBB, 0xCC},                // something else entirely
    };
    const uint8_t one[]      = {ROUTER, 0, 0, 0};
    const uint8_t sameKind[] = {ROUTER, ROUTER, ROUTER, ROUTER};
    const uint8_t twoRadios[] = {ROUTER, CAMERA, 0, 0};     // one router, two labels
    const uint8_t derived[]  = {ROUTER, 0, COMPUTER, 0};
    const uint8_t three[]    = {ROUTER, CAMERA, COMPUTER, 0};
    const uint8_t real[]     = {ROUTER, 0, 0, RADIO};
    const uint8_t realLate[] = {ROUTER, CAMERA, 0, RADIO};  // the router's two radios, and a radio: the radio makes it one
    const uint8_t sameAsOther[] = {ROUTER, CAMERA, 0, CAMERA};   // the other thing is of the second radio's kind
    const uint8_t noRoles[]  = {0, 0, 0, 0};
    check(clusterOfTwo(macs, one, 4), false, "one device");
    check(clusterOfTwo(macs, sameKind, 4), false, "four of one kind");
    check(clusterOfTwo(macs, twoRadios, 4), false, "two kinds from one router's two radios: one thing");
    check(clusterOfTwo(macs, derived, 4), false, "two kinds from a router and its extra network: one thing");
    check(clusterOfTwo(macs, three, 4), false, "three kinds, all one router");
    check(clusterOfTwo(macs, real, 4), true, "a router and a radio");
    check(clusterOfTwo(macs, realLate, 4), true, "a router with two labels and a radio");
    check(clusterOfTwo(macs, sameAsOther, 4), true, "a router and a camera that is not the router");
    check(clusterOfTwo(macs, noRoles, 4), false, "gear with no kind");
    check(clusterOfTwo(macs, real, 0), false, "nothing in range");
    check(clusterOfTwo(macs, real, 1), false, "only the first");
    // as the sketch calls it: tables it fills itself (not const), part filled
    static uint8_t filled[64][6];
    static uint8_t kinds[64];
    size_t n = 0;
    const size_t pick[] = {0, 1, 3};
    for (const size_t i : pick) {
      for (int b = 0; b < 6; ++b) filled[n][b] = macs[i][b];
      kinds[n++] = realLate[i];
    }
    check(clusterOfTwo(filled, kinds, n), true, "the sketch's own tables: a cluster");
    check(clusterOfTwo(filled, kinds, 2), false, "... and without the radio, none");
  }

  // --- a radio that cannot be switched back on ---
  {
    uint8_t s = 0;
    s = rearmStreak(s, true);
    check(rearmRestartDue(s), false, "one failed try");
    s = rearmStreak(s, true);
    check(rearmRestartDue(s), false, "two");
    s = rearmStreak(s, false);                              // a try that worked, or a frame heard
    check(s == 0 && !rearmRestartDue(s), true, "it worked: the count starts again");
    for (int i = 0; i < WIFI_REARM_FAILS_RESTART - 1; ++i) s = rearmStreak(s, true);
    check(rearmRestartDue(s), false, "one short");
    s = rearmStreak(s, true);
    check(rearmRestartDue(s), true, "three in a row: restart");
    for (int i = 0; i < 400; ++i) s = rearmStreak(s, true);
    check(s == 255 && rearmRestartDue(s), true, "the count does not wrap back to 0");
  }

  if (wrong) { std::printf("%d wrong\n", wrong); return 1; }
  std::puts("tracking, cluster and the deaf-radio restart: every case right");
  return 0;
}
