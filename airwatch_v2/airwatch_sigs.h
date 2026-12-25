// AirWatch: the address, WPS and Bluetooth signature tables and the pure
// functions that match them, in their own file so the same code runs on the
// board and on a PC (tools/sig_test.cpp checks them against
// tools/sig_cases.txt). Moved here unchanged from airwatch_v2.ino (except
// matchBleNameMask, the loop the Bluetooth parser ran inline).
// Plain C++: no Arduino calls. Needs airwatch_match.h first.
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include "airwatch_match.h"

struct MacPrefixTarget {
  uint64_t prefix;
  uint8_t  prefixBits;     // 24 (MA-L), 28 (MA-M) or 36 (MA-S)
  const char* label;
  TargetCategory category;
};



struct WPSTarget {
  const char* pattern;
  const char* label;
  TargetCategory category;
  MatchMode mode;
};

struct BleCompanyTarget {
  uint16_t companyId;      // Bluetooth SIG company identifier
  const char* label;
  TargetCategory category;
};

struct BleServiceTarget {
  uint16_t uuid16;         // 16-bit service UUID
  const char* label;
  TargetCategory category;
};

struct BleNameTarget {
  const char* pattern;     // upper-case, matched against the upper-cased advertised name
  const char* label;
  TargetCategory category;
  MatchMode mode;          // see patternMatches(): a short brand inside a longer word is not that brand
};

