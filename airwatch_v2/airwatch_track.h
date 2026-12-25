// AirWatch: small rules of the device tracker (which slot goes when the cache
// is full, when a device that came back sounds again, what a sighting of a
// silenced device does, when a refused beep is tried again, which devices a
// silenced fleet router silences with it). Plain C++ (no Arduino calls), so
// tools/track_test.cpp runs this same code on a PC. Needs airwatch_sigs.h
// first (fleetTie).
// Tiers are the firmware's TIER_ order: a higher number is more serious.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

// The cache is full of devices heard in the last half minute and one has to
// go: should A go before B? A silenced (fleet) device first, then the lowest
// tier, then the one silent longest. So a POLICE alert goes only when every
// slot holds one, and then the one heard least recently.
static inline bool evictBefore(uint8_t tierA, bool silencedA, uint32_t silentMsA,
                               uint8_t tierB, bool silencedB, uint32_t silentMsB) {
  const uint8_t a = silencedA ? 0 : tierA, b = silencedB ? 0 : tierB;
  return a != b ? a < b : silentMsA > silentMsB;
}

// A device heard again in the same encounter (silent for less than the gap that
// makes a new one): does its new-alert sound play again? Yes for one already
// announced as POLICE that had gone out of range and come back: it came back
// with nothing but the heartbeat picking up again. A MAYBE stays silent: a
// faint network at the edge of range drops in and out.
// "Out of range" went by the presence time alone (8 s), and that is no proof:
// a radar channel is visited so rarely that a router standing next to the car
// is heard in 10 s only four times out of ten (tools/sched_sim.py), so parked
// beside one the new-alert sound came again and again. Now:
//  - never on a radar channel (52 to 144): there a gap says nothing;
//  - only after twice the presence time, which the other channels' plan does
//    not leave (each is heard within 10 s nearly every time);
//  - and once in an encounter (soundedBack: it has done so already).
static inline bool returnSounds(bool announcedPolice, bool soundedBack, uint8_t wifiChannel,
                                uint32_t silentMs, uint32_t presenceMs) {
  const bool radarChannel = wifiChannel >= 52 && wifiChannel <= 144;
  return announcedPolice && !soundedBack && !radarChannel && silentMs >= 2 * presenceMs;
}

// A sighting of a tracked device. False: the device is silenced as a fleet and
// this is not police-specific evidence, so the sighting is ignored. Otherwise
// police evidence ends the silence, and an alert already written to the
// journal is written again when it ends. The journal flag was cleared before
// the silence was lifted, where it was skipped for a silenced device: one
// silenced after it had alerted (its line says ended=fleet) and then shown to
// be police by its last frame never got a line for the POLICE alert.
static inline bool sightingCounts(bool& silenced, bool& journaled, bool policeEvidence) {
  if (silenced) {
    if (!policeEvidence) return false;
    silenced = false;
  }
  journaled = false;
  return true;
}

// A new-alert sound refused because one of the same tier has just played:
// what now?
//  - REFUSED_DROP: nothing, the sound that just played covers this one too.
//  - REFUSED_RETRY: play it in a moment. After a held-back beep that sounded
//    late: that one says nothing about this device.
//  - REFUSED_ASK_AGAIN: a held-back beep itself. It is asked about again in a
//    moment (heldBackAsk below) and plays only if it is still due. Playing it
//    without asking is wrong: when two radios of one router were held back and
//    both came along, the first one's beep refused the second, and the second
//    then played 1.5 s later, twice for one router. Asked again, it hears that
//    a radio of its router has beeped in this encounter and stays silent.
enum RefusedBeep : uint8_t { REFUSED_DROP = 0, REFUSED_RETRY = 1, REFUSED_ASK_AGAIN = 2 };
static inline RefusedBeep refusedBeep(bool heldBack, bool lastWasLate) {
  if (heldBack) return REFUSED_ASK_AGAIN;
  return lastWasLate ? REFUSED_RETRY : REFUSED_DROP;
}

