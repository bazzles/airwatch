// AirWatch: the pattern matcher, the network-name signatures and the Fire /
// EMS / transit / school fleet rules, in their own file so the same code runs on the board and on a PC
// (tools/fleet_test.cpp checks them against tools/fleet_cases.txt, and
// server/fleet.py must agree with it: server/test_smoke.py checks that).
// Moved here unchanged from airwatch_v2.ino. Plain C++: no Arduino calls.
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>

constexpr size_t AIRWATCH_FLEET_SSID_MAX = 32;   // = AIRWATCH_MAX_SSID_LEN (the sketch checks)

enum TargetCategory : uint8_t {
  CAT_HIGH_CONF = 0,   // vendor/pattern that is specific to law enforcement
  CAT_LOW_CONF  = 1,   // broad vendor, in-vehicle router, or unconfirmed
  CAT_MINOR     = 2    // worth a single tick only, never more (drones)
};                     // lower value = stronger


enum MatchMode : uint8_t {
  MATCH_EXACT,
  MATCH_PREFIX,
  MATCH_SUBSTRING,
  MATCH_WORD,        // pattern with no letter directly before or after it
  MATCH_TOKEN_END,   // pattern with no letter directly after it
  MATCH_TOKEN_START  // pattern with no letter directly before it ("AXON3", not "JAXON")
};

// One pattern test, shared by the SSID, ignore-list and WPS matchers.
// text must already be upper-cased.
static inline bool patternMatches(const char* text, const char* pattern, MatchMode mode) {
  switch (mode) {
    case MATCH_EXACT:
      return strcmp(text, pattern) == 0;
    case MATCH_PREFIX:
      return strncmp(text, pattern, strlen(pattern)) == 0;
    case MATCH_SUBSTRING:
      return strstr(text, pattern) != nullptr;
    case MATCH_WORD:
    case MATCH_TOKEN_END:
    case MATCH_TOKEN_START: {
      const size_t n = strlen(pattern);
      for (const char* p = strstr(text, pattern); p; p = strstr(p + 1, pattern)) {
        const char after = p[n];
        const bool letterAfter  = (after >= 'A' && after <= 'Z');
        const bool letterBefore = (p > text) && (p[-1] >= 'A' && p[-1] <= 'Z');
        const bool afterOk  = mode == MATCH_TOKEN_START || !letterAfter;
        const bool beforeOk = mode == MATCH_TOKEN_END   || !letterBefore;
        if (afterOk && beforeOk) return true;
      }
      return false;
    }
  }
  return false;
}

struct SSIDTarget {
  const char* pattern;
  const char* label;
  TargetCategory category;
  MatchMode mode;
};