// Every prefix below was checked against nmap's copy of the IEEE registry
// (Nov 2026); the trailing comment is the registered owner. The 25 entries
// from v1 that are registered to unrelated companies (Intel, HP,
// Apple, Nintendo, Huawei, Cisco, Microsoft, Lenovo, the shared IEEE blocks
// 70:B3:D5 and 00:50:C2, ...) are gone: they could not match police gear.
const MacPrefixTarget prefixTargets[] = {
  // --- HIGH: vendors that sell essentially only to law enforcement ---
  {0x0025DFULL,    24, "Axon",             CAT_HIGH_CONF},  // Axon Enterprise
  {0x001D96ULL,    24, "WatchGuard Video", CAT_HIGH_CONF},  // WatchGuard Video
  {0xFC019EULL,    24, "Vievu Cam",        CAT_HIGH_CONF},  // Vievu
  {0x0023BDULL,    24, "Digital Ally",     CAT_HIGH_CONF},  // Digital Ally
  {0x001BBEULL,    24, "ICOP Digital",     CAT_HIGH_CONF},  // Icop Digital
  {0x0022AFULL,    24, "Safety Vision",    CAT_HIGH_CONF},  // Safety Vision
  {0xE41E0ABULL,   28, "Safety Vision",    CAT_HIGH_CONF},  // Safety Vision (MA-M)   [new]
  {0x0009BCULL,    24, "Utility BodyWorn", CAT_HIGH_CONF},  // Utility
  {0x0016EDULL,    24, "Utility Inc",      CAT_HIGH_CONF},  // Utility
  {0x3873EA0ULL,   28, "L3 Mobile-Vision", CAT_HIGH_CONF},  // L-3 Mobile-Vision (MA-M) [new]
  {0x58E876CULL,   28, "Kustom Signals",   CAT_HIGH_CONF},  // Kustom Signals (MA-M)  [new]
  {0x1C8259DULL,   28, "Stalker Radar",    CAT_HIGH_CONF},  // Applied Concepts (MA-M) [new]
  {0x6C1811ULL,    24, "Decatur Radar",    CAT_HIGH_CONF},  // Decatur Electronics

  // --- LOW: right vendor, but they also sell far beyond policing ---
  // Motorola Solutions (radios, body cams, also business radios / cameras)
  {0x00047DULL,    24, "Motorola Solutions", CAT_LOW_CONF},
  {0x001885ULL,    24, "Motorola Solutions", CAT_LOW_CONF},
  {0x001F92ULL,    24, "Motorola Solutions", CAT_LOW_CONF},
  {0x4CCC34ULL,    24, "Motorola Solutions", CAT_LOW_CONF},
  {0x10746FULL,    24, "Motorola Solutions", CAT_LOW_CONF},
  {0xB8E28CULL,    24, "Motorola Solutions", CAT_LOW_CONF},
  {0x002075ULL,    24, "Motorola Comms",     CAT_LOW_CONF},  // Motorola Communication Israel
  {0x9C862BULL,    24, "Motorola Solutions", CAT_LOW_CONF},  // Motorola Solutions Malaysia  [registry]

  // Unconfirmed Axon addresses listed by SquachWatch-CYD. E4:05:40 is not in
  // the IEEE registry at all; 28:24:FF belongs to WNC, a contract maker that
  // builds for many brands. LOW so the logs can show whether they earn it.
  {0xE40540ULL,    24, "Axon? (unreg.)",     CAT_LOW_CONF},
  {0x2824FFULL,    24, "Axon? (WNC)",        CAT_LOW_CONF},

  // Rugged terminals / in-car video
  {0x001987ULL,    24, "Panasonic Mobile",   CAT_LOW_CONF},  // Panasonic Mobile Communications
  {0x008045ULL,    24, "Panasonic",          CAT_LOW_CONF},  // Matsushita Electric
  {0x54CD10ULL,    24, "Panasonic Mobile",   CAT_LOW_CONF},  // Panasonic Mobile Comms   [registry]
  {0xD8B12AULL,    24, "Panasonic Mobile",   CAT_LOW_CONF},  // Panasonic Mobile Comms   [registry]
  {0xB8208EULL,    24, "Panasonic Connect",  CAT_LOW_CONF},  // Toughbook maker          [registry]
  {0x4C364EULL,    24, "Panasonic Connect",  CAT_LOW_CONF},  // Toughbook maker          [registry]
  {0xBC3E0BULL,    24, "Panasonic Connect",  CAT_LOW_CONF},  // Toughbook maker          [registry]
  {0xD42DC5ULL,    24, "i-PRO Camera",       CAT_LOW_CONF},  // i-PRO                  [new]
  {0x9C83BFULL,    24, "PRO-Vision Video",   CAT_LOW_CONF},  // PRO-Vision             [new]
  {0x001570ULL,    24, "Zebra Device",       CAT_LOW_CONF},  // Zebra Technologies
  // Two more of Zebra's 17 ranges, the ones heard at police sightings: 84:24:8D
  // (4 devices, only at police presses, drives 271 / 272 beside a police car)
  // and C8:1C:FE (drive 244). The other ranges were heard at "nothing" presses
  // or not at all; stores and delivery fleets use Zebra too, so they wait.
  {0x84248DULL,    24, "Zebra Device",       CAT_LOW_CONF},
  {0xC81CFEULL,    24, "Zebra Device",       CAT_LOW_CONF},
  {0xD0E40BULL,    24, "Vievu? (unverif)",   CAT_LOW_CONF},  // registered to "Wearable"; unconfirmed

  // Radios, tactical comms, ALPR, sirens, docks
  {0x0017F3ULL,    24, "Harris Comms",       CAT_LOW_CONF},
  {0x0006ECULL,    24, "Harris Comms",       CAT_LOW_CONF},
  {0x0000C3ULL,    24, "Harris Comms",       CAT_LOW_CONF},
  {0x000268ULL,    24, "Harris Govt",        CAT_LOW_CONF},
  {0x001027ULL,    24, "L-3 Comms",          CAT_LOW_CONF},  // L-3 Communications East
  {0xA47C1FULL,    24, "Cobham Tactical",    CAT_LOW_CONF},
  {0x0CBF15ULL,    24, "Genetec ALPR",       CAT_LOW_CONF},
  {0x00BF15ULL,    24, "Genetec ALPR",       CAT_LOW_CONF},
  {0x000AB1ULL,    24, "Genetec ALPR",       CAT_LOW_CONF},  // Genetec's third registered range (audit, Dec 2026)
  {0x0040DEULL,    24, "ELSAG ALPR",         CAT_LOW_CONF},  // Elsag Datamat          [new]
  {0x70B3D51C5ULL, 36, "ELSAG ALPR",         CAT_LOW_CONF},  // Elsag (MA-S)           [new]
  {0x00173DULL,    24, "Neology ALPR",       CAT_LOW_CONF},  // Neology                [new]
  {0x083C030ULL,   28, "Federal Signal",     CAT_LOW_CONF},  // Federal Signal SSG (MA-M) [new]
  {0x001F9CULL,    24, "Havis Dock",         CAT_LOW_CONF},  // Havis                  [new]
  {0x70B3D5983ULL, 36, "Havis Dock",         CAT_LOW_CONF},  // Havis (MA-S)           [new]
  {0x68DA73BULL,   28, "Gamber-Johnson",     CAT_LOW_CONF},  // Gamber-Johnson (MA-M)  [new]
  {0x8C1F6442BULL, 36, "Gamber-Johnson",     CAT_LOW_CONF},  // MA-S blocks           [registry]
  {0x8C1F64CB5ULL, 36, "Gamber-Johnson",     CAT_LOW_CONF},
  {0x8C1F6404CULL, 36, "Gamber-Johnson",     CAT_LOW_CONF},
  {0x70B3D5178ULL, 36, "Gamber-Johnson",     CAT_LOW_CONF},
  {0x70B3D5DBCULL, 36, "Gamber-Johnson",     CAT_LOW_CONF},
  {0x70B3D5E34ULL, 36, "Gamber-Johnson",     CAT_LOW_CONF},
  // Older small blocks (36 bits inside IEEE's shared 00:50:C2) and two radio
  // makers' blocks the list did not have, from a check against the whole
  // registry (Dec 2026). None heard yet: MAYBE. Genetec's 00:50:C2:BE:7 is left
  // out on purpose: it sells fixed plate readers as well as patrol car ones.
  {0x0050C2D9CULL, 36, "Gamber-Johnson",     CAT_LOW_CONF},  // laptop docks           [registry]
  {0x0050C284FULL, 36, "Gamber-Johnson",     CAT_LOW_CONF},
  {0x0050C2A72ULL, 36, "Gamber-Johnson",     CAT_LOW_CONF},
  {0x0050C26DCULL, 36, "L3 Mobile-Vision",   CAT_LOW_CONF},  // in-car video           [registry]
  {0x0050C2A4BULL, 36, "L3 Mobile-Vision",   CAT_LOW_CONF},

  // In-vehicle cellular routers (also buses, utility trucks, kiosks)
  {0x003044ULL,    24, "Cradlepoint GW",     CAT_LOW_CONF},
  {0x00E01CULL,    24, "Cradlepoint GW",     CAT_LOW_CONF},
  {0x00A0D5ULL,    24, "Sierra AirLink",     CAT_LOW_CONF},
  {0x28A331ULL,    24, "Sierra AirLink",     CAT_LOW_CONF},
  {0x50139DULL,    24, "Sierra AirLink",     CAT_LOW_CONF},
  {0x64CE6EULL,    24, "Sierra AirLink",     CAT_LOW_CONF},
  {0xCC934AULL,    24, "Sierra AirLink",     CAT_LOW_CONF},
  {0x84DB2FULL,    24, "Sierra AirLink",     CAT_LOW_CONF},
  {0x00116EULL,    24, "Peplink Router",     CAT_LOW_CONF},
  {0x6CA3D3ULL,    24, "Peplink Router",     CAT_LOW_CONF},  // Peplink International   [registry]
  {0xD413F8ULL,    24, "Peplink Router",     CAT_LOW_CONF},
  {0x1056CAULL,    24, "Peplink Router",     CAT_LOW_CONF},
  {0x001ADDULL,    24, "Pepwave Router",     CAT_LOW_CONF},  // PePWave                [new]
  // CalAmp vehicle telematics with Wi-Fi, networks named like unit numbers
  // ("33568", "LP51310"): 5 of 23 police sightings, 7 of 209 elsewhere, 12
  // devices on 5 drives (Dec 2026). Fleets of every kind use them: MAYBE until
  // one is matched to a police unit.
  {0x000A99ULL,    24, "CalAmp fleet unit?", CAT_LOW_CONF},
  // Radio makers beside Motorola (P25 radios; newer ones have Wi-Fi / Bluetooth
  // for programming), and Digi's vehicle routers. None heard yet (Dec 2026):
  // MAYBE until one is at a police sighting. Utilities and transit use them too.
  {0x0008B8ULL,    24, "E.F. Johnson radio", CAT_LOW_CONF},   // E.F. Johnson (Viking P25)
  {0x000DCAULL,    24, "Tait radio",         CAT_LOW_CONF},   // Tait Electronics
  {0x8C1F64A78ULL, 36, "Tait radio",         CAT_LOW_CONF},   // TAIT Global (MA-S)   [registry]
  {0x00E1F8ULL,    24, "BK radio",           CAT_LOW_CONF},   // BK Technologies (P25) [registry]
  {0x00409DULL,    24, "Digi vehicle router", CAT_LOW_CONF},  // Digi International ("DigiBoard")
  {0xA8C0EAULL,    24, "Pepwave Router",     CAT_LOW_CONF},  // Pepwave Limited        [new]

  // --- MINOR: one tick only ---
  {0x381D14ULL,    24, "Skydio Drone",       CAT_MINOR}      // Skydio: police drone programs
};
constexpr size_t NUM_PREFIX_TARGETS = sizeof(prefixTargets) / sizeof(prefixTargets[0]);