// Ask now whether a held-back beep should sound after all (beepRecheck,
// airwatch_hush.h)? At the regular check (checkDue, about once a second) only
// for a device heard since the last one, not for the seconds it lingers after
// it has gone. After a refusal (refused: REFUSED_ASK_AGAIN above) whenever it
// was last heard: the refusal used to be forgotten when it fell on the last
// frame heard from the device for a few seconds, and its beep never played.
static inline bool heldBackAsk(bool heldBack, bool refused, bool checkDue, uint32_t silentMs, uint32_t recheckMs) {
  return heldBack && (refused || (checkDue && silentMs <= recheckMs));
}

// ---- Devices that search for a fire department's network ----
// Which devices searched for (or joined) a fire department's network
// (isFireSearchName, airwatch_match.h), and which for a police agency's
// (ssidBeatsFleet). The first are the fire department's: a MAYBE on one is
// logged as QUIET and never heard. One that also searches for an agency's
// network alerts as ever, whichever name came first: fire and police may share
// a laptop. Kept apart from the device cache, because the names come in frames
// of their own and either may be first, and across encounters. When full, the
// one that last searched longest ago goes.
struct FireAsker {
  uint8_t  mac[6];
  bool     used, fire, agency;
  uint32_t at;
};
static inline void fireAskNote(FireAsker* t, size_t n, const uint8_t mac[6], bool agency, uint32_t now) {
  if (!mac || (mac[0] & 0x01) || n == 0) return;
  size_t slot = n;
  for (size_t i = 0; i < n && slot == n; ++i)
    if (t[i].used && memcmp(t[i].mac, mac, 6) == 0) slot = i;
  if (slot == n) {
    slot = 0;
    for (size_t i = 0; i < n; ++i) {
      if (!t[i].used) { slot = i; break; }
      if (now - t[i].at > now - t[slot].at) slot = i;
    }
    memset(&t[slot], 0, sizeof(t[slot]));
    memcpy(t[slot].mac, mac, 6);
    t[slot].used = true;
  }
  if (agency) t[slot].agency = true;
  else        t[slot].fire   = true;
  t[slot].at = now;
}
static inline bool fireAsks(const FireAsker* t, size_t n, const uint8_t mac[6]) {
  for (size_t i = 0; i < n; ++i)
    if (t[i].used && memcmp(t[i].mac, mac, 6) == 0) return t[i].fire && !t[i].agency;
  return false;
}

// ---- Fleet silencing over the device cache ----
// The walks below are templates so the board runs them over its TrackedDevice
// cache and tools/track_test.cpp over a small one of its own. A device needs:
// valid, suppressed (silenced as a fleet), tiedBy (how: a FleetTie, FLEET_TIE_NONE
// = by what it said itself or surely), rider and riderOf[6] (silenced for using
// a fleet router, and which: airwatch_sigs.h), mac[6], lastSeen, tier, ssid
// (the network name it broadcast, "" for none), guessTiedAt (silenced on a
// guess: when something silenced surely last stood behind that, below).

static inline bool fleetTieIsSure(uint8_t how) { return how != FLEET_TIE_NEIGHBOUR && how != FLEET_TIE_DERIVED; }
// surer first: SURE, then DERIVED, then NEIGHBOUR
static inline uint8_t fleetTieRank(uint8_t tie) {
  return tie == FLEET_TIE_SURE ? 3 : tie == FLEET_TIE_DERIVED ? 2 : tie == FLEET_TIE_NEIGHBOUR ? 1 : 0;
}

// Has this address given a network name of its own (not a fleet's) earlier in
// this encounter? While it is tracked, or silenced in a way a name can lift:
// one silenced surely is a fleet's whatever it is called.
template <class D>
static inline bool fleetGaveName(const D* cache, size_t n, const uint8_t mac[6], uint32_t now, uint32_t gapMs) {
  if (!mac || (mac[0] & 0x01)) return false;
  for (size_t i = 0; i < n; ++i) {
    const D& d = cache[i];
    if (d.valid && memcmp(d.mac, mac, 6) == 0 && (now - d.lastSeen) < gapMs && ssidIsAName(d.ssid) &&
        (!d.suppressed || !fleetTieIsSure(d.tiedBy))) return true;
  }
  return false;
}