// Patterns are compared against the upper-cased SSID.
const SSIDTarget ssidTargets[] = {
  {"AXON",        "Axon Fleet/Body",   CAT_HIGH_CONF, MATCH_PREFIX},
  {"WATCHGUARD",  "WatchGuard Video",  CAT_HIGH_CONF, MATCH_PREFIX},
  {"VISTA",       "Motorola Vista",    CAT_LOW_CONF,  MATCH_PREFIX},    // LOW: "Vista..." apartments, hotels
  {"POLICE",      "Police Network",    CAT_HIGH_CONF, MATCH_SUBSTRING},
  {"PATROL",      "Patrol Unit",       CAT_HIGH_CONF, MATCH_SUBSTRING},   // POLICE (owner's call: false alarms over misses)
  {"GETAC",       "Getac Unit",        CAT_HIGH_CONF, MATCH_PREFIX},
  {"MDT-",        "Mobile Terminal",   CAT_HIGH_CONF, MATCH_PREFIX},
  {"COBAN",       "Coban Unit",        CAT_HIGH_CONF, MATCH_PREFIX},
  {"PANCAR",      "Panasonic Fleet",   CAT_HIGH_CONF, MATCH_PREFIX},
  {"L3-MOBILE",   "L3 MobileVision",   CAT_HIGH_CONF, MATCH_PREFIX},
  {"FIRSTNET",    "FirstNet Uplink",   CAT_LOW_CONF,  MATCH_PREFIX},
  {"CRADLEPOINT", "Cradlepoint",       CAT_LOW_CONF,  MATCH_PREFIX},
  {"CRADLPT",     "Cradlepoint",       CAT_LOW_CONF,  MATCH_PREFIX},
  {"SIERRA",      "Sierra AirLink",    CAT_LOW_CONF,  MATCH_PREFIX},
  {"AIRLINK",     "Sierra AirLink",    CAT_LOW_CONF,  MATCH_PREFIX},
  // Seen on the access points of a Virginia State Police station (marks,
  // Nov 2026): "COVA-VASP" next to "Virginia_Hotspot" on the same radios.
  {"COVA-VASP",   "VA State Police",   CAT_HIGH_CONF, MATCH_SUBSTRING},
  // Any Commonwealth of Virginia network name, e.g. a laptop probing for
  // "COVA-DSA" at a police sighting (drive 179). MAYBE: state offices too.
  // COVA-VASP above still wins (strongest match).
  {"COVA-",       "VA State network",  CAT_LOW_CONF,  MATCH_PREFIX},
  {"VASP",        "VA State Police?",  CAT_LOW_CONF,  MATCH_WORD},
  {"VIRGINIA_HOTSPOT", "VA State Hotspot", CAT_LOW_CONF, MATCH_PREFIX},
  {"VSP",         "State Police",      CAT_LOW_CONF,  MATCH_PREFIX},
  {"SHERIFF",     "Sheriff Dept",      CAT_LOW_CONF,  MATCH_SUBSTRING},
  // "PD-R1900" on a Cradlepoint at a confirmed police sighting (drive 191,
  // Dec 2026). POLICE, prefix only; drop to MAYBE if it ever gets noisy.
  {"PD-",         "Police Dept",       CAT_HIGH_CONF, MATCH_PREFIX},
  // ("NextDVP-U<serial>" was here: 10 units at 8 fixed roadside spots, in 31
  // background samples - traffic-signal detection gear (Iteris Vantage Next).
  // It could not be quieted automatically, police having been seen near those
  // intersections, so it beeped MAYBE there. Removed Dec 2026; still logged.)
  // Brother PocketJet PJ-773 / PJ-883: in-car e-ticket printers, on Wi-Fi
  // Direct ("DIRECT-xxxxx_PJ-773"). Parking and utility crews print too: MAYBE.
  {"_PJ-773",     "PocketJet printer", CAT_LOW_CONF,  MATCH_SUBSTRING},
  {"_PJ-883",     "PocketJet printer", CAT_LOW_CONF,  MATCH_SUBSTRING},
  // Digi TX54 / TX64 vehicle routers' factory network names ("Digi-TX54-<serial>").
  // Buses, rail and utilities use them too: MAYBE, like Cradlepoint.
  {"DIGI-TX54-",  "Digi vehicle router", CAT_LOW_CONF, MATCH_PREFIX},
  {"DIGI-TX64-",  "Digi vehicle router", CAT_LOW_CONF, MATCH_PREFIX},
  // Laptops probing for "govt" at three police sightings (drives 129, 173,
  // 220), but also on drives 204, 205, 209, 211, 215 and 219 with no police
  // confirmed (two of them beside a "govt" building). Whole word, MAYBE.
  // An access point broadcasting it is labelled "Govt network" (buildings).
  {"GOVT",        "Govt laptop",       CAT_LOW_CONF,  MATCH_WORD},
  // A Motorola Solutions radio probing for it, and an access point naming it,
  // at a Virginia State Police office (drives 91, 168).
  {"M-RADIOCONFIG", "Motorola RadioCfg", CAT_LOW_CONF,  MATCH_PREFIX},
  {"STATE_POL",   "State Police",      CAT_LOW_CONF,  MATCH_PREFIX},
  // Confirmed on a marked Henrico PD truck (drive 73, Nov 2026): its
  // Cradlepoint broadcast "GRTC-MT Wifi" and "GRTC-Radio", and its Motorola
  // radio looked for "GRTC-Radio". The names also catch the second network,
  // whose derived address the Cradlepoint prefix does not. LOW until more
  // sightings show these are always police.
  {"GRTC-MT",     "GRTC/Henrico unit", CAT_LOW_CONF,  MATCH_PREFIX},
  {"GRTC-RADIO",  "GRTC/Henrico unit", CAT_LOW_CONF,  MATCH_EXACT},
  // [new] Cradlepoint factory SSIDs are "<model>-<3 hex digits>"
  {"IBR6",        "Cradlepoint IBR",   CAT_LOW_CONF,  MATCH_PREFIX},
  {"IBR9",        "Cradlepoint IBR",   CAT_LOW_CONF,  MATCH_PREFIX},
  {"IBR1",        "Cradlepoint IBR",   CAT_LOW_CONF,  MATCH_PREFIX},
  {"R1900-",      "Cradlepoint R1900", CAT_LOW_CONF,  MATCH_PREFIX},
  {"R920-",       "Cradlepoint R920",  CAT_LOW_CONF,  MATCH_PREFIX},
  {"R980-",       "Cradlepoint R980",  CAT_LOW_CONF,  MATCH_PREFIX},
  {"R2100-",      "Cradlepoint R2100", CAT_LOW_CONF,  MATCH_PREFIX},
  // Unconfirmed factory / fleet name formats (no capture yet): MAYBE only,
  // and only with the separator, so ordinary names don't match. If the
  // Signature finder never sees them at police marks, delete them.
  {"4RE-",        "WatchGuard 4RE?",   CAT_LOW_CONF,  MATCH_PREFIX},
  {"4RE_",        "WatchGuard 4RE?",   CAT_LOW_CONF,  MATCH_PREFIX},
  {"M500-",       "WatchGuard M500?",  CAT_LOW_CONF,  MATCH_PREFIX},
  {"V300-",       "WatchGuard V300?",  CAT_LOW_CONF,  MATCH_PREFIX},   // restored; Shenzhen Phaten dashcams are quiet (see dashcamV300)
  {"V700-",       "WatchGuard V700?",  CAT_LOW_CONF,  MATCH_PREFIX},
  {"MP70-",       "Sierra MP70?",      CAT_LOW_CONF,  MATCH_PREFIX},
  {"MP70_",       "Sierra MP70?",      CAT_LOW_CONF,  MATCH_PREFIX},
  {"MG90-",       "Sierra MG90?",      CAT_LOW_CONF,  MATCH_PREFIX},
  {"MG90_",       "Sierra MG90?",      CAT_LOW_CONF,  MATCH_PREFIX},
  {"XR60-",       "Sierra XR60?",      CAT_LOW_CONF,  MATCH_PREFIX},
  {"XR80-",       "Sierra XR80?",      CAT_LOW_CONF,  MATCH_PREFIX},
  {"XR90-",       "Sierra XR90?",      CAT_LOW_CONF,  MATCH_PREFIX},
  // Axon Body 2 / 3 / 4, as GhostESP's detector lists them (Dec 2026). Axon's own
  // manuals do not give a camera's network name: unconfirmed like the rest here.
  {"AB2-",        "Axon Body 2?",      CAT_LOW_CONF,  MATCH_PREFIX},
  {"AB3-",        "Axon Body 3?",      CAT_LOW_CONF,  MATCH_PREFIX},
  {"AB4-",        "Axon Body 4?",      CAT_LOW_CONF,  MATCH_PREFIX},
  // [new] educated guesses, unconfirmed in the field
  {"ARBITRATOR",  "Arbitrator Video",  CAT_LOW_CONF,  MATCH_SUBSTRING},
  {"BODYWORN",    "BodyWorn Cam",      CAT_LOW_CONF,  MATCH_SUBSTRING}
};
constexpr size_t NUM_SSID_TARGETS = sizeof(ssidTargets) / sizeof(ssidTargets[0]);