const WPSTarget wpsTargets[] = {
  {"CRADLEPOINT", "Cradlepoint HW",    CAT_LOW_CONF,  MATCH_SUBSTRING},
  {"SIERRA",      "Sierra AirLink HW", CAT_LOW_CONF,  MATCH_SUBSTRING},
  {"AIRLINK",     "Sierra AirLink HW", CAT_LOW_CONF,  MATCH_SUBSTRING},
  {"PEPWAVE",     "Pepwave HW",        CAT_LOW_CONF,  MATCH_SUBSTRING},
  {"PEPLINK",     "Peplink HW",        CAT_LOW_CONF,  MATCH_SUBSTRING},
  {"GETAC",       "Getac System HW",   CAT_HIGH_CONF, MATCH_SUBSTRING},
  {"TOUGHBOOK",   "Panasonic Toughbook",CAT_HIGH_CONF, MATCH_SUBSTRING},
  {"TOUGHPAD",    "Panasonic Toughpad",CAT_HIGH_CONF, MATCH_SUBSTRING},
  // Brother PocketJet in-car ticket printers by model, in WPS or a Wi-Fi Direct
  // name (the network names "DIRECT-..._PJ-773" are in airwatch_match.h). MAYBE.
  {"PJ-773",      "PocketJet printer", CAT_LOW_CONF,  MATCH_SUBSTRING},
  {"PJ-883",      "PocketJet printer", CAT_LOW_CONF,  MATCH_SUBSTRING},
  // ("PANASONIC" anywhere in WPS was here, as "Panasonic HW": 5 alerts, never at
  // any of 25 police sightings - car head units and TVs. Removed Dec 2026;
  // Toughbook / Toughpad below still match.)
  {"MOTOROLA",    "Motorola Device HW",CAT_LOW_CONF,  MATCH_SUBSTRING},   // LOW: Motorola-brand home gateways
  {"AXON",        "Axon System HW",    CAT_HIGH_CONF, MATCH_TOKEN_START},  // not "JAXONS-LAPTOP", "MAXON"
  {"WATCHGUARD",  "WatchGuard HW",     CAT_HIGH_CONF, MATCH_SUBSTRING}
};
constexpr size_t NUM_WPS_TARGETS = sizeof(wpsTargets) / sizeof(wpsTargets[0]);

// --- Bluetooth LE signatures ---
// 0x034D is registered to TASER International (Axon) in the Bluetooth SIG
// company list. The three service UUIDs are the ones the AXEOFF / OUI-SPY
// projects attribute to Axon/TASER. Motorola Solutions is a guess that its
// body cams and radios use their own company ID; confirm with captures.
const BleCompanyTarget bleCompanyTargets[] = {
  {0x034D, "Axon/TASER BLE",   CAT_HIGH_CONF},
  {0x04EC, "Motorola Sol BLE", CAT_LOW_CONF}
};
constexpr size_t NUM_BLE_COMPANY_TARGETS = sizeof(bleCompanyTargets) / sizeof(bleCompanyTargets[0]);

const BleServiceTarget bleServiceTargets[] = {
  {0xFC81, "Axon BLE",       CAT_HIGH_CONF},
  {0xFE6B, "Axon/TASER BLE", CAT_HIGH_CONF},
  {0xFE6C, "Axon/TASER BLE", CAT_HIGH_CONF}
};
constexpr size_t NUM_BLE_SERVICE_TARGETS = sizeof(bleServiceTargets) / sizeof(bleServiceTargets[0]);

const BleNameTarget bleNameTargets[] = {
  // HIGH names must start a word: "Jaxon's Buds", "MAXON", "Saxon" are not Axon
  {"AXON",  "Axon BLE",  CAT_HIGH_CONF, MATCH_TOKEN_START},
  {"TASER", "TASER BLE", CAT_HIGH_CONF, MATCH_TOKEN_START},
  // LOW: these names are not unique to police gear
  {"WATCHGUARD", "WatchGuard BLE", CAT_LOW_CONF, MATCH_SUBSTRING},
  {"GETAC",      "Getac BLE",      CAT_LOW_CONF, MATCH_SUBSTRING},
  {"COBAN",      "Coban BLE",      CAT_LOW_CONF, MATCH_SUBSTRING},
  {"STALKER",    "Stalker BLE",    CAT_LOW_CONF, MATCH_SUBSTRING},
  {"BODYWORN",   "BodyWorn BLE",   CAT_LOW_CONF, MATCH_SUBSTRING}
};
constexpr size_t NUM_BLE_NAME_TARGETS = sizeof(bleNameTargets) / sizeof(bleNameTargets[0]);

// BleEvent carries matches as a one-byte prefix index and 8-bit masks.
static_assert(NUM_PREFIX_TARGETS < 255,       "prefix table too large for BleEvent.prefixIdx");
static_assert(NUM_BLE_COMPANY_TARGETS <= 8,   "BLE company table too large for BleEvent.companyMask");
static_assert(NUM_BLE_SERVICE_TARGETS <= 8,   "BLE service table too large for BleEvent.serviceMask");
static_assert(NUM_BLE_NAME_TARGETS <= 8,      "BLE name table too large for BleEvent.nameMask");