// Which silenced fleet device silences this address too (-1: none)? *tie: how.
// The surest tie wins, so a serial-number neighbour heard first does not hide
// that the address is also the silenced router itself.
// namesItself: this frame is the address's own beacon / probe response with a
// network name that is not a fleet's. A name it gave earlier this encounter
// counts too (while it is tracked, or silenced in a way a name can lift).
// sureOnly: leave out devices that were themselves silenced on a tie that is a
// guess (as a neighbour, as a derived address), and riders. A rider is
// silenced on its router's word and passes nothing on, but it is silenced
// surely, so it counted here: traffic between a fire engine's laptop and a
// router that is only a serial-number neighbour of the engine's silenced that
// router as surely the fleet's.
template <class D>
static inline int fleetSilencer(const D* cache, size_t n, const uint8_t mac[6], uint32_t now, uint32_t gapMs,
                                bool namesItself, FleetTie* tie, bool sureOnly = false) {
  if (tie) *tie = FLEET_TIE_NONE;
  if (!mac || (mac[0] & 0x01)) return -1;               // a group address is nobody's
  const bool named = namesItself || fleetGaveName(cache, n, mac, now, gapMs);
  int best = -1;
  FleetTie bestTie = FLEET_TIE_NONE;
  for (size_t i = 0; i < n; ++i) {
    const D& d = cache[i];
    if (!d.valid || !d.suppressed || (now - d.lastSeen) >= gapMs) continue;
    if (sureOnly && (d.rider || !fleetTieIsSure(d.tiedBy))) continue;
    const FleetTie t = fleetTie(d.mac, d.tiedBy, mac, named);
    if (fleetTieRank(t) > fleetTieRank(bestTie)) { best = static_cast<int>(i); bestTie = t; }
    if (bestTie == FLEET_TIE_SURE) break;
  }
  if (tie) *tie = bestTie;
  return best;
}

// A frame from addr2 to addr1 through addr3: the silenced fleet device that
// silences what rides on it (-1: none), and how. The surest of the three ties
// counts for the frame: traffic sent to a fleet's own router is a fleet's,
// even when the sender is also some other router's serial-number neighbour
// (the first tie found used to be taken, addr2's before addr1's).
// Only a device silenced surely makes riders. One silenced on a guess stays
// silenced itself (its sightings are ignored) and says nothing about a frame:
// a laptop silenced through a nameless neighbour silenced that neighbour again
// at its next frame, after the neighbour had given its name and been let go.
// namesItself is about addr2 (and addr3 when it is the same address).
// A tie that is a guess (a serial number or a derived address a small step
// from a fleet router) is not taken for an address that the frame itself puts
// with a router that has given its own name: another address of the frame, a
// small step away, named and tied to nothing. A router has more addresses than
// the one it beacons from. Its gateway (LAN side) address is the third address
// of everything its clients send out and of its own broadcasts, it is a serial
// number next to the beaconing one, and it never beacons, so it can never give
// a name. Only the address a tie came from was asked for a name: beside a fire
// engine's router, a patrol car's named and alerting router was silenced by
// each data frame through it and let go by its next beacon, round and round,
// with a journal line each time. Where the gateway address was the derived
// twin of its own, it stayed silenced for as long as the fire engine was
// heard, and its laptop with it.
// Nor is a guess taken for an address that is itself tracked as POLICE
// (policeTier; fleetTrackedAsPolice, airwatch_sigs.h). Its alert is never
// silenced, so the guess could only silence what uses it, and that was let go
// again at its next frame because the router it used is heard and not
// silenced. A sure tie is kept: traffic through the fleet's own router.
template <class D>
static inline int fleetRider(const D* cache, size_t n, const uint8_t addr2[6], const uint8_t addr1[6],
                             const uint8_t addr3[6], uint32_t now, uint32_t gapMs, bool namesItself, FleetTie* tie,
                             uint8_t policeTier) {
  const uint8_t* addr[3] = {addr2, addr1, addr3};
  FleetTie t[3]     = {FLEET_TIE_NONE, FLEET_TIE_NONE, FLEET_TIE_NONE};
  int      slot[3]  = {-1, -1, -1};
  bool     named[3] = {false, false, false};
  bool     anyGuess = false;
  for (int k = 0; k < 3; ++k) {
    named[k] = namesItself && addr[k] && addr2 && (k == 0 || (k == 2 && memcmp(addr3, addr2, 6) == 0));
    slot[k]  = fleetSilencer(cache, n, addr[k], now, gapMs, named[k], &t[k], true);
    if (t[k] != FLEET_TIE_NONE && !fleetTieIsSure(t[k]) &&
        fleetTrackedAsPolice(cache, n, addr[k], now, gapMs, policeTier)) {
      t[k]    = FLEET_TIE_NONE;
      slot[k] = -1;
    }
    if (!fleetTieIsSure(t[k])) anyGuess = true;
  }
  for (int k = 0; k < 3 && anyGuess; ++k) {
    if (fleetTieIsSure(t[k])) continue;                  // (no tie, or a sure one: nothing to drop)
    for (int j = 0; j < 3; ++j) {
      if (j == k || !addr[j] || (addr[j][0] & 0x01) || t[j] != FLEET_TIE_NONE) continue;
      if (!macsAreSiblings(addr[j], addr[k])) continue;
      if (!named[j] && !fleetGaveName(cache, n, addr[j], now, gapMs)) continue;
      t[k]    = FLEET_TIE_NONE;
      slot[k] = -1;
      break;
    }
  }
  int best = -1;
  FleetTie bestTie = FLEET_TIE_NONE;
  for (int k = 0; k < 3; ++k)
    if (fleetTieRank(t[k]) > fleetTieRank(bestTie)) { best = slot[k]; bestTie = t[k]; }
  if (tie) *tie = bestTie;
  return best;
}

