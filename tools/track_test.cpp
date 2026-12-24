// The device tracker's small rules (airwatch_v2/airwatch_track.h) and what a
// silenced fleet router says about its neighbours (fleetTie in
// airwatch_v2/airwatch_sigs.h), on a PC.
//   g++ -std=c++17 -O1 -Wall -Wextra -fsanitize=address,undefined -o /tmp/track_test tools/track_test.cpp && /tmp/track_test
#include <cstdio>
#pragma GCC diagnostic ignored "-Wunused-function"   // the shared headers carry matchers this test doesn't use
#include "../airwatch_v2/airwatch_match.h"
#include "../airwatch_v2/airwatch_sigs.h"
#include "../airwatch_v2/airwatch_track.h"

// the firmware's TIER_ order
constexpr uint8_t NONE = 0, MINOR = 1, MAYBE = 2, POLICE = 3;

static int wrong = 0;
static void check(long long got, long long want, const char* what) {
  if (got != want) { ++wrong; std::printf("WRONG: %s: got %lld, want %lld\n", what, got, want); }
}

// The slot that goes from a full cache, picked the way resolveDevice() does.
struct Slot { uint8_t tier; bool silenced; uint32_t silentMs; };
static size_t victimOf(const Slot* s, size_t n) {
  size_t v = 0;
  for (size_t i = 1; i < n; ++i)
    if (evictBefore(s[i].tier, s[i].silenced, s[i].silentMs, s[v].tier, s[v].silenced, s[v].silentMs)) v = i;
  return v;
}