static inline uint64_t macToUint64(const uint8_t mac[6]) {
  return (static_cast<uint64_t>(mac[0]) << 40) |
         (static_cast<uint64_t>(mac[1]) << 32) |
         (static_cast<uint64_t>(mac[2]) << 24) |
         (static_cast<uint64_t>(mac[3]) << 16) |
         (static_cast<uint64_t>(mac[4]) << 8)  |
          static_cast<uint64_t>(mac[5]);
}

static inline bool isGroupMac(const uint8_t mac[6]) {
  return (mac[0] & 0x01) != 0;
}

// First-octet bitmap of the prefix table: lets the capture callback reject
// almost every address with one lookup instead of walking the whole table.
uint8_t prefixFirstOctetMap[32] = {0};

static inline uint8_t prefixFirstOctet(const MacPrefixTarget& t) {
  return static_cast<uint8_t>((t.prefix >> (t.prefixBits - 8)) & 0xFF);
}

// Fills prefixFirstOctetMap from the table (valid entries only; the sketch's
// validateSignatureDatabases() reports the bad ones).
static void buildPrefixFirstOctetMap() {
  memset(prefixFirstOctetMap, 0, sizeof(prefixFirstOctetMap));
  for (size_t i = 0; i < NUM_PREFIX_TARGETS; ++i) {
    const MacPrefixTarget& t = prefixTargets[i];
    if (t.prefixBits != 24 && t.prefixBits != 28 && t.prefixBits != 36) continue;
    const uint8_t first = prefixFirstOctet(t);
    if (first & 0x01) continue;
    prefixFirstOctetMap[first >> 3] |= static_cast<uint8_t>(1U << (first & 7));
  }
}

static const MacPrefixTarget* matchPrefix(uint64_t mac48, size_t* matchedIndex = nullptr) {
  const MacPrefixTarget* best = nullptr;
  size_t bestIndex = 0;
  uint8_t bestBits = 0;

  for (size_t i = 0; i < NUM_PREFIX_TARGETS; ++i) {
    const auto& target = prefixTargets[i];
    const uint64_t extracted = mac48 >> (48 - target.prefixBits);

    if (extracted == target.prefix && target.prefixBits > bestBits) {
      best = &target;
      bestIndex = i;
      bestBits = target.prefixBits;
    }
  }

  if (best && matchedIndex) *matchedIndex = bestIndex;
  return best;
}

// Prefix lookup for a unicast address, with the one-lookup fast reject.
static inline const MacPrefixTarget* matchEligiblePrefixMac(const uint8_t mac[6],
                                                             size_t* matchedIndex = nullptr) {
  if (!mac || isGroupMac(mac)) return nullptr;
  if (!(prefixFirstOctetMap[mac[0] >> 3] & (1U << (mac[0] & 7)))) return nullptr;
  return matchPrefix(macToUint64(mac), matchedIndex);
}

// A router's extra networks (VAPs) are often sent from a derived address:
// its own with the locally-administered bit set in the first byte (and
// sometimes a counter), e.g. Cradlepoint 00:30:44:.. -> 02:/06:30:44:..
// For beacons / probe responses from such an address, try the LOW router
// vendors with the bit cleared; Cradlepoint's own 02:/06:/../1E: pattern
// (a counter above the LA bit) only for Cradlepoint (with any 00: vendor, about 1 random address in
// 3,100 matched). Never for probe requests: phones use random addresses for those.
static bool isCradlepointPrefix(uint64_t prefix) { return prefix == 0x003044ULL || prefix == 0x00E01CULL; }

static const MacPrefixTarget* matchDerivedApPrefix(const uint8_t mac[6], size_t* matchedIndex = nullptr) {
  if (!mac || isGroupMac(mac) || (mac[0] & 0x03) != 0x02) return nullptr;
  uint8_t base[6];
  memcpy(base, mac, 6);
  size_t idx = 0;
  // Most makers just set the "locally administered" bit on their own prefix
  // (Peplink D4:13:F8 -> D6:13:F8, Sierra, Motorola Solutions...): clear it.
  base[0] = static_cast<uint8_t>(mac[0] & ~0x02);
  const MacPrefixTarget* t = matchEligiblePrefixMac(base, &idx);
  if (!t || t->category != CAT_LOW_CONF || t->prefixBits != 24) {
    // Cradlepoint (00:30:44) also sets other bits of the first byte
    // (02:/06:30:44:..): try its first byte as 00, for Cradlepoint only.
    if (mac[0] >= 0x20) return nullptr;            // 02, 06, 0A ... 1E: up to 8 extra networks
    base[0] = 0x00;
    t = matchEligiblePrefixMac(base, &idx);
    if (!t || t->category != CAT_LOW_CONF || t->prefixBits != 24 || !isCradlepointPrefix(t->prefix)) return nullptr;
  }
  if (matchedIndex) *matchedIndex = idx;
  return t;
}

// A home cable modem's WPS block (upper-cased model name or number, device name):
// a SURFboard ("SBG6700AC"), a Motorola cable gateway ("MG7550"), or a
// Motorola-brand modem naming itself "MOTOROLAAP".
// Its "Motorola" fields are not Motorola Solutions: on the owner's drives 12
// alerts, all modems, none at a police press. The detector skips the generic
// "Motorola Device HW" match for such a block; everything else still counts.
static inline bool wpsConsumerModem(const char* modelUpper, const char* nameUpper) {
  if (modelUpper && modelUpper[0] == 'S' && modelUpper[1] == 'B' && modelUpper[2] == 'G' &&
      modelUpper[3] >= '0' && modelUpper[3] <= '9') return true;
  if (modelUpper && modelUpper[0] == 'M' && modelUpper[1] == 'G') {   // MG + four digits: a cable gateway
    int d = 0;
    while (d < 4 && modelUpper[2 + d] >= '0' && modelUpper[2 + d] <= '9') ++d;
    if (d == 4) return true;
  }
  return nameUpper && strcmp(nameUpper, "MOTOROLAAP") == 0;
}