// Several entries can match one name ("VISTA-POLICE" is both VISTA and
// POLICE): the strongest category wins (POLICE over MAYBE over MINOR), then
// the longer, more specific pattern. Table order no longer matters.
static inline bool strongerTarget(TargetCategory cat, const char* pattern,
                                  TargetCategory bestCat, const char* bestPattern) {
  if (cat != bestCat) return cat < bestCat;            // lower value = stronger
  return strlen(pattern) > strlen(bestPattern);
}


static inline const SSIDTarget* matchSSID(const char* ssid, size_t* matchedIndex = nullptr) {
  if (!ssid || !*ssid) return nullptr;

  const SSIDTarget* best = nullptr;
  for (size_t i = 0; i < NUM_SSID_TARGETS; ++i) {
    const SSIDTarget& t = ssidTargets[i];
    if (!patternMatches(ssid, t.pattern, t.mode)) continue;
    if (!best || strongerTarget(t.category, t.pattern, best->category, best->pattern)) {
      best = &t;
      if (matchedIndex) *matchedIndex = i;
    }
  }
  return best;
}

// What a silenced router is labelled (the journal and the review page say it).
constexpr char FLEET_EMERGENCY[]  = "Fire/EMS/school";
constexpr char FLEET_COMMERCIAL[] = "Commercial fleet";
constexpr char FLEET_BUSINESS[]   = "Business router";