// A frame that silences everything in it (FLEET_FRAME_ALL) on the frame's tie:
// how is this one address of it silenced (FLEET_TIE_NONE: it is left alone)?
// A sure tie is everybody's: traffic through a fleet's own router. A guess is
// about the address it came from. An address that has given its own name (in
// this frame: namesItself, or earlier) is silenced by its own tie only, as its
// own frames are: a named router that is tied to nothing was silenced as a
// neighbour, or as a derived address, by a guess about some other address of
// the frame. Nothing asked the silenced one for its name, and no name lifted
// "derived" (one does now, on an address that is not derived itself:
// fleetNameLifts below, for the router heard in such a frame before its name).
// An address that is itself tracked as POLICE (policeTier) rides on no guess,
// as fleetRider takes none for it.
template <class D>
static inline FleetTie fleetRideTie(const D* cache, size_t n, const uint8_t mac[6], FleetTie frameTie,
                                    bool namesItself, uint32_t now, uint32_t gapMs, uint8_t policeTier) {
  if (fleetTieIsSure(frameTie)) return frameTie;
  if (fleetTrackedAsPolice(cache, n, mac, now, gapMs, policeTier)) return FLEET_TIE_NONE;
  if (!namesItself && !fleetGaveName(cache, n, mac, now, gapMs)) return frameTie;
  FleetTie own = FLEET_TIE_NONE;
  fleetSilencer(cache, n, mac, now, gapMs, true, &own, true);
  return own;
}

// What a frame from addr2 to addr1 through addr3 silences (fleetFrameRule,
// airwatch_sigs.h), for a frame fleetRider found a tie for. *senderTie: the
// sender's own tie, by its address alone and the name it gave (namesItself: in
// this frame). That is how the sender is silenced by a frame that silences its
// sender only (FLEET_FRAME_SENDER), not the frame's surest tie and not as
// surely the fleet's: an action frame from a patrol car's router next to a
// fire engine's by serial number, heard before its name, silenced it as the
// fleet's own router. Its name then no longer let it go, it kept itself
// silenced for as long as it was heard, and it silenced the next serial
// numbers after it.
template <class D>
static inline FleetFrame fleetFrame(D* cache, size_t n, const uint8_t addr2[6], const uint8_t addr1[6],
                                    const uint8_t addr3[6], bool tieFrame, bool namesItself, uint32_t now,
                                    uint32_t gapMs, FleetTie* senderTie) {
  FleetTie own = FLEET_TIE_NONE;
  fleetSilencer(cache, n, addr2, now, gapMs, namesItself, &own, true);
  if (senderTie) *senderTie = own;
  return fleetFrameRule(cache, n, addr2, addr1, addr3, tieFrame, own, now, gapMs);
}