static const WPSTarget* matchWPS(const char* wps, size_t* matchedIndex = nullptr) {
  if (!wps || !*wps) return nullptr;

  const WPSTarget* best = nullptr;                     // strongest, as matchSSID()
  for (size_t i = 0; i < NUM_WPS_TARGETS; ++i) {
    const WPSTarget& t = wpsTargets[i];
    if (!patternMatches(wps, t.pattern, t.mode)) continue;
    if (!best || strongerTarget(t.category, t.pattern, best->category, best->pattern)) {
      best = &t;
      if (matchedIndex) *matchedIndex = i;
    }
  }
  return best;
}

// True when two addresses look like radios of the same physical router:
// same address apart from a small step in the last byte, or apart from the
// first byte (how multi-SSID access points derive their extra BSSIDs).
static bool macsAreSiblings(const uint8_t a[6], const uint8_t b[6]) {
  // The last three bytes as one number, so ..:01:FE and ..:02:01 are 3 apart.
  const int32_t na = (static_cast<int32_t>(a[3]) << 16) | (a[4] << 8) | a[5];
  const int32_t nb = (static_cast<int32_t>(b[3]) << 16) | (b[4] << 8) | b[5];
  const int32_t diff = na - nb;
  const bool near = diff >= -7 && diff <= 7;
  if (memcmp(a, b, 3) == 0) return diff != 0 && near;
  if (memcmp(a + 1, b + 1, 2) != 0) return false;
  // Derived (locally administered) BSSID: first byte differs, the rest the
  // same or a small step away (some drivers change both).
  return (a[0] != b[0]) && ((a[0] | b[0]) & 0x02) && near;
}

// Surely the same router: the same address apart from a first byte that is
// locally administered in at least one of them (an extra network a router
// makes from its own address). macsAreSiblings() above also takes a small step
// in the serial number, and that is a guess: two routers bought together have
// neighbouring numbers too.
static inline bool macsSurelySameRouter(const uint8_t a[6], const uint8_t b[6]) {
  return a[0] != b[0] && ((a[0] | b[0]) & 0x02) && memcmp(a + 1, b + 1, 5) == 0;
}

// Is this text a network name (as the board keeps it: made printable)? Not an
// empty one, and not a hidden network's row of zero bytes, kept as dots.
static inline bool ssidIsAName(const char* text) {
  if (!text) return false;
  for (; *text; ++text)
    if (*text != '.' && *text != ' ') return true;
  return false;
}

// Does a network name just heard from a device (made printable, nullptr or ""
// for none) replace the one kept for it? Not when it is no name and the kept
// one is. Any name heard was copied over the kept one, so a router that hides
// its name in beacons (zero bytes, kept as dots) and gives it in probe
// responses forgot the name at its next beacon. Next to a fleet router by
// serial number it was then silenced as a nameless neighbour by the beacon
// after that and let go by its next probe response, round and round, and what
// used it went round with it.
static inline bool ssidReplaces(const char* kept, const char* heard) {
  return heard && heard[0] && (ssidIsAName(heard) || !ssidIsAName(kept));
}

// What a router silenced as a Fire / EMS / other fleet says about another
// address heard near it. Silencing went by macsAreSiblings() alone, so a patrol
// car's router one serial number away from a fire engine's (one order, shared
// out between the departments) was silenced with it, and the next neighbour
// after that by the first one, down the whole batch.
//  - FLEET_TIE_SURE: it is that router, or surely a network of it: silenced.
//  - FLEET_TIE_DERIVED: a locally administered address a small step away. No
//    router has that as its serial number: it is an extra network, of this
//    router (some drivers change the first byte and step) or of the one next
//    to it. Silenced whatever name it gives, as it always was: the extra
//    networks on a fire engine's router have names of their own.
//  - FLEET_TIE_NEIGHBOUR: a serial number a small step away. Silenced too (a
//    router's second radio is one), unless it has given a network name of its
//    own: that name was checked, it was not a fleet's, and a neighbour's number
//    does not overrule it. It is let go again when it gives its name.
// What is silenced as DERIVED or NEIGHBOUR does not pass it on to its own
// neighbours.
// how: how the silenced one was silenced itself (FLEET_TIE_NONE: by what it
// said itself, a fleet's name). otherNamedItself: the other one has broadcast
// its own (not a fleet's) name.
enum FleetTie : uint8_t { FLEET_TIE_NONE = 0, FLEET_TIE_SURE = 1, FLEET_TIE_NEIGHBOUR = 2, FLEET_TIE_DERIVED = 3 };
static inline FleetTie fleetTie(const uint8_t silenced[6], uint8_t how,
                                const uint8_t other[6], bool otherNamedItself) {
  const bool sure = how != FLEET_TIE_NEIGHBOUR && how != FLEET_TIE_DERIVED;
  const bool same = memcmp(silenced, other, 6) == 0;
  if (same || macsSurelySameRouter(silenced, other)) {
    if (sure) return FLEET_TIE_SURE;
    if (same && how == FLEET_TIE_DERIVED) return FLEET_TIE_DERIVED;   // it stays as it was silenced
    return otherNamedItself ? FLEET_TIE_NONE : FLEET_TIE_NEIGHBOUR;
  }
  if (!sure || !macsAreSiblings(silenced, other)) return FLEET_TIE_NONE;
  if (other[0] & 0x02) return FLEET_TIE_DERIVED;
  return otherNamedItself ? FLEET_TIE_NONE : FLEET_TIE_NEIGHBOUR;
}

// Which Bluetooth name signatures an (upper-cased) advertised name matches:
// bit i = bleNameTargets[i].
static uint8_t matchBleNameMask(const char* upperName) {
  uint8_t mask = 0;
  if (!upperName || !*upperName) return 0;
  for (size_t i = 0; i < NUM_BLE_NAME_TARGETS; ++i)
    if (patternMatches(upperName, bleNameTargets[i].pattern, bleNameTargets[i].mode))
      mask |= static_cast<uint8_t>(1U << i);
  return mask;
}