struct IgnoredSSIDTarget {
  const char* pattern;
  MatchMode mode;
  const char* label;     // FLEET_EMERGENCY, FLEET_COMMERCIAL or FLEET_BUSINESS
};

// Non-law-enforcement fleets (Fire, EMS, transit, schools) that often use
// Cradlepoint, Sierra AirLink, or Peplink routers. Compared against the
// upper-cased SSID. A router broadcasting one of these is silenced unless
// the same frame also carries a HIGH (police-specific) signature.
//
// Short patterns use TOKEN_START / WORD / TOKEN_END so they cannot fire inside
// ordinary words: "EMS" must start a word ("EMS-4", "COUNTY EMS", "EMS12",
// "EMSdata") and so never matches "SYSTEMS" or "ITEMS"; "MEDIC" matches "MEDIC7"
// and "PARAMEDIC" but not "MEDICAL". A run-together name ending in it, such as
// "HenricoEMS", is NOT caught: add it here as its own line if you see it.
// Also by name, from the owner's drives (Dec 2026): ambulance fleets, commercial
// vehicle fleets, and fixed business backup routers next to a place police were
// seen (so the automatic quiet list could not take them). None was ever at a
// police sighting as what was alerting.
const IgnoredSSIDTarget ignoredSsidTargets[] = {
  {"FIRE",      MATCH_SUBSTRING, FLEET_EMERGENCY},   // e.g. "HenricoFire"
  {"RESCUE",    MATCH_SUBSTRING, FLEET_EMERGENCY},
  {"AMBULANCE", MATCH_SUBSTRING, FLEET_EMERGENCY},
  {"TRANSIT",   MATCH_SUBSTRING, FLEET_EMERGENCY},
  {"SCHOOL",    MATCH_SUBSTRING, FLEET_EMERGENCY},
  {"EMS",       MATCH_TOKEN_START, FLEET_EMERGENCY}, // "EMSdata" (6 alerts) too
  {"EMT",       MATCH_WORD,      FLEET_EMERGENCY},
  {"BUS",       MATCH_WORD,      FLEET_EMERGENCY},
  {"MEDIC",     MATCH_TOKEN_END, FLEET_EMERGENCY},
  {"ENGINE",    MATCH_TOKEN_END, FLEET_EMERGENCY},   // "ENGINE12", not "ENGINEERING"
  {"LADDER",    MATCH_TOKEN_END, FLEET_EMERGENCY},
  {"GMREPCR",   MATCH_PREFIX,    FLEET_EMERGENCY},   // ambulance reports (14 alerts, 7 drives)
  {"RAA",       MATCH_EXACT,     FLEET_EMERGENCY},   // Richmond Ambulance Authority (6; a "nothing" press)
  {"GOENERGY",  MATCH_PREFIX,    FLEET_COMMERCIAL},  // 40 alerts on 9 drives
  {"LWTRANS",   MATCH_PREFIX,    FLEET_COMMERCIAL},  // followed for 1.9 km, a "nothing" press
  {"NIFLEET",   MATCH_PREFIX,    FLEET_COMMERCIAL},
  {"H2H-",      MATCH_PREFIX,    FLEET_COMMERCIAL},
  {"WHUIS",     MATCH_EXACT,     FLEET_BUSINESS},    // a restaurant's backup routers
  {"WHMICROS",  MATCH_EXACT,     FLEET_BUSINESS},
  {"BURGER HAVEN", MATCH_PREFIX, FLEET_BUSINESS},
  {"OEMS",      MATCH_PREFIX,    FLEET_COMMERCIAL},  // "OEMS Plumcase": a "nothing" press (drive 204)
  {"CLUB DEMONSTRATION", MATCH_PREFIX, FLEET_BUSINESS},   // in-store demo staff
  {"H&R BLOCK", MATCH_PREFIX,    FLEET_BUSINESS}
};
constexpr size_t NUM_IGNORED_SSID_TARGETS = sizeof(ignoredSsidTargets) / sizeof(ignoredSsidTargets[0]);