// Silences d as a fleet (how: FLEET_TIE_NONE or _SURE = by its own fleet name
// or surely; else the tie it rides on), and with it the devices already in the
// cache that d's address silences: an alert on 00:30:44:... stops the moment
// its router's 02:30:44:... fleet network is heard, not only when it next
// transmits. One that is only a neighbour by serial number and has given its
// own name stays (fleetTie). A POLICE alert (policeTier) is never silenced.
// d as a rider (fleetMarkSilenced has just said which it is) takes along only
// what is surely its own (fleetRiderTakesAlong, airwatch_sigs.h).
// silence(device): the caller's own part (journal, log, label); it must set
// suppressed.
template <class D, class F>
static inline void fleetSilence(D* cache, size_t n, D& d, uint8_t how, uint32_t now, uint32_t gapMs,
                                uint8_t policeTier, F silence) {
  if (d.suppressed) {
    // silenced on a guess before, and now by something surer (its own fleet
    // name, traffic through a fleet router): no longer let go for a name
    if (fleetTieIsSure(how)) d.tiedBy = FLEET_TIE_NONE;
    else d.guessTiedAt = now;                 // the guess still has a fleet router behind it (fleetGuessOver)
    return;
  }
  if (d.tier >= policeTier) return;
  silence(d);
  d.tiedBy      = fleetTieIsSure(how) ? static_cast<uint8_t>(FLEET_TIE_NONE) : how;
  d.guessTiedAt = now;
  for (size_t i = 0; i < n; ++i) {
    D& o = cache[i];
    if (&o == &d || !o.valid || o.suppressed || o.tier >= policeTier || (now - o.lastSeen) >= gapMs) continue;
    const FleetTie t = fleetTie(d.mac, d.tiedBy, o.mac, ssidIsAName(o.ssid));
    if (t == FLEET_TIE_NONE) continue;
    if (d.rider && !fleetRiderTakesAlong(d, o)) continue;   // a rider passes nothing on to a neighbour (airwatch_sigs.h)
    silence(o);
    o.tiedBy      = fleetTieIsSure(t) ? static_cast<uint8_t>(FLEET_TIE_NONE) : static_cast<uint8_t>(t);
    o.guessTiedAt = now;
  }
}

// A router silenced on a guess (as a serial-number neighbour of a fleet
// router, or as a derived address near one) and the fleet router has gone: is
// the guess over? Nothing ended it. The router's own name does (fleetLiftable
// below), but one that hides its name never gives it in a beacon, and a
// derived (02:...) address is silenced whatever its name. Its sightings are ignored
// but still count as heard, so the encounter never ended either: a patrol
// car's router with a hidden name, first heard beside a fire engine's at the
// station, stayed silent for as long as it then followed the car, and its
// laptop with it.
// Each frame that silences it again says a device silenced surely is behind
// the guess at that moment (only those make a tie: fleetSilencer's sureOnly),
// and fleetSilence() above notes the time in guessTiedAt. The guess is over
// when that time is holdMs old. The router then starts a new encounter at its
// next frame (resolveDevice), and what was silenced for using it follows
// (fleetRiderGone, airwatch_sigs.h).
// holdMs is minutes, not the half minute a rider gets (riderLetGo). The case
// the neighbour rule is there for is a fire engine's nameless second radio,
// and its named radio may be on a radar channel, which is visited so rarely
// that a router next to the car is heard in 10 s only four times out of ten
// (tools/sched_sim.py), or it is a 5 GHz radio at the edge of range. Half a
// minute without it comes about one time in five on such a channel, and the
// second radio would beep each time. Three minutes without it comes about one
// time in ten thousand (0.6 to the 18th), while a patrol car that left the
// station behind is still told of within the first few minutes of a follow.
constexpr uint32_t FLEET_GUESS_HOLD_MS = 3UL * 60UL * 1000UL;
static inline bool fleetGuessOver(bool silenced, bool rider, uint8_t tiedBy, uint32_t sureAgoMs, uint32_t holdMs) {
  return silenced && !rider && !fleetTieIsSure(tiedBy) && sureAgoMs >= holdMs;
}