// ---- What rides on a silenced fleet router ----
// A device silenced as a Fire / EMS / other fleet is one of two things:
//  - the fleet's router: it gave a fleet name, a device joined it under one,
//    or it is another radio of such a router. It stays silenced while it is
//    heard, and what rides on it is silenced with it.
//  - a rider: a laptop, camera or radio seen to use that router. It is
//    silenced on the router's word only, so it silences nothing itself, and
//    its silence ends when the router has gone (riderLetGo below).
// Every silenced device used to count as a fleet router, and any frame as
// riding. So a patrol car's laptop that got one probe response from a school's
// access point (every access point in earshot answers a scan) was silenced,
// silenced its own router with its next frame, and both stayed silenced for as
// long as they were heard: each frame of theirs silenced them again.

// A frame that touches a silenced fleet router (not police by anything in it):
// is its sender silenced too?
// tieFrame: a data frame or a join request. Only those show that the two ends
// use one network. Any other management frame (a probe response, a beacon)
// says so only about a sender that is the fleet router itself or a radio of
// it; sent TO a fleet router by something else, it says nothing: a fire
// engine's router scanning got an answer from the patrol car's router, and
// that answer silenced the patrol car.
static inline bool fleetFrameSilencesSender(bool tieFrame, bool senderIsFleetRouter) {
  return tieFrame || senderIsFleetRouter;
}
// ... and the devices it is addressed to or through? Only on a tie frame: an
// answer to a scan does not show that the scanning device rides on that router.
static inline bool fleetFrameSilencesOthers(bool tieFrame) { return tieFrame; }

// A rider is let go (tracked afresh, as a new encounter) once it has not been
// seen using a fleet router for gapMs and the router it was seen with is no
// longer heard. While that router is in range it stays silenced, however
// rarely its own traffic is heard: a fire engine's laptop does not start to
// beep because it was idle for half a minute.
static inline bool riderLetGo(uint32_t tiedAgoMs, bool routerStillHeard, uint32_t gapMs) {
  return tiedAgoMs >= gapMs && !routerStillHeard;
}

// The rules above over the device cache. Templates, so the board runs them
// over its TrackedDevice cache and tools/sig_test.cpp over a small one of its
// own. A device needs: valid, suppressed (silenced as a fleet), tiedBy (how:
// a FleetTie, FLEET_TIE_NONE = by what it said itself or surely), rider,
// riderTiedAt, riderOf[6], mac[6], lastSeen, tier.

// The silenced fleet router this address is, or is another radio of (its
// slot, -1: none). A rider is not one: it passes nothing on.
template <class D>
static inline int fleetRouterSlot(const D* cache, size_t n, const uint8_t mac[6], uint32_t now, uint32_t gapMs) {
  if (!mac || (mac[0] & 0x01)) return -1;               // a group address is nobody's
  for (size_t i = 0; i < n; ++i) {
    const D& d = cache[i];
    if (!d.valid || !d.suppressed || d.rider) continue;
    if ((now - d.lastSeen) >= gapMs) continue;
    if (memcmp(d.mac, mac, 6) == 0 || macsAreSiblings(d.mac, mac)) return static_cast<int>(i);
  }
  return -1;
}

// Is this very address tracked as POLICE right now: an entry of its own, heard
// within gapMs, not silenced, alerting at policeTier or above? A POLICE alert
// is never silenced (fleetSilence, airwatch_track.h), so no guess is taken for
// such an address either (fleetRider and fleetRideTie there, fleetMarkSilenced
// below). The two rules worked against each other: a patrol car's router with
// a police name on a derived address, a few serial numbers from a fire
// engine's, kept its alert, and a guess still called it the fire engine's
// extra network. Its laptop was silenced for using it by each data frame and
// let go at its next frame, because the router it used was heard and not
// silenced (fleetRiderGone): a new encounter each time, a beep whenever a scan
// of the laptop came in between, a journal line each round.
template <class D>
static inline bool fleetTrackedAsPolice(const D* cache, size_t n, const uint8_t mac[6], uint32_t now, uint32_t gapMs,
                                        uint8_t policeTier) {
  if (!mac || (mac[0] & 0x01)) return false;            // a group address is nobody's
  for (size_t i = 0; i < n; ++i) {
    const D& d = cache[i];
    if (d.valid && !d.suppressed && d.tier >= policeTier && memcmp(d.mac, mac, 6) == 0 &&
        (now - d.lastSeen) < gapMs) return true;
  }
  return false;
}

// The entry of the fleet's own router that this address is (the same address,
// or surely a network of the same router), -1: none. Not one silenced on a
// guess, and not one a small step away: fleetRouterSlot() above takes those
// too, and gives the first it finds.
template <class D>
static inline int fleetOwnRouterSlot(const D* cache, size_t n, const uint8_t mac[6], uint32_t now, uint32_t gapMs) {
  if (!mac || (mac[0] & 0x01)) return -1;
  int network = -1;
  for (size_t i = 0; i < n; ++i) {
    const D& d = cache[i];
    if (!d.valid || !d.suppressed || d.rider) continue;
    if (d.tiedBy == FLEET_TIE_NEIGHBOUR || d.tiedBy == FLEET_TIE_DERIVED) continue;
    if ((now - d.lastSeen) >= gapMs) continue;
    if (memcmp(d.mac, mac, 6) == 0) return static_cast<int>(i);
    if (network < 0 && macsSurelySameRouter(d.mac, mac)) network = static_cast<int>(i);
  }
  return network;
}