// Words that contain a fleet word but are not a fleet ("FIREWALL" has FIRE in
// it). They are blanked out before the fleet check, so "HENRICOFIRE" and
// "FIRE-12" still count while "FIREWALL" or "AMAZON FIRETV" do not. Upper case.
const char* const ignoredSsidExceptions[] = {
  "FIREWALL", "FIRESTONE", "FIREFOX", "FIREFLY", "FIRETV", "FIRE TV", "FIRESTICK", "FIRE STICK",
  "FIREPLACE", "FIRESIDE", "CAMPFIRE", "BONFIRE", "SPITFIRE", "FIREBIRD", "FIREBALL", "FIREHOUSE SUBS",
};

// Which fleet rule an (upper-cased) network name matches: its index in
// ignoredSsidTargets, or -1 for none.
static inline int ignoredSsidRule(const char* ssidIn) {
  if (!ssidIn || !*ssidIn) return -1;
  char ssid[AIRWATCH_FLEET_SSID_MAX + 1];
  strncpy(ssid, ssidIn, sizeof(ssid) - 1);
  ssid[sizeof(ssid) - 1] = '\0';
  if (strstr(ssid, "FIRE")) {          // every exception contains FIRE: skip the rest otherwise
    for (const char* x : ignoredSsidExceptions) {
      const size_t n = strlen(x);
      for (char* hit = strstr(ssid, x); hit; hit = strstr(hit + n, x)) memset(hit, ' ', n);
    }
  }

  for (size_t i = 0; i < NUM_IGNORED_SSID_TARGETS; ++i) {
    if (patternMatches(ssid, ignoredSsidTargets[i].pattern, ignoredSsidTargets[i].mode)) return static_cast<int>(i);
  }
  return -1;
}

static inline bool matchIgnoredSSID(const char* ssidIn) { return ignoredSsidRule(ssidIn) >= 0; }
// The label for a silenced router with this (upper-cased) name.
static inline const char* ignoredSsidLabel(const char* ssidIn) {
  const int r = ignoredSsidRule(ssidIn);
  return r >= 0 ? ignoredSsidTargets[r].label : FLEET_EMERGENCY;
}