// Does this entry's silence end here, so that the frame being heard starts a
// new encounter (resolveDevice)? A rider whose router has gone, or a router
// silenced on a guess with nothing sure behind it any more.
template <class D>
static inline bool fleetSilenceOver(const D* cache, size_t n, const D& d, uint32_t now, uint32_t gapMs,
                                    uint32_t holdMs) {
  if (!d.valid || !d.suppressed) return false;
  return fleetRiderGone(cache, n, d, now, gapMs, holdMs) ||
         fleetGuessOver(d.suppressed, d.rider, d.tiedBy, now - d.guessTiedAt, holdMs);
}

// A router silenced on a guess has now given its own network name, and nothing
// ties it to the fleet any more (the caller found no fleetRider for the
// frame): the entry to let go (-1: none). It used to stay silenced for the
// whole encounter, whatever it said about itself.
// Which guesses a name lifts (fleetNameLifts): "a serial-number neighbour",
// and "derived" on an address that is not a derived one itself. fleetTie
// (airwatch_sigs.h) says derived only of a locally administered address, the
// extra network of the router next to it, and that one is silenced whatever
// it is called. A universal address can have got it only from another address
// of a frame it was in, heard before it had given a name: a patrol router
// whose gateway address is the 02: twin of its own, when a data frame through
// it is heard before its first beacon. Only "neighbour" was lifted, and a
// silenced device's sightings are ignored before its name is kept
// (noteSighting), so that router never had a name to be asked for: each data
// frame silenced it again, and it stayed silent with its laptop for as long as
// the fire engine was heard, through every beacon that named it.
static inline bool fleetNameLifts(uint8_t tiedBy, const uint8_t mac[6]) {
  return tiedBy == FLEET_TIE_NEIGHBOUR || (tiedBy == FLEET_TIE_DERIVED && !(mac[0] & 0x02));
}
template <class D>
static inline int fleetLiftable(const D* cache, size_t n, const uint8_t mac[6], uint32_t now, uint32_t gapMs) {
  for (size_t i = 0; i < n; ++i) {
    const D& d = cache[i];
    if (!d.valid || memcmp(d.mac, mac, 6) != 0) continue;
    return (d.suppressed && fleetNameLifts(d.tiedBy, d.mac) && (now - d.lastSeen) < gapMs) ? static_cast<int>(i) : -1;
  }
  return -1;
}
template <class D>
static inline void fleetLetGo(D& d) {
  d.suppressed = false;
  d.tiedBy     = FLEET_TIE_NONE;
}

// A router silenced on a guess is tracked again (it gave its own name, or
// police evidence): what was silenced only for using it is let go with it,
// to be a new encounter at its next frame. Such a rider
// stayed silenced for as long as the fleet router was heard: "is its router
// still heard" (fleetRiderGone, airwatch_sigs.h) found the fleet router a few
// serial numbers from the rider's own, while the rider's traffic to its own,
// now alerting, router tied it to nothing. So a patrol car whose laptop was
// heard before its router's name showed one device next to a fire engine, not
// two.
// Only riders silenced on a guess themselves: one seen using the fleet's own
// router since is the fleet's.
// letGo(device) closes the entry (the caller's part: its log line, what its
// last encounter leaves behind). The slot is then freed here. The rider sent
// nothing at this moment, so it is not given an encounter that starts now: one
// was, and when it was heard a moment later that frame was not its first. It
// beeped without the wait for a fleet name, was left out of the encounter
// count and was logged as seen again, not as new. Its next frame claims a slot
// like any device heard for the first time.
template <class D, class F>
static inline void fleetLetGoRiders(D* cache, size_t n, const uint8_t router[6], F letGo) {
  for (size_t i = 0; i < n; ++i) {
    D& o = cache[i];
    if (!o.valid || !o.suppressed || !o.rider || fleetTieIsSure(o.tiedBy)) continue;
    if (memcmp(o.mac, router, 6) == 0) continue;
    if (memcmp(o.riderOf, router, 6) != 0 && !macsSurelySameRouter(o.riderOf, router)) continue;
    letGo(o);
    o.valid = false;
  }
}