// What a frame from addr2 to addr1 through addr3 silences (nothing police in
// it): nobody, its sender only (the fleet router's own beacon or scan answer),
// or everything in it that has a signature (traffic through a fleet router).
// Traffic also counts as the router being heard. Only a frame of the router's
// own that gave a signature or a name did, so a fire engine's access point
// that hides its name and has no signature was forgotten half a minute after
// a laptop joined it, however much the two talked, and the laptop was then
// let go and beeped next to the engine.
// Heard is the fleet's own router only, found by a walk of its own
// (fleetOwnRouterSlot). The slot fleetRouterSlot() gives was marked heard, and
// that is the first entry a small step away. So traffic through a patrol
// car's router that was silenced only as a serial-number neighbour kept the
// fire engine's router "heard" long after the engine was left behind, and the
// engine went on silencing the patrol car for as long as that one was heard.
// (And with the neighbour's entry first in the cache, traffic through the
// fleet's own hidden router marked the neighbour, not the router.)
// senderTie: what ties the sender, by its own address alone, to a silenced
// fleet router (fleetFrame in airwatch_track.h works it out; FLEET_TIE_NONE:
// nothing). The sender counts as the fleet's router, or a radio of it, only
// with such a tie. An address a small step from the router's was enough here,
// which left out the neighbour rule (fleetTie): a patrol car's router with a
// serial number next to a fire engine's, alerting under its own name, was
// silenced by the one answer it sent to the scanning fire engine, and its own
// beacons then kept it silenced.
enum FleetFrame : uint8_t { FLEET_FRAME_NONE = 0, FLEET_FRAME_SENDER = 1, FLEET_FRAME_ALL = 2 };
template <class D>
static inline FleetFrame fleetFrameRule(D* cache, size_t n, const uint8_t addr2[6], const uint8_t addr1[6],
                                        const uint8_t addr3[6], bool tieFrame, FleetTie senderTie, uint32_t now,
                                        uint32_t gapMs) {
  const int sender = senderTie != FLEET_TIE_NONE ? fleetRouterSlot(cache, n, addr2, now, gapMs) : -1;
  int router = sender;
  if (router < 0) router = fleetRouterSlot(cache, n, addr1, now, gapMs);
  // (addr3 is often the sender again, in its own beacon: that was asked above)
  const bool addr3IsSender = addr2 && addr3 && memcmp(addr3, addr2, 6) == 0;
  if (router < 0 && !addr3IsSender) router = fleetRouterSlot(cache, n, addr3, now, gapMs);
  if (router < 0 || !fleetFrameSilencesSender(tieFrame, sender >= 0)) return FLEET_FRAME_NONE;
  if (!fleetFrameSilencesOthers(tieFrame)) return FLEET_FRAME_SENDER;
  int own = fleetOwnRouterSlot(cache, n, addr1, now, gapMs);
  if (own < 0 && !addr3IsSender) own = fleetOwnRouterSlot(cache, n, addr3, now, gapMs);
  if (own < 0 && senderTie == FLEET_TIE_SURE) own = fleetOwnRouterSlot(cache, n, addr2, now, gapMs);
  if (own >= 0) cache[own].lastSeen = now;
  return FLEET_FRAME_ALL;
}

// A rider goes quiet: does this other entry of the cache go quiet with it?
// A rider is silenced on its router's word and passes nothing on, so not for
// a serial number next to its own. Every address a small step away was taken,
// at the moment the rider went quiet and only then: a patrol car's modem three
// serial numbers from a fire engine's (one order, shared out) was silenced
// with it and held for as long as the fire engine's router was heard, beside
// its own alerting router, if it happened to be heard first. Heard a second
// later it alerted throughout.
// Taken along is what is surely the rider's own: its extra network (the same
// address but for a locally administered first byte). And an address a small
// step away that has been heard as an access point hiding its name (a beacon
// or a scan answer with no name in it: the hidden name is kept for it): that
// is a router whose client radio is the rider, not somebody's laptop, and it
// has said nothing for itself. One that gave a name of its own is left alone,
// as it always was (fleetTie).
// A device needs mac[6] and ssid (what it broadcast, "" for nothing).
template <class D>
static inline bool fleetRiderTakesAlong(const D& rider, const D& other) {
  return macsSurelySameRouter(rider.mac, other.mac) ||
         (other.ssid[0] != '\0' && !ssidIsAName(other.ssid) && macsAreSiblings(rider.mac, other.mac));
}

// d is being silenced (or silenced again) on a frame from addr2 to addr1
// through addr3: is it the fleet's router or a rider, and which router does a
// rider ride on? ownFleetName: it gave the fleet name, or was joined under it.
// Which one is not for the caller alone to say: a router's other radio is
// silenced without a fleet name too.
// The radios of d that are already in the cache and go quiet with it (alerting
// below policeTier, heard within gapMs) are the same as d. They were left as
// routers, so a patrol car's router whose client radio used a school's network
// was silenced through that radio and then counted as a fleet router itself:
// it silenced the car's laptop, and nothing let any of them go.
// The router a rider rides on is the first end of the frame that is a silenced
// fleet router or a small step from one, but never an end that is itself
// tracked as POLICE (fleetTrackedAsPolice above): that one is heard and not
// silenced, so a rider of it would be let go at its next frame
// (fleetRiderGone) and silenced again by the frame after, when the guess the
// frame rides on is about another of its addresses.
// Such an end is still taken when the frame has no other. That is a sure tie
// only: a police name on the fleet router's own extra network (the same
// address but for the first byte). No guess is taken for an address tracked as
// POLICE, so a rider on a guess always has another end to ride on, and a sure
// rider is not asked whether the address it used is silenced (fleetRiderGone).
// With that end skipped outright the laptop rode on its own address, which no
// fleet router stands behind: it was let go half a minute after its last data
// frame and beeped at its next scan, with the fire engine still in range.
template <class D>
static inline void fleetMarkSilenced(D* cache, size_t n, D& d, bool ownFleetName, const uint8_t addr2[6],
                                     const uint8_t addr1[6], const uint8_t addr3[6], uint32_t now, uint32_t gapMs,
                                     uint8_t policeTier) {
  const bool goesQuietNow = !d.suppressed && d.tier < policeTier;
  if (ownFleetName || fleetRouterSlot(cache, n, d.mac, now, gapMs) >= 0) {
    d.rider = false;
  } else {
    d.rider       = true;
    d.riderTiedAt = now;
    memcpy(d.riderOf, d.mac, 6);                         // (its own address: no router found)
    const uint8_t* const ends[3] = {addr2, addr1, addr3};
    const uint8_t* policeEnd = nullptr;
    const uint8_t* router    = nullptr;
    for (const uint8_t* e : ends) {
      if (fleetRouterSlot(cache, n, e, now, gapMs) < 0) continue;
      if (fleetTrackedAsPolice(cache, n, e, now, gapMs, policeTier)) {
        if (!policeEnd) policeEnd = e;                     // (only if the frame has no other: see above)
        continue;
      }
      router = e;
      break;
    }
    if (!router) router = policeEnd;
    if (router) memcpy(d.riderOf, router, 6);
  }
  if (!goesQuietNow) return;
  for (size_t i = 0; i < n; ++i) {
    D& o = cache[i];
    if (&o == &d || !o.valid || o.suppressed || o.tier >= policeTier || (now - o.lastSeen) >= gapMs) continue;
    if (!macsAreSiblings(o.mac, d.mac)) continue;
    if (d.rider && !fleetRiderTakesAlong(d, o)) continue;   // (it stays as it is: not silenced, so not marked)
    o.rider       = d.rider;
    o.riderTiedAt = d.riderTiedAt;
    memcpy(o.riderOf, d.riderOf, 6);
  }
}