int main() {
  // --- which slot goes when every one was heard in the last half minute ---
  {
    const Slot a[] = {{POLICE, false, 29000}, {MAYBE, false, 100}, {MINOR, false, 50}, {MAYBE, true, 10}};
    check(victimOf(a, 4), 3, "a silenced fleet device goes first, however lately heard");
    const Slot b[] = {{POLICE, false, 29000}, {MAYBE, false, 100}, {MINOR, false, 50}};
    check(victimOf(b, 3), 2, "then the lowest tier");
    const Slot c[] = {{POLICE, false, 29000}, {MAYBE, false, 100}, {MAYBE, false, 9000}};
    check(victimOf(c, 3), 2, "then the one silent longest");
    const Slot d[] = {{POLICE, false, 29000}, {MAYBE, false, 0}, {NONE, false, 0}};
    check(victimOf(d, 3), 2, "a POLICE alert out of range stays before a MAYBE heard this moment");
    const Slot e[] = {{POLICE, false, 200}, {POLICE, false, 12000}, {POLICE, false, 3000}};
    check(victimOf(e, 3), 1, "all POLICE: the one heard least recently, not the one alerting now");
    const Slot f[] = {{POLICE, true, 0}, {MINOR, false, 20000}};
    check(victimOf(f, 2), 0, "silenced counts as no tier at all");
    const Slot g[] = {{MAYBE, false, 500}, {MAYBE, false, 500}};
    check(victimOf(g, 2), 0, "equal: the first");
  }

  // --- a device back in the same encounter ---
  constexpr uint32_t PRESENCE = 8000;                  // PRESENCE_TIMEOUT_MS
  check(returnSounds(true, 12000, PRESENCE), true, "POLICE, out of range for 12 s and back: sounds again");
  check(returnSounds(true, PRESENCE, PRESENCE), true, "just out of range");
  check(returnSounds(true, PRESENCE - 1, PRESENCE), false, "never out of range: no second jingle");
  check(returnSounds(true, 0, PRESENCE), false, "a new encounter is announced the usual way");
  check(returnSounds(false, 25000, PRESENCE), false, "a MAYBE that comes back stays silent");

  // --- a sighting of a silenced device ---
  {
    bool silenced = true, journaled = true;            // alerted, then silenced: its line says ended=fleet
    check(sightingCounts(silenced, journaled, false), false, "silenced, no police evidence: ignored");
    check(silenced && journaled, true, "... and nothing changes");
    check(sightingCounts(silenced, journaled, true), true, "police evidence ends the silence");
    check(silenced, false, "... it is tracked again");
    check(journaled, false, "... and the POLICE alert will be written to the journal");
    journaled = true;                                  // out of range, written
    check(sightingCounts(silenced, journaled, false), true, "an alert heard again");
    check(journaled, false, "... is written again when it ends");
    silenced = true; journaled = false;                // silenced from its first frame
    check(sightingCounts(silenced, journaled, true), true, "never alerted, then police evidence");
    check(!silenced && !journaled, true, "... tracked, nothing written yet");
  }

  // --- a new-alert sound refused by the rate limit ---
  check(retryRefusedBeep(false, false), false, "a second new alert right after another: one sound covers both");
  check(retryRefusedBeep(false, true), true, "after a held-back beep that sounded late: tried again");
  check(retryRefusedBeep(true, false), true, "a held-back beep that is due: tried again, not lost");

  // --- what a silenced fleet router says about another address ---
  const uint8_t FIRE[6]    = {0x00, 0x30, 0x44, 0x12, 0x34, 0x56};   // silenced: it broadcast a fire department's name
  const uint8_t FIRE_2[6]  = {0x02, 0x30, 0x44, 0x12, 0x34, 0x56};   // an extra network of it
  const uint8_t NEXT[6]    = {0x00, 0x30, 0x44, 0x12, 0x34, 0x5A};   // four serial numbers on
  const uint8_t NEXT_2[6]  = {0x02, 0x30, 0x44, 0x12, 0x34, 0x5A};   // an extra network of that one
  const uint8_t AFTER[6]   = {0x00, 0x30, 0x44, 0x12, 0x34, 0x5E};   // four more: 8 from the fire engine's
  const uint8_t OTHER[6]   = {0x00, 0x30, 0x44, 0x77, 0x00, 0x01};
  check(macsAreSiblings(FIRE, NEXT) && macsAreSiblings(NEXT, AFTER) && !macsAreSiblings(FIRE, AFTER), true,
        "the test addresses: neighbours in a row, the ends not");
  check(macsSurelySameRouter(FIRE, FIRE_2), true, "an extra network of the same router");
  check(macsSurelySameRouter(FIRE_2, FIRE), true, "... either way round");
  check(macsSurelySameRouter(FIRE, NEXT), false, "a serial number apart is not sure");
  check(macsSurelySameRouter(FIRE_2, NEXT), false, "an extra network of the neighbour is not sure");
  check(macsSurelySameRouter(FIRE, FIRE), false, "the same address is not another network");
  const uint8_t OTHER_MAKER[6] = {0x04, 0x30, 0x44, 0x12, 0x34, 0x56};
  check(macsSurelySameRouter(FIRE, OTHER_MAKER), false, "neither locally administered: another maker");

  check(ssidIsAName("County-Mobile"), true, "a name");
  check(ssidIsAName(""), false, "no name");
  check(ssidIsAName(nullptr), false, "no text");
  check(ssidIsAName("........"), false, "a hidden network's zero bytes, as kept");
  check(ssidIsAName("  "), false, "blanks");
  check(ssidIsAName(".hidden"), true, "a name that starts with a dot");

  check(fleetTie(FIRE, false, FIRE, false), FLEET_TIE_SURE, "the silenced router itself");
  check(fleetTie(FIRE, false, FIRE, true), FLEET_TIE_SURE, "... whatever else it says");
  check(fleetTie(FIRE, false, FIRE_2, true), FLEET_TIE_SURE, "its extra network, named or not");
  check(fleetTie(FIRE, false, NEXT, false), FLEET_TIE_NEIGHBOUR, "a nameless neighbour: its second radio, silenced");
  check(fleetTie(FIRE, false, NEXT, true), FLEET_TIE_NONE,
        "a neighbour with a name of its own: the patrol car bought with the fire engine alerts");
  check(fleetTie(FIRE, false, AFTER, false), FLEET_TIE_NONE, "8 apart: not a neighbour");
  check(fleetTie(FIRE, false, OTHER, false), FLEET_TIE_NONE, "another router altogether");
  // NEXT silenced as a neighbour of FIRE:
  check(fleetTie(NEXT, true, AFTER, false), FLEET_TIE_NONE, "silenced as a neighbour: not passed down the batch");
  check(fleetTie(NEXT, true, NEXT, false), FLEET_TIE_NEIGHBOUR, "... it stays silenced itself");
  check(fleetTie(NEXT, true, NEXT_2, false), FLEET_TIE_NEIGHBOUR, "... with its own extra network");
  check(fleetTie(NEXT, true, NEXT, true), FLEET_TIE_NONE, "... until it gives its name");
  check(fleetTie(NEXT, true, NEXT_2, true), FLEET_TIE_NONE, "... or its extra network gives one");
  // the rule for labels, the quiet list, hush and known units has not changed
  check(macsAreSiblings(FIRE, NEXT), true, "macsAreSiblings is as wide as before");

  if (wrong) { std::printf("%d wrong\n", wrong); return 1; }
  std::puts("tracker rules and fleet neighbours: every case right");
  return 0;
}
