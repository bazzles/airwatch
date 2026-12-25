// The device tracker's small rules (airwatch_v2/airwatch_track.h) and what a
// silenced fleet router says about its neighbours (fleetTie in
// airwatch_v2/airwatch_sigs.h), on a PC.
//   g++ -std=c++17 -O1 -Wall -Wextra -fsanitize=address,undefined -o /tmp/track_test tools/track_test.cpp && /tmp/track_test
#include <cstdio>
#include <cstring>
#include <initializer_list>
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

  // --- a laptop that searches for a fire department's network ---
  {
    check(isFireSearchName("HENRICOFIRE"), true, "the fire department's network");
    check(isFireSearchName("HENRICOFIRE-GUEST"), true, "and its others");
    check(isFireSearchName("HCPS"), false, "a school's is not: a school officer may know it");
    check(isFireSearchName("GOVT"), false, "nor the county's");
    check(isFireSearchName(""), false, "nor a search for any network");
    check(fleetNameFrameWanted(0x04, "HENRICOFIRE"), true, "a search for it is passed on");
    check(fleetNameFrameWanted(0x04, "WIRELESSFIRELESS2.4"), false, "a search for another fleet name is not");
    for (uint8_t st : {0x08, 0x05, 0x00, 0x02}) check(fleetNameFrameWanted(st, "HCPS"), true, "beacons, answers and joins are, as before");
    check(fleetNameFrameWanted(0x0B, "HENRICOFIRE"), false, "nothing else is");
    bool ign = false;
    classifySsid("HENRICOFIRE", ign);
    check(ign, true, "it is still a fleet's name");
    check(ssidBeatsFleet(classifySsid("GOVT", ign)), false, "govt is nobody's own name");
    check(ssidBeatsFleet(classifySsid("SHERIFF-5", ign)), true, "a sheriff's is an agency's");

    FireAsker t[3] = {};
    const uint8_t a[6] = {0x70, 1, 2, 3, 4, 5}, b[6] = {0x70, 1, 2, 3, 4, 6}, c[6] = {0x70, 1, 2, 3, 4, 7},
                  d[6] = {0x70, 1, 2, 3, 4, 8}, group[6] = {0x01, 1, 2, 3, 4, 5}, zero[6] = {};
    check(fireAsks(t, 3, a), false, "never searched for it");
    check(fireAsks(t, 3, zero), false, "an empty slot is nobody");
    fireAskNote(t, 3, a, false, 1000);
    check(fireAsks(t, 3, a), true, "searched for it");
    check(fireAsks(t, 3, b), false, "the next serial number did not");
    fireAskNote(t, 3, a, true, 2000);
    check(fireAsks(t, 3, a), false, "and for an agency's too: alerts as ever");
    fireAskNote(t, 3, a, false, 3000);
    check(fireAsks(t, 3, a), false, "whatever it searches for next");
    fireAskNote(t, 3, b, true, 4000);
    fireAskNote(t, 3, b, false, 5000);
    check(fireAsks(t, 3, b), false, "the agency's first: the same");
    fireAskNote(t, 3, c, false, 6000);
    fireAskNote(t, 3, group, false, 6500);
    check(fireAsks(t, 3, c), true, "a group address takes no slot");
    fireAskNote(t, 3, d, false, 7000);                       // full: a, last at 3000, goes
    check(fireAsks(t, 3, c) && fireAsks(t, 3, d), true, "full: the newer ones stay");
    fireAskNote(t, 3, a, false, 8000);                       // b goes
    check(fireAsks(t, 3, a), true, "the oldest had gone, and starts again");
    FireAsker w[2] = {};                                     // the clock wraps after 49 days
    fireAskNote(w, 2, a, false, 0xFFFFFF00u);
    fireAskNote(w, 2, b, false, 0x10u);
    fireAskNote(w, 2, c, false, 0x20u);
    check(!fireAsks(w, 2, a) && fireAsks(w, 2, b) && fireAsks(w, 2, c), true, "the oldest goes across the wrap too");
  }

  // --- a device back in the same encounter ---
  constexpr uint32_t PRESENCE = 8000;                  // PRESENCE_TIMEOUT_MS
  constexpr uint32_t ENCOUNTER = 30000;                // ENCOUNTER_GAP_MS
  check(returnSounds(true, false, 6, 20000, PRESENCE), true, "POLICE, out of range for 20 s and back: sounds again");
  check(returnSounds(true, false, 6, 2 * PRESENCE, PRESENCE), true, "twice the presence time: gone");
  check(returnSounds(true, false, 6, 2 * PRESENCE - 1, PRESENCE), false, "less: the channel plan may have missed it");
  check(returnSounds(true, false, 6, 0, PRESENCE), false, "a new encounter is announced the usual way");
  check(returnSounds(false, false, 6, 25000, PRESENCE), false, "a MAYBE that comes back stays silent");
  check(returnSounds(true, true, 6, 25000, PRESENCE), false, "it has sounded again once this encounter");
  check(returnSounds(true, false, 0, 20000, PRESENCE), true, "Bluetooth (no channel)");
  check(returnSounds(true, false, 36, 20000, PRESENCE), true, "5 GHz, not a radar channel");
  check(returnSounds(true, false, 149, 20000, PRESENCE), true, "5 GHz, above the radar channels");
  check(returnSounds(true, false, 52, 20000, PRESENCE), false, "the first radar channel: a gap says nothing");
  check(returnSounds(true, false, 100, 29000, PRESENCE), false, "a radar channel, however long");
  check(returnSounds(true, false, 144, 20000, PRESENCE), false, "the last radar channel");
  {
    // Parked for ten minutes in range of a POLICE router, as noteSighting() asks:
    // how many times does the new-alert sound come again?
    auto replays = [&](uint8_t channel, uint32_t everyMs) {
      int n = 0;
      bool soundedBack = false;                          // cleared by a new encounter only
      for (uint32_t t = everyMs; t <= 600000; t += everyMs)
        if (returnSounds(true, soundedBack, channel, everyMs, PRESENCE)) { soundedBack = true; ++n; }
      return n;
    };
    check(replays(6, 9000), 0, "heard every 9 s (was: the new-alert sound 66 times in ten minutes)");
    check(replays(100, 9000), 0, "... on a radar channel");
    check(replays(100, 25000), 0, "a radar channel heard every 25 s, as its plan gives");
    check(replays(6, 17000), 1, "really in and out of range every 17 s: once, not 35 times");
    check(replays(6, ENCOUNTER - 1), 1, "... every half minute: once (longer is a new encounter)");
  }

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
  check(refusedBeep(false, false), REFUSED_DROP, "a second new alert right after another: one sound covers both");
  check(refusedBeep(false, true), REFUSED_RETRY, "after a held-back beep that sounded late: tried again");
  check(refusedBeep(true, false), REFUSED_ASK_AGAIN, "a held-back beep that is due: asked about again, not played unasked");
  check(refusedBeep(true, true), REFUSED_ASK_AGAIN, "... also when the one before it was a late one (its other radio)");
  constexpr uint32_t RECHECK = 1000;                   // HUSH_RECHECK_MS
  check(heldBackAsk(true, false, true, 400, RECHECK), true, "the regular check, heard since the last one");
  check(heldBackAsk(true, false, true, 1001, RECHECK), false, "... not heard since: it lingers, not asked");
  check(heldBackAsk(true, false, false, 400, RECHECK), false, "between two checks: not asked");
  check(heldBackAsk(true, true, false, 400, RECHECK), true, "refused by the rate limit: asked on the next pass");
  check(heldBackAsk(true, true, false, 5000, RECHECK), true, "... also when that was its last frame for a while");
  check(heldBackAsk(false, true, true, 0, RECHECK), false, "not held back: nothing to ask");
  // (two radios of one router due in one pass: tools/hush_test.cpp)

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

  const uint8_t NONE_ = FLEET_TIE_NONE, NB = FLEET_TIE_NEIGHBOUR, DV = FLEET_TIE_DERIVED;
  const uint8_t PLUS1[6]   = {0x00, 0x30, 0x44, 0x12, 0x34, 0x57};   // the next serial number
  const uint8_t DERIV1[6]  = {0x02, 0x30, 0x44, 0x12, 0x34, 0x57};   // derived: first byte and a step
  const uint8_t FIRE_3[6]  = {0x06, 0x30, 0x44, 0x12, 0x34, 0x58};   // another derived network, two on
  check(fleetTie(FIRE, NONE_, FIRE, false), FLEET_TIE_SURE, "the silenced router itself");
  check(fleetTie(FIRE, NONE_, FIRE, true), FLEET_TIE_SURE, "... whatever else it says");
  check(fleetTie(FIRE, FLEET_TIE_SURE, FIRE_2, true), FLEET_TIE_SURE, "its extra network, named or not");
  check(fleetTie(FIRE, NONE_, NEXT, false), FLEET_TIE_NEIGHBOUR, "a nameless neighbour: its second radio, silenced");
  check(fleetTie(FIRE, NONE_, NEXT, true), FLEET_TIE_NONE,
        "a neighbour with a name of its own: the patrol car bought with the fire engine alerts");
  check(fleetTie(FIRE, NONE_, PLUS1, true), FLEET_TIE_NONE, "... also the very next number (the cost: see below)");
  check(fleetTie(FIRE, NONE_, AFTER, false), FLEET_TIE_NONE, "8 apart: not a neighbour");
  check(fleetTie(FIRE, NONE_, OTHER, false), FLEET_TIE_NONE, "another router altogether");
  // a derived address a step away is an extra network: silenced whatever it is called, as before this rule
  check(fleetTie(FIRE, NONE_, DERIV1, true), FLEET_TIE_DERIVED, "derived, first byte and a step, with a name: silenced");
  check(fleetTie(FIRE, NONE_, DERIV1, false), FLEET_TIE_DERIVED, "... and without");
  check(fleetTie(FIRE_2, NONE_, FIRE_3, true), FLEET_TIE_DERIVED, "the fleet name on a derived address, another one next to it");
  check(fleetTie(FIRE, NONE_, NEXT_2, true), FLEET_TIE_DERIVED, "(the neighbour's extra network too: nothing tells them apart)");
  check(fleetTie(FIRE_2, NONE_, NEXT, true), FLEET_TIE_NONE, "the fleet name on a derived address: a named serial number near it alerts");
  check(fleetTie(FIRE_2, NONE_, NEXT, false), FLEET_TIE_NEIGHBOUR, "... a nameless one is silenced");
  // NEXT silenced as a neighbour of FIRE:
  check(fleetTie(NEXT, NB, AFTER, false), FLEET_TIE_NONE, "silenced as a neighbour: not passed down the batch");
  check(fleetTie(NEXT, NB, NEXT, false), FLEET_TIE_NEIGHBOUR, "... it stays silenced itself");
  check(fleetTie(NEXT, NB, NEXT_2, false), FLEET_TIE_NEIGHBOUR, "... with its own extra network");
  check(fleetTie(NEXT, NB, NEXT, true), FLEET_TIE_NONE, "... until it gives its name");
  check(fleetTie(NEXT, NB, NEXT_2, true), FLEET_TIE_NONE, "... or its extra network gives one");
  // NEXT_2 silenced as a derived address near FIRE:
  check(fleetTie(NEXT_2, DV, NEXT_2, true), FLEET_TIE_DERIVED, "silenced as derived: stays, whatever it is called");
  check(fleetTie(NEXT_2, DV, NEXT, true), FLEET_TIE_NONE, "... but does not silence the named router it belongs to");
  check(fleetTie(NEXT_2, DV, NEXT, false), FLEET_TIE_NEIGHBOUR, "... a nameless one, as a neighbour");
  check(fleetTie(NEXT_2, DV, AFTER, false), FLEET_TIE_NONE, "... and is not passed down the batch");
  // the rule for labels, the quiet list, hush and known units has not changed
  check(macsAreSiblings(FIRE, NEXT), true, "macsAreSiblings is as wide as before");

  // --- the same over a device cache, frame by frame, the way the board does it ---
  // (fleetRider, fleetFrame, fleetSilence, fleetLiftable, fleetLetGoRiders and
  // airwatch_sigs.h's fleetMarkSilenced / fleetRiderGone: the board's own walks;
  // hear() is the few lines of evaluateAddressEvidence(), suppressDevice() and
  // noteSighting() around them)
  {
    struct Dev {
      bool     valid, suppressed, rider;
      uint8_t  tiedBy, mac[6], riderOf[6], tier;
      uint32_t lastSeen, riderTiedAt, guessTiedAt;
      char     ssid[33];
    };
    constexpr size_t N = 8;
    constexpr uint32_t GAP = 30000;
    Dev cache[N];
    uint32_t now = 100000;
    int lifted = 0, ridersLetGo = 0, restarts = 0;   // restarts: entries given a new encounter while still held
    auto reset = [&]() { memset(cache, 0, sizeof(cache)); now = 100000; lifted = 0; ridersLetGo = 0; restarts = 0; };
    auto fresh = [&](Dev& d, const uint8_t* mac) { memset(&d, 0, sizeof(d)); d.valid = true; memcpy(d.mac, mac, 6); };
    // (resolveDevice: a new encounter after the gap, for a rider whose router has gone,
    // or for a router silenced on a guess with no fleet router behind it for some minutes)
    auto slot = [&](const uint8_t* mac) -> Dev* {
      for (Dev& d : cache)
        if (d.valid && memcmp(d.mac, mac, 6) == 0) {
          if ((now - d.lastSeen) >= GAP || fleetSilenceOver(cache, N, d, now, GAP, FLEET_GUESS_HOLD_MS)) { fresh(d, mac); ++restarts; }
          return &d;
        }
      for (Dev& d : cache) if (!d.valid) { fresh(d, mac); return &d; }
      return nullptr;
    };
    auto find = [&](const uint8_t* mac) -> const Dev* {
      for (const Dev& d : cache) if (d.valid && memcmp(d.mac, mac, 6) == 0) return &d;
      return nullptr;
    };
    auto silencedAs = [&](const uint8_t* mac) -> int {          // -1: not silenced (or not tracked)
      const Dev* d = find(mac);
      return (d && d->suppressed) ? d->tiedBy : -1;
    };
    auto age = [&](const uint8_t* mac) -> long long { const Dev* d = find(mac); return d ? static_cast<long long>(now - d->lastSeen) : -1; };
    auto alerting = [&](const uint8_t* mac) { const Dev* d = find(mac); return d && !d->suppressed && d->tier == MAYBE; };
    const auto silence = [](Dev& d) { d.suppressed = true; d.tier = NONE; };
    // (letGoRidersOf: startEncounter closes the entry, fleetLetGoRiders frees it)
    auto letGoRiders = [&](const uint8_t* router) {
      fleetLetGoRiders(cache, N, router, [&](Dev& o) {
        uint8_t own[6];
        memcpy(own, o.mac, 6);
        fresh(o, own);
        o.lastSeen = now;
        ++ridersLetGo;
      });
    };
    // (suppressDevice)
    auto suppress = [&](const uint8_t* mac, bool fleetName, const uint8_t* a2, const uint8_t* a1, const uint8_t* a3,
                        const char* name, uint8_t how) {
      Dev* d = slot(mac);
      d->lastSeen = now;
      if (memcmp(mac, a2, 6) == 0 && ssidReplaces(d->ssid, name)) snprintf(d->ssid, sizeof(d->ssid), "%s", name);
      fleetMarkSilenced(cache, N, *d, fleetName, a2, a1, a3, now, GAP, POLICE);
      fleetSilence(cache, N, *d, how, now, GAP, POLICE, silence);
    };
    // (noteSighting)
    auto sight = [&](const uint8_t* mac, uint8_t tier, const char* name) {
      Dev* d = slot(mac);
      d->lastSeen = now;
      const bool onGuess = d->suppressed && !fleetTieIsSure(d->tiedBy);
      bool journaled = false;
      if (!sightingCounts(d->suppressed, journaled, tier >= POLICE)) return;
      d->tiedBy = FLEET_TIE_NONE;
      if (onGuess) letGoRiders(mac);
      if (tier > d->tier) d->tier = tier;
      if (ssidReplaces(d->ssid, name)) snprintf(d->ssid, sizeof(d->ssid), "%s", name);
    };
    enum { OWN = 0, FLEET = 1, POLICE_NAME = 2 };
    // A frame from addr2 (every test address matches a MAYBE maker) to addr1.
    // addr1 nullptr: a beacon, or another management frame sent to everybody.
    // name: addr2's own network name in a beacon / probe response, or nullptr.
    // data: a data frame (the default for a frame sent to somebody); false: a
    // management frame that is no join request (a scan answer, an action frame).
    // addr3: the frame's third address when it is neither end (through()
    // below): the router's gateway address on what a client sends out and on
    // the router's own broadcasts. nullptr: the receiver's (data) or the sender's.
    auto frame = [&](const uint8_t* addr2, const uint8_t* addr1, const char* name, int kind, bool data,
                     const uint8_t* addr3 = nullptr) {
      now += 100;
      const uint8_t BROADCAST[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
      const uint8_t* a1 = addr1 ? addr1 : BROADCAST;
      const uint8_t* a3 = addr3 ? addr3 : (addr1 && data) ? addr1 : addr2;
      const bool tracked3 = addr3 && !(addr3[0] & 0x02);         // (prefixMatch3, as tracked1 below)
      // A router's extra network on a derived address (02:...) gets an entry only
      // for a beacon or scan answer of its own: named in somebody else's frame it
      // has no signature (prefixMatch1 looks at the makers' own prefixes only).
      const bool tracked1 = addr1 && !(addr1[0] & 0x02);
      if (name && kind == FLEET) {                               // its own fleet name
        suppress(addr2, true, addr2, a1, a3, name, FLEET_TIE_NONE);
        return;
      }
      const bool namesItself = name && ssidIsAName(name);
      FleetTie tie = FLEET_TIE_NONE;
      const int rider = fleetRider(cache, N, addr2, a1, a3, now, GAP, namesItself, &tie, POLICE);
      if (rider < 0 && namesItself) {                            // liftNeighbourSilence
        const int i = fleetLiftable(cache, N, addr2, now, GAP);
        if (i >= 0) { fleetLetGo(cache[i]); ++lifted; letGoRiders(addr2); }
      }
      if (rider >= 0 && kind != POLICE_NAME) {
        FleetTie senderTie = FLEET_TIE_NONE;
        const FleetFrame rides = fleetFrame(cache, N, addr2, a1, a3, data, namesItself, now, GAP, &senderTie);
        if (rides == FLEET_FRAME_SENDER) {
          suppress(addr2, false, addr2, a1, a3, name, senderTie);
          return;
        }
        if (rides == FLEET_FRAME_ALL) {
          // each address by the frame's tie, or by its own when it has given its name (fleetRideTie)
          const auto ride = [&](const uint8_t* mac, bool self, const char* said) {
            const FleetTie t = fleetRideTie(cache, N, mac, tie, self, now, GAP, POLICE);
            if (t != FLEET_TIE_NONE) suppress(mac, false, addr2, a1, a3, said, t);
          };
          ride(addr2, namesItself, name);
          if (tracked1) ride(addr1, false, nullptr);
          if (tracked3) ride(addr3, false, nullptr);
          return;
        }
      }
      sight(addr2, kind == POLICE_NAME ? POLICE : MAYBE, name);
      if (tracked1) sight(addr1, MINOR, nullptr);                // named in somebody else's frame
      if (tracked3) sight(addr3, MINOR, nullptr);
    };
    // a data frame from addr2 to addr1 (nullptr: to everybody) whose third address is neither of them
    auto through = [&](const uint8_t* addr2, const uint8_t* addr1, const uint8_t* addr3) {
      frame(addr2, addr1, nullptr, OWN, true, addr3);
    };
    auto hear = [&](const uint8_t* addr2, const uint8_t* addr1, const char* name, int kind = OWN) {
      frame(addr2, addr1, name, kind, addr1 != nullptr);
    };
    // a management frame that ties nobody, sent to addr1
    auto answer = [&](const uint8_t* addr2, const uint8_t* addr1, const char* name) {
      frame(addr2, addr1, name, OWN, false);
    };
    const uint8_t LAPTOP[6] = {0x00, 0x30, 0x44, 0x90, 0x00, 0x01};

    reset();                                 // the fire engine first, then the patrol car bought with it
    hear(FIRE, nullptr, "ENGINE-7", FLEET);
    check(silencedAs(FIRE), NONE_, "the fleet router is silenced by its own name");
    hear(NEXT, nullptr, "County-Mobile");
    check(alerting(NEXT), true, "fleet first, then a named neighbour: it alerts");
    hear(AFTER, nullptr, nullptr);
    check(alerting(AFTER), true, "... and what is next to that one, 8 from the fleet router");
    hear(FIRE, nullptr, "ENGINE-7", FLEET);
    check(alerting(NEXT), true, "the fleet name heard again does not cut the named neighbour short");

    reset();                                 // the other way round
    hear(NEXT, nullptr, "County-Mobile");
    check(alerting(NEXT), true, "a router with a name of its own alerts");
    hear(FIRE, nullptr, "ENGINE-7", FLEET);
    check(alerting(NEXT), true, "neighbour first, then the fleet: it goes on alerting");
    hear(NEXT, nullptr, "County-Mobile");
    check(alerting(NEXT), true, "... and at its next beacon");

    reset();                                 // nameless first (a data frame), then its beacon
    hear(FIRE, nullptr, "ENGINE-7", FLEET);
    hear(NEXT, LAPTOP, nullptr);
    check(silencedAs(NEXT), NB, "a nameless neighbour of the fleet router is silenced, as a neighbour");
    check(silencedAs(LAPTOP), NB, "... with what it talks to");
    hear(AFTER, nullptr, nullptr);
    check(alerting(AFTER), true, "... and does not pass it on to its own neighbour");
    hear(NEXT, nullptr, nullptr);
    check(silencedAs(NEXT), NB, "still nameless: still silenced");
    hear(NEXT, nullptr, "........");
    check(silencedAs(NEXT), NB, "a hidden network's name is no name");
    check(lifted, 0, "nothing let go so far");
    hear(NEXT, nullptr, "County-Mobile");
    check(lifted, 1, "it gives its name: let go");
    check(alerting(NEXT), true, "... and alerts from that frame on");
    hear(NEXT, LAPTOP, nullptr);
    check(alerting(NEXT), true, "its later data frames do not silence it again");
    check(ridersLetGo, 1, "the laptop silenced only for talking to it is let go with it");
    check(silencedAs(LAPTOP), -1, "... and no longer silenced");

    reset();                                 // a neighbour that turns out to be the fleet's too
    hear(FIRE, nullptr, "ENGINE-7", FLEET);
    hear(NEXT, LAPTOP, nullptr);
    hear(NEXT, nullptr, "ENGINE-7", FLEET);
    check(silencedAs(NEXT), NONE_, "silenced as a neighbour, then its own fleet name: surely now");
    hear(AFTER, nullptr, "County-Mobile");
    check(alerting(AFTER), true, "its own named neighbour still alerts");

    reset();                                 // a laptop on the fire engine's router
    hear(FIRE, nullptr, "ENGINE-7", FLEET);
    hear(LAPTOP, FIRE, nullptr);
    check(silencedAs(LAPTOP), NONE_, "traffic to the fleet router itself: silenced surely");
    hear(NEXT, nullptr, nullptr);            // nameless neighbour, silenced as one
    hear(NEXT, FIRE, nullptr);
    check(silencedAs(NEXT), NONE_, "a neighbour that sends to the fleet router: the surer tie counts (addr1 over addr2)");
    hear(NEXT, nullptr, "County-Mobile");
    check(silencedAs(NEXT), NONE_, "... and a name no longer lets it go");
    check(lifted, 0, "... nothing let go");

    reset();                                 // the fire engine's own extra networks
    hear(FIRE, nullptr, "ENGINE-7", FLEET);
    hear(FIRE_2, nullptr, "Crew-WiFi");
    check(silencedAs(FIRE_2), NONE_, "an extra network on the same address: silenced surely, whatever its name");
    hear(DERIV1, nullptr, "Crew-Guest");
    check(silencedAs(DERIV1), DV, "an extra network a step away: silenced whatever its name");
    hear(DERIV1, nullptr, "Crew-Guest");
    check(silencedAs(DERIV1), DV, "... and at every beacon after");
    check(lifted, 0, "... never let go for its name");
    hear(PLUS1, nullptr, "Crew-5G");
    check(alerting(PLUS1), true, "the cost: its second radio on the next serial number, with a name no fleet rule knows, alerts");

    reset();                                 // an alert already sounding is cut short when the fleet name comes
    hear(DERIV1, nullptr, "Crew-Guest");
    hear(PLUS1, nullptr, nullptr);
    check(alerting(DERIV1) && alerting(PLUS1), true, "heard before the fleet name: both alert");
    hear(FIRE, nullptr, "ENGINE-7", FLEET);
    check(silencedAs(DERIV1), DV, "the fleet name is heard: the derived network stops at once");
    check(silencedAs(PLUS1), NB, "... and the nameless radio next to it");

    reset();                                 // police evidence always wins
    hear(FIRE, nullptr, "ENGINE-7", FLEET);
    hear(NEXT, LAPTOP, nullptr);
    hear(NEXT, nullptr, "STATE-POLICE-12", POLICE_NAME);
    check(silencedAs(NEXT), -1, "a silenced neighbour that gives a police name is tracked again");
    check(find(NEXT) && find(NEXT)->tier == POLICE, true, "... as POLICE");
    hear(FIRE, nullptr, "ENGINE-7", FLEET);
    check(silencedAs(NEXT), -1, "... and the fleet name does not silence a POLICE alert");

    // --- where the neighbour rule meets the rider rule ---
    // (NEXT is the patrol car's router, four serial numbers from the fire engine's)
    reset();                                 // 1: a nameless management frame between its data frame and its beacon
    hear(FIRE, nullptr, "ENGINE-7", FLEET);
    hear(NEXT, nullptr, nullptr);
    check(silencedAs(NEXT), NB, "a nameless neighbour is silenced, as a neighbour");
    answer(NEXT, LAPTOP, nullptr);           // an action frame, an authentication answer
    check(silencedAs(NEXT), NB, "a management frame of its own does not make it surely the fleet's");
    hear(NEXT, nullptr, "County-Mobile");
    check(lifted, 1, "... so its name lets it go");
    check(alerting(NEXT), true, "... and it alerts");
    for (int i = 0; i < 5; ++i) {
      now += 5000;
      hear(FIRE, nullptr, "ENGINE-7", FLEET);
      hear(NEXT, nullptr, "County-Mobile");
      answer(NEXT, LAPTOP, nullptr);
    }
    check(alerting(NEXT), true, "25 s on, both still heard: it still alerts");
    check(silencedAs(FIRE), NONE_, "... and the fire engine's router is still silenced");
    hear(AFTER, nullptr, nullptr);
    check(alerting(AFTER), true, "the next router of the batch is not silenced through it");

    reset();                                 // 1b: the nameless management frame is the first thing heard from it
    hear(FIRE, nullptr, "ENGINE-7", FLEET);
    answer(NEXT, LAPTOP, nullptr);
    check(silencedAs(NEXT), NB, "first heard in a nameless management frame: silenced as a neighbour, not surely");
    hear(AFTER, nullptr, nullptr);
    check(alerting(AFTER), true, "... it silences nothing next to it");
    hear(NEXT, nullptr, "County-Mobile");
    check(lifted, 1, "... and its name lets it go");
    check(alerting(NEXT), true, "... to alert");

    reset();                                 // 1c: ... and it is addressed to the fire engine's router
    hear(FIRE, nullptr, "ENGINE-7", FLEET);
    answer(NEXT, FIRE, nullptr);
    check(silencedAs(NEXT), NB, "a nameless answer to the fleet router: the sender's own tie counts, not the frame's surest");
    hear(NEXT, nullptr, "County-Mobile");
    check(alerting(NEXT), true, "... so its name lets it go");
    hear(FIRE, nullptr, "........");
    answer(FIRE, NEXT, nullptr);
    check(silencedAs(FIRE), NONE_, "the fleet router's own frames keep it silenced, surely");
    check(alerting(NEXT), true, "... and silence nothing they are addressed to");

    reset();                                 // 2: it alerts by its name and answers the scanning fire engine
    hear(NEXT, nullptr, "County-Mobile");
    hear(FIRE, nullptr, "ENGINE-7", FLEET);
    answer(NEXT, FIRE, "County-Mobile");     // its probe response to the fire engine's router
    check(alerting(NEXT), true, "a named neighbour's answer to a scanning fleet router does not silence it");
    for (int i = 0; i < 5; ++i) {
      now += 5000;
      hear(FIRE, nullptr, "ENGINE-7", FLEET);
      answer(NEXT, FIRE, "County-Mobile");
      hear(NEXT, nullptr, "County-Mobile");
    }
    check(alerting(NEXT), true, "... however often");
    answer(NEXT, FIRE, nullptr);             // (an answer without its name, later in the encounter)
    check(alerting(NEXT), true, "... nor a nameless one, once it has given its name");
    reset();                                 // 2c: the same from a router that is nobody's neighbour
    hear(OTHER, nullptr, "County-Mobile");
    hear(FIRE, nullptr, "ENGINE-7", FLEET);
    answer(OTHER, FIRE, "County-Mobile");
    check(alerting(OTHER), true, "(a router elsewhere in the numbers answers the fleet router: not silenced, as before)");
    reset();                                 // ... and the fleet router's own radios keep the silence
    hear(FIRE, nullptr, "ENGINE-7", FLEET);
    answer(PLUS1, LAPTOP, nullptr);
    check(silencedAs(PLUS1), NB, "the fleet router's nameless second radio is silenced by its own frames");
    answer(FIRE_2, LAPTOP, "Crew-WiFi");
    check(silencedAs(FIRE_2), NONE_, "its extra network on the same address: surely, by a scan answer too");
    answer(DERIV1, LAPTOP, "Crew-Guest");
    check(silencedAs(DERIV1), DV, "its extra network a step away: as a derived address");
    check(find(LAPTOP) && find(LAPTOP)->suppressed, false, "... and none of those answers silences the device that scanned");

    reset();                                 // 3: the patrol car's laptop is heard before its router's name
    hear(FIRE, nullptr, "ENGINE-7", FLEET);
    hear(LAPTOP, NEXT, nullptr);
    check(silencedAs(LAPTOP), NB, "a laptop talking to a nameless neighbour of the fleet router is silenced");
    check(find(LAPTOP)->rider, true, "... as a rider");
    check(silencedAs(NEXT), NB, "... with that router");
    hear(NEXT, nullptr, "County-Mobile");
    check(lifted, 1, "the router gives its name: let go");
    check(ridersLetGo, 1, "... and the laptop silenced through it with it");
    check(find(LAPTOP) == nullptr, true, "... its slot freed: it sent nothing, so its next frame starts its encounter");
    hear(LAPTOP, NEXT, nullptr);
    check(alerting(LAPTOP), true, "the laptop alerts at its next frame, the fire engine still heard");
    check(alerting(NEXT), true, "... beside its router: two devices of the patrol car");
    for (int i = 0; i < 24; ++i) {
      now += 5000;
      hear(FIRE, nullptr, "ENGINE-7", FLEET);
      hear(NEXT, nullptr, "County-Mobile");
      hear(LAPTOP, NEXT, nullptr);
    }
    check(alerting(LAPTOP) && alerting(NEXT), true, "two minutes on, all three still heard: both still alert");
    check(silencedAs(FIRE), NONE_, "... and the fire engine's router is still silenced");

    reset();                                 // ... the same when police evidence brings the router back
    hear(FIRE, nullptr, "ENGINE-7", FLEET);
    hear(LAPTOP, NEXT, nullptr);
    hear(NEXT, nullptr, "STATE-POLICE-12", POLICE_NAME);
    check(ridersLetGo, 1, "a silenced neighbour that gives a police name takes its laptop with it");
    hear(LAPTOP, NEXT, nullptr);
    check(alerting(LAPTOP), true, "... which alerts at its next frame");

    reset();                                 // 3b: ... and when the router is not heard for half a minute first
    hear(FIRE, nullptr, "ENGINE-7", FLEET);  // (a radar channel), so its name starts a new encounter
    hear(LAPTOP, NEXT, nullptr);
    for (int i = 0; i < 7; ++i) {            // 35 s: the fire engine's beacons and the laptop's own scans only
      now += 5000;
      hear(FIRE, nullptr, "ENGINE-7", FLEET);
      answer(LAPTOP, nullptr, nullptr);      // a probe request: a management frame to everybody
    }
    check(silencedAs(LAPTOP), NB, "its router unheard for 35 s beside the fire engine: the laptop stays silenced");
    hear(NEXT, nullptr, "County-Mobile");
    check(alerting(NEXT), true, "the router comes back under its name as a new encounter: it alerts");
    check(lifted, 0, "... with nothing lifted: its silenced encounter was over");
    hear(LAPTOP, NEXT, nullptr);
    check(alerting(LAPTOP), true, "... and the laptop is let go at its next frame all the same");
    for (int i = 0; i < 24; ++i) {
      now += 5000;
      hear(FIRE, nullptr, "ENGINE-7", FLEET);
      hear(NEXT, nullptr, "County-Mobile");
      hear(LAPTOP, NEXT, nullptr);
    }
    check(alerting(LAPTOP) && alerting(NEXT), true, "two minutes on, all three still heard: both still alert");
    check(silencedAs(FIRE), NONE_, "... and the fire engine's router is still silenced");

    reset();                                 // ... or when the router's silenced entry was pushed out of a full cache
    hear(FIRE, nullptr, "ENGINE-7", FLEET);
    hear(LAPTOP, NEXT, nullptr);
    for (Dev& d : cache) if (d.valid && memcmp(d.mac, NEXT, 6) == 0) d.valid = false;
    hear(LAPTOP, nullptr, nullptr);
    check(silencedAs(LAPTOP), NB, "its router's entry gone, the router not heard since: still silenced");
    hear(NEXT, nullptr, "County-Mobile");
    hear(LAPTOP, NEXT, nullptr);
    check(alerting(LAPTOP) && alerting(NEXT), true, "the router heard again under its name: both alert");

    reset();                                 // ... but not while that router is still silenced itself
    hear(FIRE, nullptr, "ENGINE-7", FLEET);
    hear(LAPTOP, NEXT, nullptr);
    for (int i = 0; i < 8; ++i) {
      now += 5000;
      hear(FIRE, nullptr, "ENGINE-7", FLEET);
      hear(NEXT, nullptr, nullptr);          // nameless: silenced as a neighbour each time
      answer(LAPTOP, nullptr, nullptr);
    }
    check(silencedAs(NEXT), NB, "a neighbour that never gives a name stays silenced");
    check(silencedAs(LAPTOP), NB, "... and so does the laptop seen using it");

    reset();                                 // 4: the patrol router hides its name in beacons, gives it in scan answers
    hear(FIRE, nullptr, "ENGINE-7", FLEET);
    answer(NEXT, LAPTOP, "County-Mobile");
    check(alerting(NEXT), true, "a neighbour that answers a scan with its name alerts");
    for (int k = 0; k < 3; ++k) {
      hear(NEXT, nullptr, "........");       // a hidden network's zero bytes, kept as dots
      hear(NEXT, nullptr, "........");
      check(alerting(NEXT), true, "its beacons with the name hidden do not take the name back: it goes on alerting");
      hear(LAPTOP, NEXT, nullptr);
      check(alerting(LAPTOP), true, "... and so does the laptop that uses it");
      now += 5000;
      hear(FIRE, nullptr, "ENGINE-7", FLEET);
      answer(NEXT, LAPTOP, "County-Mobile");
    }
    check(lifted, 0, "... never silenced, so never let go");
    check(ridersLetGo, 0, "... and no laptop sent round with it");
    check(strcmp(find(NEXT)->ssid, "County-Mobile"), 0, "the name it gave is the one kept");
    check(ssidReplaces("County-Mobile", "........"), false, "a hidden name does not replace a name");
    check(ssidReplaces("County-Mobile", ""), false, "... nor does none");
    check(ssidReplaces("County-Mobile", nullptr), false, "... (or no name field at all)");
    check(ssidReplaces("County-Mobile", "County-Guest"), true, "another name does");
    check(ssidReplaces("", "........"), true, "a hidden name is kept where there was none (the log shows it)");
    check(ssidReplaces("........", "County-Mobile"), true, "... and gives way to a name");

    reset();                                 // a fire engine's own laptop is not let go that way
    hear(FIRE, nullptr, "ENGINE-7", FLEET);
    hear(LAPTOP, FIRE, nullptr);
    check(find(LAPTOP)->rider, true, "a laptop on the fleet router is a rider");
    hear(NEXT, LAPTOP, nullptr);             // a nameless neighbour sends to that laptop
    check(silencedAs(NEXT), NB, "a rider passes nothing on: the neighbour is silenced as one, not surely");
    check(silencedAs(LAPTOP), NONE_, "... and the fleet's laptop stays silenced surely");
    hear(NEXT, nullptr, "County-Mobile");
    check(lifted, 1, "the neighbour's name lets the neighbour go");
    check(ridersLetGo, 0, "... not the laptop seen on the fleet's own router");
    hear(NEXT, LAPTOP, nullptr);
    check(alerting(NEXT), true, "a named neighbour sending to the fleet's laptop is not silenced by it");
    for (int i = 0; i < 24; ++i) {
      now += 5000;
      hear(FIRE, nullptr, "........");       // (the engine's own beacons, its name hidden)
      hear(LAPTOP, nullptr, nullptr);
    }
    check(silencedAs(LAPTOP), NONE_, "idle for two minutes beside its router: still silenced");
    check(silencedAs(FIRE), NONE_, "... and so is the router, by its own beacons");

    {                                        // fleetLetGoRiders alone: who goes with a router that is let go
      reset();
      const uint8_t R1[6] = {0x00, 0x30, 0x44, 0x90, 0x00, 0x11}, R2[6] = {0x00, 0x30, 0x44, 0x90, 0x00, 0x21},
                    R3[6] = {0x00, 0x30, 0x44, 0x90, 0x00, 0x31}, R4[6] = {0x00, 0x30, 0x44, 0x90, 0x00, 0x41};
      auto put = [&](size_t i, const uint8_t* mac, bool rider, uint8_t how, const uint8_t* of) {
        fresh(cache[i], mac);
        cache[i].suppressed = true;
        cache[i].rider      = rider;
        cache[i].tiedBy     = how;
        cache[i].lastSeen   = now;
        memcpy(cache[i].riderOf, of, 6);
      };
      put(0, R1, true, NB, NEXT);            // silenced through NEXT, on a guess
      put(1, R2, true, NB, NEXT_2);          // ... through NEXT's extra network
      put(2, R3, true, NONE_, NEXT);         // seen on the fleet's own router since: surely the fleet's
      put(3, R4, true, NB, AFTER);           // through some other router
      put(4, NEXT, false, NB, NEXT);         // the router itself
      int gone = 0;
      fleetLetGoRiders(cache, N, NEXT, [&](Dev&) { ++gone; });
      check(gone, 2, "let go with a router: its riders on a guess, through it or its extra network");
      check(cache[0].valid || cache[1].valid, false, "... those two, their slots freed");
      check(cache[2].suppressed && cache[3].suppressed && cache[4].suppressed, true,
            "... not a rider silenced surely, another router's, or the router itself");
    }

    // --- a silence on a guess ends when nothing sure stands behind it any more ---
    // (NEXT is a patrol car's router that hides its name; the fire engine's is
    // heard once, at the station, and then left behind)
    reset();                                 // 5: its beacons only
    hear(FIRE, nullptr, "ENGINE-7", FLEET);
    hear(NEXT, nullptr, "........");
    check(silencedAs(NEXT), NB, "a neighbour that hides its name is silenced beside the fleet router");
    for (int s = 0; s < 120; ++s) { now += 900; hear(NEXT, nullptr, "........"); }
    check(silencedAs(NEXT), NB, "the fleet router gone for two minutes: still silenced (it may be its second radio)");
    check(restarts, 0, "... and not started afresh in between");
    for (int s = 0; s < 120; ++s) { now += 900; hear(NEXT, nullptr, "........"); }
    check(alerting(NEXT), true, "gone for four minutes, the neighbour heard all along: let go, it alerts");
    check(restarts, 1, "... as one new encounter");

    for (int order = 0; order < 2; ++order) {  // 5b / 5c: with a laptop's traffic through it, either slot order
      reset();
      if (order) hear(NEXT, nullptr, "........");   // (heard before the fire engine: the earlier slot)
      hear(FIRE, nullptr, "ENGINE-7", FLEET);
      hear(NEXT, nullptr, "........");
      hear(LAPTOP, NEXT, nullptr);
      check(silencedAs(NEXT), NB, "a hidden neighbour and its laptop beside the fleet router: the router is silenced");
      check(silencedAs(LAPTOP), NB, "... and the laptop");
      for (int s = 0; s < 60; ++s) { now += 800; hear(NEXT, nullptr, "........"); hear(LAPTOP, NEXT, nullptr); }
      check(age(FIRE) >= 60000, true, "the neighbour's traffic does not count as the fire engine being heard");
      check(silencedAs(NEXT), NB, "a minute after the fire engine: both still silenced");
      for (int s = 0; s < 240; ++s) { now += 800; hear(NEXT, nullptr, "........"); hear(LAPTOP, NEXT, nullptr); }
      check(alerting(NEXT), true, "five minutes after it: the patrol car's router alerts");
      check(alerting(LAPTOP), true, "... and its laptop with it");
    }

    reset();                                 // 5d: the extra network of a named patrol router, silenced as derived
    hear(FIRE, nullptr, "ENGINE-7", FLEET);
    hear(NEXT, nullptr, "County-Mobile");
    hear(NEXT_2, nullptr, "County-MDT");
    check(silencedAs(NEXT_2), DV, "an extra network next to the fleet router: silenced as derived");
    for (int s = 0; s < 300; ++s) { now += 900; hear(NEXT, nullptr, "County-Mobile"); hear(NEXT_2, nullptr, "County-MDT"); }
    check(alerting(NEXT_2), true, "the fleet router gone for some minutes: it is let go too");

    reset();                                 // 5e: the cost that is not paid: a fire engine's nameless second radio,
    hear(FIRE, nullptr, "ENGINE-7", FLEET);  // its named radio heard only every 100 s (a radar channel)
    hear(PLUS1, nullptr, nullptr);
    restarts = 0;
    {
      bool held = true;
      for (int s = 1; s <= 600; ++s) {
        now += 900;
        if (s % 100 == 0) hear(FIRE, nullptr, "ENGINE-7", FLEET);
        hear(PLUS1, nullptr, nullptr);
        held = held && silencedAs(PLUS1) == NB;
      }
      check(held, true, "a fleet router's nameless second radio stays silenced while the named one is heard now and then");
      check(restarts, 6, "... and is never started afresh (the six new encounters are the named radio's, one per return)");
    }
    check(fleetGuessOver(true, false, NB, FLEET_GUESS_HOLD_MS - 1, FLEET_GUESS_HOLD_MS), false, "the hold, to the millisecond: not yet");
    check(fleetGuessOver(true, false, NB, FLEET_GUESS_HOLD_MS, FLEET_GUESS_HOLD_MS), true, "... now");
    check(fleetGuessOver(true, false, DV, FLEET_GUESS_HOLD_MS, FLEET_GUESS_HOLD_MS), true, "a derived address the same");
    check(fleetGuessOver(true, false, NONE_, 10 * FLEET_GUESS_HOLD_MS, FLEET_GUESS_HOLD_MS), false, "silenced surely: never by this rule");
    check(fleetGuessOver(true, true, NB, 10 * FLEET_GUESS_HOLD_MS, FLEET_GUESS_HOLD_MS), false, "a rider goes by the rider's rule");
    check(fleetGuessOver(false, false, NB, 10 * FLEET_GUESS_HOLD_MS, FLEET_GUESS_HOLD_MS), false, "not silenced: nothing to end");
    check(FLEET_GUESS_HOLD_MS >= 4 * GAP && FLEET_GUESS_HOLD_MS <= 10 * 60000u, true, "the hold is some minutes, not half of one");

    {                                        // which entry traffic keeps heard (fleetFrameRule): the fleet's own router only
      auto put = [&](size_t i, const uint8_t* mac, uint8_t how, uint32_t silentMs) {
        fresh(cache[i], mac);
        cache[i].suppressed = true;
        cache[i].tiedBy     = how;
        cache[i].lastSeen   = now - silentMs;
      };
      const uint8_t BC[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
      reset();                               // the neighbour's entry before the fleet router's
      put(0, NEXT, NB, 1000);
      put(1, FIRE, NONE_, 20000);
      check(fleetFrameRule(cache, N, LAPTOP, FIRE, FIRE, true, FLEET_TIE_NONE, now, GAP), FLEET_FRAME_ALL,
            "traffic to a fleet router that hides its name");
      check(now - cache[1].lastSeen, 0, "... keeps that router heard, with a neighbour's entry before it in the cache");
      check(now - cache[0].lastSeen, 1000, "... and not the neighbour");
      cache[1].lastSeen = now - 20000;
      check(fleetFrameRule(cache, N, FIRE, LAPTOP, FIRE, true, FLEET_TIE_SURE, now, GAP), FLEET_FRAME_ALL, "traffic from it");
      check(now - cache[1].lastSeen, 0, "... the same");
      cache[1].lastSeen = now - 20000;
      check(fleetFrameRule(cache, N, LAPTOP, FIRE_2, FIRE_2, true, FLEET_TIE_NONE, now, GAP), FLEET_FRAME_ALL,
            "traffic through its extra network on the same address");
      check(now - cache[1].lastSeen, 0, "... the same: surely that router");
      reset();                               // the fleet router's entry before the neighbour's
      put(0, FIRE, NONE_, 20000);
      put(1, NEXT, NB, 1000);
      check(fleetFrameRule(cache, N, LAPTOP, NEXT, NEXT, true, FLEET_TIE_NONE, now, GAP), FLEET_FRAME_ALL,
            "traffic to a neighbour silenced on a guess still silences what rides on it");
      check(now - cache[0].lastSeen, 20000, "... but the fleet router four numbers away was not heard");
      check(now - cache[1].lastSeen, 1000, "... (nor does it stand for the neighbour's own frames)");
      check(fleetFrameRule(cache, N, NEXT, LAPTOP, NEXT, true, FLEET_TIE_NEIGHBOUR, now, GAP), FLEET_FRAME_ALL,
            "traffic from that neighbour");
      check(now - cache[0].lastSeen, 20000, "... neither");
      check(fleetFrameRule(cache, N, NEXT, BC, NEXT, false, FLEET_TIE_NEIGHBOUR, now, GAP), FLEET_FRAME_SENDER,
            "its beacon");
      check(now - cache[0].lastSeen, 20000, "... neither");
      cache[0].lastSeen = now - GAP;         // the fleet router's entry out of date
      check(fleetFrameRule(cache, N, LAPTOP, FIRE, FIRE, true, FLEET_TIE_NONE, now, GAP), FLEET_FRAME_ALL,
            "(traffic to a fleet router not heard for the gap: its neighbour's entry still answers)");
      check(now - cache[0].lastSeen, GAP, "... an entry that old is not brought back");
      reset();                               // a rider is nobody's router
      put(0, FIRE, NONE_, 20000);
      cache[0].rider = true;
      fleetFrameRule(cache, N, LAPTOP, FIRE, FIRE, true, FLEET_TIE_NONE, now, GAP);
      check(now - cache[0].lastSeen, 20000, "traffic to a rider keeps no router heard");
    }

    // --- a rider on its router's extra network (silenced as derived) beside the router's own alerting address ---
    reset();                                 // 6: the two rules agree: it stays silenced, and is not started afresh
    hear(FIRE, nullptr, "ENGINE-7", FLEET);
    hear(NEXT, nullptr, "County-Mobile");
    hear(NEXT_2, nullptr, "County-MDT");
    hear(LAPTOP, NEXT_2, nullptr);
    check(alerting(NEXT), true, "a named patrol router beside a fire engine's alerts");
    check(silencedAs(NEXT_2), DV, "... its extra network on a derived address is silenced");
    check(silencedAs(LAPTOP), DV, "... and so is the laptop that uses that network");
    restarts = 0;
    {
      bool held = true;
      for (int s = 0; s < 100; ++s) {
        now += 1000;
        hear(FIRE, nullptr, "ENGINE-7", FLEET);
        hear(NEXT, nullptr, "County-Mobile");
        hear(NEXT_2, nullptr, "County-MDT");
        answer(LAPTOP, nullptr, nullptr);    // its probe request: ties nobody
        held = held && silencedAs(LAPTOP) == DV;
        hear(LAPTOP, NEXT_2, nullptr);
        held = held && silencedAs(LAPTOP) == DV;
      }
      check(held, true, "the laptop stays silenced from frame to frame, by its scans and by its traffic");
      check(restarts, 0, "... and its entry is not started afresh once (it was, at every frame)");
    }
    check(alerting(NEXT), true, "... while the router goes on alerting under its name");
    restarts = 0;                            // 6b: the extra network unheard for a while, the laptop still scanning
    {
      bool held = true;
      for (int s = 0; s < 33; ++s) {         // (175 s: under the hold)
        now += 5000;
        hear(FIRE, nullptr, "ENGINE-7", FLEET);
        hear(NEXT, nullptr, "County-Mobile");
        answer(LAPTOP, nullptr, nullptr);
        held = held && silencedAs(LAPTOP) == DV;
      }
      check(held, true, "the extra network unheard for under three minutes: the laptop stays silenced (it was let go at 30 s)");
      check(restarts, 0, "... and is not started afresh");
      for (int s = 0; s < 4; ++s) {
        now += 5000;
        hear(FIRE, nullptr, "ENGINE-7", FLEET);
        hear(NEXT, nullptr, "County-Mobile");
        answer(LAPTOP, nullptr, nullptr);
      }
      check(alerting(LAPTOP), true, "unheard for longer than the hold, the router alerting: the laptop is let go");
      check(restarts, 1, "... once");
    }

    reset();                                 // 6c: the extra network on another radio, on a channel visited rarely:
    hear(FIRE, nullptr, "ENGINE-7", FLEET);  // heard for a moment every 40 s, everything else every second
    hear(NEXT, nullptr, "County-Mobile");
    hear(NEXT_2, nullptr, "County-MDT");
    hear(LAPTOP, NEXT_2, nullptr);
    restarts = 0;
    {
      bool held = true;
      for (int s = 1; s <= 600; ++s) {
        now += 900;
        hear(FIRE, nullptr, "ENGINE-7", FLEET);
        hear(NEXT, nullptr, "County-Mobile");
        if (s % 40 == 0) { hear(NEXT_2, nullptr, "County-MDT"); hear(LAPTOP, NEXT_2, nullptr); }
        answer(LAPTOP, nullptr, nullptr);
        held = held && silencedAs(LAPTOP) == DV;
      }
      check(held, true, "the extra network heard every 40 s only: the laptop stays silenced between (it alerted 15 times in 10 min)");
      check(restarts, 15, "... its entry never started afresh (the 15 new encounters are the extra network's own, one per return)");
      check(alerting(NEXT), true, "... beside its router alerting under its name");
    }

    reset();                                 // 6d: no beacon of the extra network heard at all, so it has no entry:
    hear(FIRE, nullptr, "ENGINE-7", FLEET);  // the laptop's own traffic through it holds
    hear(NEXT, nullptr, "County-Mobile");
    hear(LAPTOP, NEXT_2, nullptr);
    check(silencedAs(LAPTOP), DV, "traffic through an extra network that was never heard itself: silenced as derived");
    check(find(NEXT_2) == nullptr, true, "... and that network has no entry (the board gives one for its own beacon only)");
    restarts = 0;
    {
      bool held = true;
      for (int s = 0; s < 100; ++s) {
        now += 800;
        hear(FIRE, nullptr, "ENGINE-7", FLEET);
        hear(NEXT, nullptr, "County-Mobile");
        answer(LAPTOP, nullptr, nullptr);
        held = held && silencedAs(LAPTOP) == DV;
        hear(LAPTOP, NEXT_2, nullptr);
        held = held && silencedAs(LAPTOP) == DV;
      }
      check(held, true, "... it stays silenced from frame to frame");
      check(restarts, 0, "... and is not started afresh once (it was, at every frame: 100 times in 100 s)");
      for (int s = 0; s < 250; ++s) {        // its traffic stops, its scans go on
        now += 800;
        hear(FIRE, nullptr, "ENGINE-7", FLEET);
        hear(NEXT, nullptr, "County-Mobile");
        answer(LAPTOP, nullptr, nullptr);
      }
      check(alerting(LAPTOP), true, "no traffic through it for longer than the hold: let go beside its alerting router");
      check(restarts, 1, "... once");
    }

    reset();                                 // 6e: the address it used comes back alerting: let go at once, as before
    hear(FIRE, nullptr, "ENGINE-7", FLEET);
    hear(NEXT, nullptr, nullptr);
    hear(LAPTOP, NEXT, nullptr);
    check(silencedAs(LAPTOP), NB, "a laptop on a nameless neighbour of the fleet router: silenced with it");
    for (Dev& d : cache) if (d.valid && memcmp(d.mac, NEXT, 6) == 0) d.valid = false;   // pushed out of a full cache
    hear(NEXT, nullptr, "County-Mobile");
    answer(LAPTOP, nullptr, nullptr);
    check(alerting(LAPTOP), true, "its router back under its own name: the hold does not keep the laptop silenced");

    // --- a guess does not reach a named router through another of its addresses ---
    // (NEXT is the patrol car's router again, alerting under its name. GATE is
    // its gateway, LAN side, address: the serial number before its own, three
    // from the fire engine's. It is the third address of what the laptop sends
    // out and of the router's own broadcasts, and it never beacons.)
    const uint8_t GATE[6] = {0x00, 0x30, 0x44, 0x12, 0x34, 0x59};
    check(macsAreSiblings(GATE, FIRE) && macsAreSiblings(GATE, NEXT), true,
          "the gateway address: a neighbour of both routers");
    for (int layout = 0; layout < 2; ++layout) {     // 7a / 7b: a serial number next to it, or its derived twin
      const uint8_t* gate = layout ? NEXT_2 : GATE;
      for (int own = 0; own < 2; ++own) {            // what the laptop sends out, or the router's own broadcast
        reset();
        hear(FIRE, nullptr, "ENGINE-7", FLEET);
        hear(NEXT, nullptr, "County-Mobile");
        hear(LAPTOP, NEXT, nullptr);
        check(alerting(NEXT) && alerting(LAPTOP), true, "a named patrol router and its laptop beside the fleet router alert");
        if (own) through(NEXT, nullptr, gate); else through(LAPTOP, NEXT, gate);
        check(alerting(NEXT), true, own ? "... its own broadcast through its gateway address does not silence it"
                                        : "... a frame sent out through its gateway address does not silence it");
        check(alerting(LAPTOP), true, "... nor its laptop");
        check(silencedAs(gate), -1, "... nor that address, which is the named router's");
        bool stayed = true;
        for (int s = 0; s < 300; ++s) {              // ten minutes beside the engine
          now += 1700;
          hear(FIRE, nullptr, "ENGINE-7", FLEET);
          if (own) through(NEXT, nullptr, gate); else through(LAPTOP, NEXT, gate);
          stayed = stayed && alerting(NEXT) && alerting(LAPTOP);
          hear(NEXT, nullptr, "County-Mobile");
          through(NEXT, LAPTOP, gate);               // (and what comes back in)
          stayed = stayed && alerting(NEXT) && alerting(LAPTOP);
        }
        check(stayed, true, "... at no frame in ten minutes (it was: at every one, or for all of them)");
        check(lifted, 0, "... so its name never has to let it go (it did, 300 times, with a journal line each)");
        check(ridersLetGo + restarts, 0, "... and the laptop is not sent round");
        check(silencedAs(FIRE), NONE_, "... the fire engine's router still silenced");
      }
    }
    reset();                                 // 7c: nameless, the same frames silence it as before
    hear(FIRE, nullptr, "ENGINE-7", FLEET);
    through(LAPTOP, NEXT, GATE);
    check(silencedAs(NEXT), NB, "a nameless neighbour, traffic through its gateway address: silenced as a neighbour");
    check(silencedAs(LAPTOP), NB, "... with its laptop");
    check(silencedAs(GATE), NB, "... and the gateway address");
    hear(NEXT, nullptr, "County-Mobile");
    check(lifted, 1, "its name lets it go");
    through(LAPTOP, NEXT, GATE);
    check(alerting(NEXT) && alerting(LAPTOP), true, "... and the next frame through the gateway address silences nobody");
    // 7f: the same two layouts with a frame through the gateway address heard
    // before the router's first beacon, an ordinary order with traffic running
    // and the board hopping channels. Nameless, the router is silenced by the
    // frame's guess, and where that guess was "derived" (the 02: twin) no name
    // let it go: a silenced device's sightings are ignored before its name is
    // kept (sight() above, as noteSighting), so it never had one to be asked for.
    for (int layout = 0; layout < 2; ++layout) {
      const uint8_t* gate = layout ? NEXT_2 : GATE;
      for (int own = 0; own < 2; ++own) {
        reset();
        hear(FIRE, nullptr, "ENGINE-7", FLEET);
        if (own) through(NEXT, nullptr, gate); else through(LAPTOP, NEXT, gate);
        check(silencedAs(NEXT), layout ? DV : NB,
              layout ? "a frame through its derived twin before its first beacon: the router is silenced as derived"
                     : "a frame through its gateway address before its first beacon: silenced as a neighbour");
        if (!own) check(silencedAs(LAPTOP), layout ? DV : NB, "... and its laptop with it");
        hear(NEXT, nullptr, "County-Mobile");
        check(lifted, 1, "its first named beacon lets it go, whichever guess silenced it (not the derived one, before)");
        check(alerting(NEXT), true, "... it alerts");
        check(strcmp(find(NEXT)->ssid, "County-Mobile"), 0, "... and its name is kept from here on");
        if (!own) check(ridersLetGo, 1, "... its laptop let go with it");
        hear(LAPTOP, NEXT, nullptr);
        bool stayed = alerting(NEXT) && alerting(LAPTOP);
        int silentSteps = 0;
        for (int s = 0; s < 300; ++s) {              // ten minutes beside the engine
          now += 1700;
          hear(FIRE, nullptr, "ENGINE-7", FLEET);
          if (own) through(NEXT, nullptr, gate); else through(LAPTOP, NEXT, gate);
          stayed = stayed && alerting(NEXT) && alerting(LAPTOP);
          hear(NEXT, nullptr, "County-Mobile");
          through(NEXT, LAPTOP, gate);
          stayed = stayed && alerting(NEXT) && alerting(LAPTOP);
          if (!alerting(NEXT)) ++silentSteps;
        }
        check(stayed, true, "... both alert at every frame of the next ten minutes");
        check(silentSteps, 0, "... (the router was silent for all 300 steps with the derived twin heard first)");
        check(lifted, 1, "... let go that once only");
        check(silencedAs(FIRE), NONE_, "... the fire engine's router still silenced");
      }
    }
    // What a name lifts: a guess on a universal address. A derived address
    // (02:...) is an extra network of the router next to it, whatever its name.
    reset();
    hear(FIRE, nullptr, "ENGINE-7", FLEET);
    through(LAPTOP, NEXT, NEXT_2);
    check(fleetLiftable(cache, N, NEXT, now, GAP) >= 0, true, "liftable: a universal address silenced as derived");
    check(fleetLiftable(cache, N, LAPTOP, now, GAP) >= 0, true, "... its rider likewise, should it ever give a name");
    check(fleetLiftable(cache, N, FIRE, now, GAP), -1, "... not the fleet router, silenced surely");
    hear(DERIV1, nullptr, "Crew-Guest");
    check(silencedAs(DERIV1), DV, "the fleet router's extra network on a derived address: silenced as derived");
    check(fleetLiftable(cache, N, DERIV1, now, GAP), -1, "... and its name does not lift that");
    now += GAP;
    check(fleetLiftable(cache, N, NEXT, now, GAP), -1, "an entry not heard for the gap is not lifted");
    reset();                                 // 7d: the fire engine's own second radio keeps its silence
    hear(FIRE, nullptr, "ENGINE-7", FLEET);
    through(LAPTOP, PLUS1, FIRE);
    check(silencedAs(LAPTOP), NONE_, "traffic through the fleet router's own address: surely, whatever is next to it");
    check(silencedAs(PLUS1), NONE_, "... its second radio too");
    reset();                                 // 7e: a guess from an unrelated third address
    hear(FIRE, nullptr, "ENGINE-7", FLEET);
    hear(OTHER, nullptr, "County-Mobile");   // a named router elsewhere in the numbers
    through(LAPTOP, OTHER, PLUS1);           // ... forwards something from the fleet router's nameless second radio
    check(alerting(OTHER), true, "a named router is not silenced by a guess about another address of the frame");
    check(silencedAs(PLUS1), NB, "... the address the guess is about is, as a neighbour");
    check(silencedAs(LAPTOP), NB, "... and the nameless sender with it");
    check(fleetRideTie(cache, N, OTHER, FLEET_TIE_NEIGHBOUR, false, now, GAP, POLICE), FLEET_TIE_NONE,
          "how a named, untied address rides on a guess: not at all");
    check(fleetRideTie(cache, N, OTHER, FLEET_TIE_DERIVED, false, now, GAP, POLICE), FLEET_TIE_NONE, "... a derived one neither");
    check(fleetRideTie(cache, N, OTHER, FLEET_TIE_SURE, false, now, GAP, POLICE), FLEET_TIE_SURE,
          "... on a sure tie it does: traffic through the fleet's own router");
    check(fleetRideTie(cache, N, AFTER, FLEET_TIE_NEIGHBOUR, false, now, GAP, POLICE), FLEET_TIE_NEIGHBOUR,
          "a nameless address rides on the frame's guess");
    check(fleetRideTie(cache, N, AFTER, FLEET_TIE_NEIGHBOUR, true, now, GAP, POLICE), FLEET_TIE_NONE,
          "... not when it gives its name in this frame");
    check(fleetRideTie(cache, N, DERIV1, FLEET_TIE_NEIGHBOUR, true, now, GAP, POLICE), FLEET_TIE_DERIVED,
          "a named extra network next to the fleet router: by its own tie, derived");
    check(fleetGaveName(cache, N, OTHER, now, GAP), true, "has given its name: a tracked router with one");
    check(fleetGaveName(cache, N, FIRE, now, GAP), false, "... not the fleet router, silenced surely");
    check(fleetGaveName(cache, N, LAPTOP, now, GAP), false, "... not a device with none");
    check(fleetGaveName(cache, N, nullptr, now, GAP), false, "... not no address");

    // --- a rider takes nothing along that is only next to it by serial number ---
    // (two modems from one order: the fire engine's uses the fleet router, the
    // patrol car's, three serial numbers on, uses the car's own named router)
    const uint8_t MODEM[6]    = {0x00, 0x30, 0x44, 0x90, 0x00, 0x04};   // the patrol car's: three from LAPTOP
    const uint8_t LAPTOP_2[6] = {0x02, 0x30, 0x44, 0x90, 0x00, 0x01};   // the fire engine's laptop's own hotspot
    check(macsAreSiblings(MODEM, LAPTOP) && !macsAreSiblings(MODEM, FIRE) && !macsAreSiblings(OTHER, FIRE), true,
          "the modems are neighbours of each other, of no router");
    for (int order = 0; order < 2; ++order) {  // 8a / 8b: either one heard first
      reset();
      hear(FIRE, nullptr, "ENGINE-7", FLEET);
      hear(OTHER, nullptr, "County-Mobile");
      if (order == 0) hear(MODEM, OTHER, nullptr);
      hear(LAPTOP, FIRE, nullptr);
      check(silencedAs(LAPTOP), NONE_, "the fire engine's modem uses the fleet router: silenced surely, a rider");
      if (order == 1) hear(MODEM, OTHER, nullptr);
      check(alerting(MODEM), true, order ? "the patrol car's modem, heard after it: alerts"
                                         : "the patrol car's modem, heard before it: alerts all the same (it was silenced)");
      check(find(MODEM)->rider, false, "... and is not marked a rider of the fleet router");
      bool stayed = true;
      for (int s = 0; s < 300; ++s) {
        now += 1700;
        hear(FIRE, nullptr, "ENGINE-7", FLEET);
        hear(OTHER, nullptr, "County-Mobile");
        hear(MODEM, OTHER, nullptr);
        hear(LAPTOP, FIRE, nullptr);
        stayed = stayed && alerting(MODEM) && silencedAs(LAPTOP) == NONE_;
      }
      check(stayed, true, "... for ten minutes beside the engine (it was silenced for all of them, in one order only)");
      check(alerting(OTHER), true, "... beside its router");
    }
    reset();                                 // 8c: what is surely the rider's own still goes quiet with it
    hear(FIRE, nullptr, "ENGINE-7", FLEET);
    hear(LAPTOP_2, nullptr, "Crew-Hotspot");
    check(alerting(LAPTOP_2), true, "a device's own hotspot on its derived address alerts");
    hear(LAPTOP, FIRE, nullptr);
    check(silencedAs(LAPTOP_2), NONE_, "the device uses the fleet router: its derived twin goes quiet with it, surely");
    check(find(LAPTOP_2)->rider, true, "... as a rider too");
    reset();                                 // 8d: ... and on a guess
    hear(FIRE, nullptr, "ENGINE-7", FLEET);
    hear(LAPTOP_2, nullptr, "........");
    hear(LAPTOP, NEXT, nullptr);             // through a nameless neighbour of the fleet router
    check(silencedAs(LAPTOP), NB, "a rider on a guess");
    check(silencedAs(LAPTOP_2), NB, "... takes its nameless derived twin along");
    reset();                                 // 8e: a router whose client radio rides: its other radio goes with it
    hear(FIRE, nullptr, "ENGINE-7", FLEET);
    hear(MODEM, nullptr, "........");        // heard as an access point, its name hidden
    hear(LAPTOP, FIRE, nullptr);
    check(silencedAs(MODEM), NB, "a neighbour of the rider that has beaconed without a name: a router's other radio, silenced");
    check(find(MODEM)->rider, true, "... as a rider");
    reset();                                 // 8f: ... one that gave a name of its own does not, as before
    hear(FIRE, nullptr, "ENGINE-7", FLEET);
    hear(MODEM, nullptr, "County-Mobile");
    hear(LAPTOP, FIRE, nullptr);
    check(alerting(MODEM), true, "a named neighbour of a rider is left alone");
    check(find(MODEM)->rider, false, "... and not marked a rider");

    // --- no guess about an address that is tracked as POLICE ---
    // (a patrol car's router whose extra network on a derived address has a
    // police name, four serial numbers from a fire engine's router: one order,
    // shared out. A POLICE alert is never silenced, so its entry stays heard
    // and not silenced, and what was silenced for using it was let go at its
    // next frame and silenced again by the next data frame, round and round.)
    {
      FleetTie tie = FLEET_TIE_NONE;
      reset();                               // 9a: the laptop on the police network is tracked once
      hear(FIRE, nullptr, "ENGINE-7", FLEET);
      hear(NEXT_2, nullptr, "PD-Mobile", POLICE_NAME);
      check(find(NEXT_2) && !find(NEXT_2)->suppressed && find(NEXT_2)->tier == POLICE, true,
            "a police name on a derived address next to a fleet router: tracked as POLICE, not silenced");
      check(fleetTrackedAsPolice(cache, N, NEXT_2, now, GAP, POLICE), true, "... and found as such");
      check(fleetRider(cache, N, LAPTOP, NEXT_2, NEXT_2, now, GAP, false, &tie, POLICE), -1,
            "a data frame to it: no fleet device stands behind it");
      check(tie, FLEET_TIE_NONE, "... no tie, though the address is a derived one next to the fleet router");
      check(fleetRideTie(cache, N, NEXT_2, FLEET_TIE_DERIVED, false, now, GAP, POLICE), FLEET_TIE_NONE,
            "... and it rides on no guess about another address of a frame");
      check(fleetRideTie(cache, N, NEXT_2, FLEET_TIE_SURE, false, now, GAP, POLICE), FLEET_TIE_SURE,
            "... a sure tie is everybody's, as before (the POLICE entry itself is never silenced: fleetSilence)");
      bool stayed = true;
      int silencings = 0;
      for (int s = 0; s < 100; ++s) {        // five minutes: data on two visits of three, a scan on the third
        now += 900;
        hear(FIRE, nullptr, "ENGINE-7", FLEET);
        hear(NEXT_2, nullptr, "PD-Mobile", POLICE_NAME);
        hear(LAPTOP, NEXT_2, nullptr);
        if (!alerting(LAPTOP)) ++silencings;
        now += 900;
        hear(LAPTOP, NEXT_2, nullptr);
        if (!alerting(LAPTOP)) ++silencings;
        now += 900;
        hear(LAPTOP, nullptr, nullptr);      // its scan: a probe request to everybody
        stayed = stayed && alerting(LAPTOP);
      }
      check(silencings, 0, "its laptop is never silenced on that guess (it was, by each data frame: 200 times)");
      check(stayed, true, "... and alerts throughout");
      check(restarts, 0, "... as one encounter (it started 200 new ones, a beep for each scan heard first)");
      check(find(NEXT_2)->tier == POLICE && !find(NEXT_2)->suppressed, true, "... beside the POLICE alert, untouched");
      check(silencedAs(FIRE), NONE_, "... and the fire engine's router still silenced");
      now += GAP;                            // 9b: the POLICE entry not heard for an encounter gap says nothing
      hear(FIRE, nullptr, "ENGINE-7", FLEET);
      check(fleetTrackedAsPolice(cache, N, NEXT_2, now, GAP, POLICE), false, "a POLICE entry not heard for the gap does not count");
      check(fleetRider(cache, N, LAPTOP, NEXT_2, NEXT_2, now, GAP, false, &tie, POLICE) >= 0 && tie == FLEET_TIE_DERIVED, true,
            "... the derived address is a guess again");
      reset();                               // 9c: the same address tracked as MAYBE is a guess, as before
      hear(FIRE, nullptr, "ENGINE-7", FLEET);
      hear(NEXT_2, nullptr, "Crew-Guest");
      check(fleetTrackedAsPolice(cache, N, NEXT_2, now, GAP, POLICE), false, "a MAYBE entry is not tracked as POLICE");
      check(fleetRider(cache, N, LAPTOP, NEXT_2, NEXT_2, now, GAP, false, &tie, POLICE) >= 0, true,
            "a data frame to a derived address that is not POLICE: the fleet router stands behind it");
      check(tie, FLEET_TIE_DERIVED, "... as derived");
      hear(LAPTOP, NEXT_2, nullptr);
      check(silencedAs(LAPTOP), DV, "... and its client is silenced on that guess, as before");
      reset();                               // 9d: a sure tie is kept, whatever else the frame names
      hear(FIRE, nullptr, "ENGINE-7", FLEET);
      hear(NEXT_2, nullptr, "PD-Mobile", POLICE_NAME);
      check(fleetRider(cache, N, LAPTOP, FIRE, NEXT_2, now, GAP, false, &tie, POLICE) >= 0, true,
            "traffic through the fleet's own router with a POLICE third address: the fleet router stands behind it");
      check(tie, FLEET_TIE_SURE, "... surely");
      check(fleetTrackedAsPolice(cache, N, FIRE, now, GAP, POLICE), false, "a silenced entry is not tracked as POLICE");
      check(fleetTrackedAsPolice(cache, N, nullptr, now, GAP, POLICE), false, "... nor is no address");
      reset();                               // 9e: a guess about another address of the frame: not a rider of the POLICE router
      hear(FIRE, nullptr, "ENGINE-7", FLEET);
      hear(NEXT, nullptr, nullptr, POLICE_NAME);   // a router that hides its name, POLICE by what else it says
      through(LAPTOP, NEXT, PLUS1);          // ... forwards something from the fleet router's nameless second radio
      check(find(NEXT)->tier == POLICE && !find(NEXT)->suppressed && !find(NEXT)->rider, true,
            "the POLICE router is left as it is");
      check(silencedAs(PLUS1), NB, "the address the guess is about is silenced, as a neighbour");
      check(silencedAs(LAPTOP), NB, "... and the sender with it");
      check(memcmp(find(LAPTOP)->riderOf, PLUS1, 6), 0,
            "... as a rider of that address, not of the POLICE router (heard and not silenced: let go at once)");
      const int before = restarts;
      for (int s = 0; s < 100; ++s) {
        now += 900;
        hear(FIRE, nullptr, "ENGINE-7", FLEET);
        hear(NEXT, nullptr, nullptr, POLICE_NAME);
        through(LAPTOP, NEXT, PLUS1);
        now += 900;
        hear(LAPTOP, nullptr, nullptr);
      }
      check(restarts - before, 0, "... and it stays silenced, one encounter (it started a new one at every frame)");
      check(silencedAs(LAPTOP), NB, "... on the same guess");
      reset();                               // 9f: a police name on the fleet router's own extra network: its laptop stays a rider of it
      hear(FIRE, nullptr, "ENGINE-7", FLEET);
      hear(FIRE_2, nullptr, "PD-Mobile", POLICE_NAME);
      check(find(FIRE_2)->tier == POLICE && !find(FIRE_2)->suppressed, true,
            "the fleet router's own extra network under a police name alerts as POLICE");
      hear(LAPTOP, FIRE_2, nullptr);         // a sure tie: the same router
      check(silencedAs(LAPTOP), NONE_, "a laptop that uses it is silenced, surely");
      check(find(LAPTOP)->rider, true, "... as a rider");
      check(memcmp(find(LAPTOP)->riderOf, FIRE_2, 6), 0,
            "... of the network it used (it rode on its own address: no router behind it, so it was let go after the gap)");
      bool quiet = true;
      for (int s = 0; s < 40; ++s) {         // ten minutes of scans only, the fire engine in range
        now += GAP / 2;
        hear(FIRE, nullptr, "ENGINE-7", FLEET);
        hear(FIRE_2, nullptr, "PD-Mobile", POLICE_NAME);
        hear(LAPTOP, nullptr, nullptr);
        quiet = quiet && silencedAs(LAPTOP) == NONE_;
      }
      check(quiet, true, "idle for ten minutes beside the fire engine: silenced throughout (it alerted after half a minute)");
      check(restarts, 0, "... as one encounter");
      check(find(FIRE_2)->tier == POLICE && !find(FIRE_2)->suppressed, true, "... beside the POLICE alert, untouched");
      now += GAP;                            // the fire engine has gone: the rider is let go, as any rider
      hear(LAPTOP, nullptr, nullptr);
      check(alerting(LAPTOP), true, "the router gone for the gap: its rider alerts again");
    }

    reset();                                 // the fleet router out of range for half a minute
    hear(FIRE, nullptr, "ENGINE-7", FLEET);
    now += GAP;
    hear(NEXT, nullptr, nullptr);
    check(alerting(NEXT), true, "a fleet router not heard for an encounter gap silences nothing");
  }

  if (wrong) { std::printf("%d wrong\n", wrong); return 1; }
  std::puts("tracker rules and fleet neighbours: every case right");
  return 0;
}