// LOW name signatures that are police agencies, not equipment makers: like a
// HIGH match, a fleet word in the same name never silences them ("SHERIFF-
// RESCUE-1", "Sheriff School Unit", "VSP-RESCUE"). Makers' names (Cradlepoint,
// FirstNet, Sierra ...) stay LOW and a fleet word still cancels them: a fire
// truck's Cradlepoint is a fire truck's.
const char* const fleetProofSsidPatterns[] = {"SHERIFF", "VSP", "VASP", "STATE_POL"};

static inline bool ssidBeatsFleet(const SSIDTarget* t) {
  if (!t) return false;
  if (t->category == CAT_HIGH_CONF) return true;
  for (const char* p : fleetProofSsidPatterns)
    if (strcmp(t->pattern, p) == 0) return true;
  return false;
}

// A fire department's own network, by name (upper-cased). A device that
// searches for it, or joins it, is the fire department's: on drive 290 (Dec
// 2026) a laptop searched for "govt" and "HenricoFire", and one on drive 233
// did too, so "govt" is a name the whole county's laptops know. Its MAYBE is
// silent (owner's call; fireAskNote, airwatch_track.h). Only this name: a
// school officer's laptop may well know the school's network.
const char* const fireSearchPrefixes[] = {"HENRICOFIRE"};
static inline bool isFireSearchName(const char* ssid) {
  if (!ssid) return false;
  for (const char* p : fireSearchPrefixes)
    if (strncmp(ssid, p, strlen(p)) == 0) return true;
  return false;
}

// Capture filter: is a frame with a fleet's name and nothing else in it wanted?
// A beacon (0x08) or scan answer (0x05) silences its router, a join request
// (0x00, 0x02) the router it goes to. A search (0x04) says something about its
// sender only when it is for a fire department's network.
static inline bool fleetNameFrameWanted(uint8_t subtype, const char* ssid) {
  if (subtype == 0x04) return isFireSearchName(ssid);
  return subtype == 0x08 || subtype == 0x05 || subtype == 0x00 || subtype == 0x02;
}

// The strongest signature in the name that a fleet word cannot silence, or
// nullptr. Not always matchSSID()'s answer: that is the longest pattern, so in
// "Sheriff BodyWorn School" it is the camera maker's, and the agency's name
// next to it used to be overlooked.
static inline const SSIDTarget* fleetProofSsid(const char* ssid, size_t* matchedIndex = nullptr) {
  if (!ssid || !*ssid) return nullptr;
  const SSIDTarget* best = nullptr;
  for (size_t i = 0; i < NUM_SSID_TARGETS; ++i) {
    const SSIDTarget& t = ssidTargets[i];
    if (!ssidBeatsFleet(&t) || !patternMatches(ssid, t.pattern, t.mode)) continue;
    if (!best || strongerTarget(t.category, t.pattern, best->category, best->pattern)) {
      best = &t;
      if (matchedIndex) *matchedIndex = i;
    }
  }
  return best;
}

// Decides what an (upper-cased) SSID means. Police patterns are checked
// first: a HIGH police match, or a police agency's LOW name (above), always
// wins, so "County Police Systems", "FIRE-POLICE" or "Sheriff School Unit"
// can never be swallowed by the ignore list. Otherwise an ignore-list hit
// marks the network as a non-police fleet and cancels any LOW match (e.g.
// "FIRSTNET-EMS 12").
static inline const SSIDTarget* classifySsid(const char* ssid, bool& ignored, size_t* matchedIndex = nullptr) {
  ignored = false;
  size_t index = 0;
  const SSIDTarget* match = matchSSID(ssid, &index);
  if (!ssidBeatsFleet(match) && matchIgnoredSSID(ssid)) {
    match = fleetProofSsid(ssid, &index);   // an agency's name beside the maker's and the fleet word
    if (!match) {
      ignored = true;
      return nullptr;
    }
  }
  if (match && matchedIndex) *matchedIndex = index;
  return match;
}