// Is this silenced device a rider whose router has gone (riderLetGo)? Not
// while a radio of its own router is a silenced fleet router by now.
// Gone too: the router of a rider silenced on a guess (d.tiedBy: through a
// router that was itself silenced only as a serial-number neighbour or a
// derived address) is heard and no longer silenced. The board lets such riders
// go at the moment their router is let go (fleetLetGoRiders, airwatch_track.h),
// but the router also comes back without that moment: not heard for gapMs (a
// radar channel) it starts a new encounter under its name, or its silenced
// entry was pushed out of a full cache. "Is its router still heard" below then
// found the fleet router a few serial numbers away, and the rider stayed
// silenced beside its own alerting router for as long as that one was heard.
// Heard and not silenced has to be the address the rider used (riderOf). If it
// is only another network of that router, the rider stays while the network
// it used still holds it. A router's extra network on a derived address stays
// silenced whatever its name (fleetTie) while the router's own address alerts
// under its name. A laptop on that extra network was "gone" at every frame, by
// the router's own address, and silenced again by its next data frame, by the
// extra network: a new encounter each time, with a beep whenever a scan of its
// own came in between.
// The network it used holds it for holdMs (the minutes a guess is held for,
// FLEET_GUESS_HOLD_MS in airwatch_track.h), counted from the later of two
// moments: that network's silenced entry was last heard, or the rider last
// sent traffic through it (riderTiedAt). It was held only while that entry
// had been heard within gapMs. Two things made that too short:
//  - the extra network is often on another radio than the router's named
//    address, on a 5 GHz radar channel that is heard in 10 s only four times
//    out of ten. Its entry was half a minute old about once a minute, and the
//    laptop was let go, alerted on its next scan and was silenced again by
//    its next data frame, time after time.
//  - the board gives a derived address an entry only for its own beacon or
//    scan answer, not for being named in a laptop's frame. With no beacon
//    heard there was no entry, and the laptop was let go at every frame as
//    before.
// So the rider's own traffic counts too, and both are given the minutes: the
// same silence, on the same guess, should not end sooner for the laptop than
// for the network it uses. It is still let go at once when the address it
// used is heard and not silenced, and by riderLetGo when the fleet router has
// gone.
template <class D>
static inline bool fleetRiderGone(const D* cache, size_t n, const D& d, uint32_t now, uint32_t gapMs,
                                  uint32_t holdMs) {
  if (!d.valid || !d.suppressed || !d.rider) return false;
  if (fleetRouterSlot(cache, n, d.mac, now, gapMs) >= 0) return false;
  if (d.tiedBy == FLEET_TIE_NEIGHBOUR || d.tiedBy == FLEET_TIE_DERIVED) {
    bool usedHolds = (now - d.riderTiedAt) < holdMs, otherNetworkBack = false;
    for (size_t i = 0; i < n; ++i) {
      const D& r = cache[i];
      if (!r.valid) continue;
      const uint32_t unheardMs = now - r.lastSeen;
      if (memcmp(r.mac, d.riderOf, 6) == 0) {
        if (r.suppressed) {
          if (unheardMs < holdMs) usedHolds = true;
        } else if (unheardMs < gapMs) {
          return true;
        }
      } else if (!r.suppressed && unheardMs < gapMs && macsSurelySameRouter(r.mac, d.riderOf)) {
        otherNetworkBack = true;
      }
    }
    if (otherNetworkBack && !usedHolds) return true;
  }
  return riderLetGo(now - d.riderTiedAt, fleetRouterSlot(cache, n, d.riderOf, now, gapMs) >= 0, gapMs);
}

// Capture filter: a join request (association 0x00 / reassociation 0x02)
// addressed to a router's extra network on a derived address (02:30:44:...
// next to the Cradlepoint 00:30:44:...). The filter looked at static prefixes
// only, which a derived address does not have, so the frame that gives such a
// router's hidden name was dropped while the same request to the router's base
// address passed. addr3 of a join request is the router's address, never a
// phone's random one.
static inline bool joinToDerivedAp(bool mgmtFrame, uint8_t subtype, const uint8_t addr3[6]) {
  return mgmtFrame && (subtype == 0x00 || subtype == 0x02) && matchDerivedApPrefix(addr3) != nullptr;
}

// Capture filter: a frame that passes only because its sender is on the watch
// list (no signature and no name evidence in it) is coalesced like a header
// frame, one in 200 ms for the same sender and receiver. Not a join request to
// a tracked router (joinToTracked): the authentication frame that comes just
// before every join goes from the same sender to the same router and has
// taken that slot a few milliseconds earlier, so the join request, the one
// frame that gives a hidden router's name, was dropped as a repeat. There is
// one join request per join, so it needs no throttle.
static inline bool watchedOnlyCoalesces(bool joinToTracked) { return !joinToTracked; }

// Capture filter: a frame with a fleet's name and nothing else is coalesced, one
// a second for the same sender. Not a join request (association 0x00 /
// reassociation 0x02): a fire department's laptop searches for its network just
// before it joins, that search took the slot, and the join, which silences a
// router that hides its name, was dropped as a repeat (it happens to a router on a
// derived address, which no static prefix lets through). One per join.
static inline bool fleetNameCoalesces(uint8_t subtype) { return subtype != 0x00 && subtype != 0x02; }
