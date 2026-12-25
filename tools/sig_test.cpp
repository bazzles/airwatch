// Address, WPS and Bluetooth-name signatures on a PC: the board's own matchers
// (airwatch_v2/airwatch_sigs.h) against tools/sig_cases.txt, plus checks over
// the whole tables and a false-positive rate for random addresses.
//   g++ -std=c++17 -O1 -Wall -Wextra -fsanitize=address,undefined -o /tmp/sig_test tools/sig_test.cpp && /tmp/sig_test
#include <cctype>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <random>
#include <sstream>
#include <string>
#include "../airwatch_v2/airwatch_sigs.h"

static int failures = 0;

static const char* tierName(TargetCategory c) {
  return c == CAT_HIGH_CONF ? "HIGH" : c == CAT_LOW_CONF ? "LOW" : "MINOR";
}

static bool parseMac(const std::string& s, uint8_t mac[6]) {
  unsigned v[6];
  if (std::sscanf(s.c_str(), "%x:%x:%x:%x:%x:%x", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5]) != 6) return false;
  for (int i = 0; i < 6; ++i) {
    if (v[i] > 255) return false;
    mac[i] = static_cast<uint8_t>(v[i]);
  }
  return true;
}

static std::string upper(std::string s) {
  for (char& c : s) c = static_cast<char>(toupper(static_cast<unsigned char>(c)));
  return s;
}

static std::string result(const char* label, TargetCategory cat) {
  return label ? std::string(label) + " " + tierName(cat) : "-";
}

static void fail(int line, const std::string& what, const std::string& want, const std::string& got) {
  std::printf("FAIL line %d: %s: want \"%s\", got \"%s\"\n", line, what.c_str(), want.c_str(), got.c_str());
  ++failures;
}

// "text" -> the quoted text; the rest after it in rest
static bool quoted(const std::string& s, std::string& text, std::string& rest) {
  const size_t a = s.find('"'), b = s.find('"', a + 1);
  if (a == std::string::npos || b == std::string::npos) return false;
  text = s.substr(a + 1, b - a - 1);
  rest = s.substr(b + 1);
  return true;
}

static std::string trim(std::string s) {
  while (!s.empty() && isspace(static_cast<unsigned char>(s.back()))) s.pop_back();
  size_t i = 0;
  while (i < s.size() && isspace(static_cast<unsigned char>(s[i]))) ++i;
  return s.substr(i);
}

int main(int argc, char** argv) {
  buildPrefixFirstOctetMap();
  const char* path = argc > 1 ? argv[1] : "tools/sig_cases.txt";
  std::ifstream in(path);
  if (!in) { std::printf("cannot read %s\n", path); return 2; }
  std::string line;
  int n = 0, cases = 0;
  while (std::getline(in, line)) {
    ++n;
    line = trim(line);
    if (line.empty() || line[0] == '#') continue;
    const size_t arrow = line.find("->");
    if (arrow == std::string::npos) { fail(n, line, "a -> b", "no arrow"); continue; }
    const std::string want = trim(line.substr(arrow + 2));
    std::istringstream ls(line.substr(0, arrow));
    std::string kind;
    ls >> kind;
    ++cases;
    if (kind == "mac" || kind == "derived") {
      std::string a;
      ls >> a;
      uint8_t mac[6];
      if (!parseMac(a, mac)) { fail(n, line, "an address", a); continue; }
      const MacPrefixTarget* t = kind == "mac" ? matchEligiblePrefixMac(mac) : matchDerivedApPrefix(mac);
      const std::string got = t ? result(t->label, t->category) : "-";
      if (got != want) fail(n, kind + " " + a, want, got);
    } else if (kind == "wps" || kind == "ble") {
      std::string text, rest;
      if (!quoted(line.substr(0, arrow), text, rest)) { fail(n, line, "a quoted text", "none"); continue; }
      const std::string up = upper(text);
      std::string got = "-";
      if (kind == "wps") {
        const WPSTarget* t = matchWPS(up.c_str());
        if (t) got = result(t->label, t->category);
      } else {
        const uint8_t mask = matchBleNameMask(up.c_str());
        const BleNameTarget* best = nullptr;                    // the strongest, first among equals (bleConsider)
        for (size_t i = 0; i < NUM_BLE_NAME_TARGETS; ++i)
          if ((mask & (1U << i)) && (!best || bleNameTargets[i].category < best->category)) best = &bleNameTargets[i];
        if (best) got = result(best->label, best->category);
      }
      if (got != want) fail(n, kind + " \"" + text + "\"", want, got);
    } else if (kind == "modem") {               // modem "MODEL" "NAME" -> yes|no (wpsConsumerModem)
      std::string model, name, rest, rest2;
      if (!quoted(line.substr(0, arrow), model, rest) || !quoted(rest, name, rest2)) {
        fail(n, line, "two quoted texts", "none");
        continue;
      }
      const std::string got = wpsConsumerModem(upper(model).c_str(), upper(name).c_str()) ? "yes" : "no";
      if (got != want) fail(n, "modem \"" + model + "\" \"" + name + "\"", want, got);
    } else if (kind == "siblings") {
      std::string a, b;
      ls >> a >> b;
      uint8_t ma[6], mb[6];
      if (!parseMac(a, ma) || !parseMac(b, mb)) { fail(n, line, "two addresses", a + " " + b); continue; }
      const bool ab = macsAreSiblings(ma, mb), ba = macsAreSiblings(mb, ma);
      if (ab != ba) fail(n, "siblings " + a + " " + b, "the same both ways", "not symmetric");
      const std::string got = ab ? "yes" : "no";
      if (got != want) fail(n, "siblings " + a + " " + b, want, got);
    } else {
      fail(n, line, "mac / derived / wps / ble / siblings", kind);
    }
  }

  // The whole prefix table: every entry is found from an address in it (the
  // longest prefix wins), and none is a group address or a bad length.
  for (size_t i = 0; i < NUM_PREFIX_TARGETS; ++i) {
    const MacPrefixTarget& t = prefixTargets[i];
    if (t.prefixBits != 24 && t.prefixBits != 28 && t.prefixBits != 36) {
      fail(0, std::string("prefix table: ") + t.label, "24, 28 or 36 bits", std::to_string(t.prefixBits));
      continue;
    }
    const uint64_t mac48 = t.prefix << (48 - t.prefixBits);
    uint8_t mac[6];
    for (int b = 0; b < 6; ++b) mac[b] = static_cast<uint8_t>(mac48 >> (40 - 8 * b));
    size_t idx = 0;
    const MacPrefixTarget* got = matchEligiblePrefixMac(mac, &idx);
    if (!got || got->prefixBits < t.prefixBits || (got->prefixBits == t.prefixBits && idx != i))
      fail(0, std::string("prefix table: ") + t.label, "itself", got ? got->label : "-");
    for (size_t j = i + 1; j < NUM_PREFIX_TARGETS; ++j)
      if (prefixTargets[j].prefix == t.prefix && prefixTargets[j].prefixBits == t.prefixBits)
        fail(0, std::string("prefix table: ") + t.label, "listed once", "listed twice");
  }

  // What rides on a silenced fleet router (airwatch_sigs.h). A data frame or
  // a join request ties both ends; any other management frame only a sender
  // that is the fleet router itself.
  {
    // a probe response from a school's access point to a patrol car's laptop:
    // the access point (the sender) stays silenced, the laptop is left alone
    if (!fleetFrameSilencesSender(false, true)) fail(0, "fleet router's own management frame", "sender silenced", "not");
    if (fleetFrameSilencesOthers(false)) fail(0, "probe response to a scanning device", "left alone", "silenced");
    // a probe response from a patrol car's router to a scanning fire engine's router
    if (fleetFrameSilencesSender(false, false))
      fail(0, "management frame sent to a fleet router", "sender left alone", "silenced");
    // traffic through the fire engine's router, either way, and a join to it: both ends
    if (!fleetFrameSilencesSender(true, false) || !fleetFrameSilencesSender(true, true) ||
        !fleetFrameSilencesOthers(true))
      fail(0, "traffic through a fleet router", "both ends silenced", "not");
    // a rider is let go half a minute after its last traffic, once the router has gone too
    constexpr uint32_t GAP = 30000;
    if (riderLetGo(GAP - 1, false, GAP)) fail(0, "rider tied 29.999 s ago", "still silenced", "let go");
    if (!riderLetGo(GAP, false, GAP)) fail(0, "rider tied 30 s ago, router gone", "let go", "still silenced");
    // a fire engine's laptop that is idle while the engine's router is still heard stays silenced
    if (riderLetGo(20 * GAP, true, GAP)) fail(0, "idle rider, its router still heard", "still silenced", "let go");
    std::printf("fleet riders: a scan answer ties nobody, traffic ties both ends, a rider is let go with its router\n");
  }

  // The same rules over a device cache (fleetFrameRule, fleetMarkSilenced,
  // fleetRiderGone), driven the way the board drives them: a frame that is not
  // police by anything in it, then a look at who is silenced.
  {
    struct Dev {
      bool     valid, suppressed, rider;
      uint32_t riderTiedAt, lastSeen;
      uint8_t  riderOf[6], mac[6], tier, tiedBy;
      char     ssid[33];                     // what it broadcast in a beacon or scan answer ("" for nothing)
      int      beeps;
    };
    constexpr uint32_t GAP = 30000, S = 1000;
    constexpr uint8_t  MAYBE = 2, POLICE = 3;
    constexpr size_t   N = 8;
    Dev cache[N];
    const auto clear = [&] { memset(cache, 0, sizeof(cache)); };
    // (resolveDevice: a new encounter after the gap, or for a rider let go)
    const auto slot = [&](const uint8_t* mac, uint32_t now) -> Dev& {
      Dev* d = nullptr;
      for (Dev& c : cache)
        if (c.valid && memcmp(c.mac, mac, 6) == 0) d = &c;
      const bool known = d != nullptr;
      for (Dev& c : cache)
        if (!d && !c.valid) d = &c;
      if (!known || (now - d->lastSeen) >= GAP || fleetRiderGone(cache, N, *d, now, GAP, 6 * GAP)) {
        const int beeps = known ? d->beeps : 0;
        memset(d, 0, sizeof(*d));
        d->valid = true;
        d->beeps = beeps;
        memcpy(d->mac, mac, 6);
      }
      return *d;
    };
    // (suppressDevice)
    const auto silence = [&](const uint8_t* mac, bool fleetName, const uint8_t* a2, const uint8_t* a1,
                             const uint8_t* a3, uint32_t now) {
      Dev& d = slot(mac, now);
      d.lastSeen = now;
      fleetMarkSilenced(cache, N, d, fleetName, a2, a1, a3, now, GAP, POLICE);
      if (d.suppressed || d.tier >= POLICE) return;
      d.suppressed = true;
      d.tier       = 0;
      for (Dev& o : cache)
        if (&o != &d && o.valid && !o.suppressed && o.tier < POLICE && (now - o.lastSeen) < GAP &&
            macsAreSiblings(o.mac, d.mac) && (!d.rider || fleetRiderTakesAlong(d, o))) {
          o.suppressed = true;
          o.tier       = 0;
        }
    };
    // (noteSighting: a silenced device's MAYBE evidence is ignored)
    const auto sight = [&](const uint8_t* mac, uint32_t now) {
      Dev& d = slot(mac, now);
      d.lastSeen = now;
      if (d.suppressed) return;
      if (d.tier < MAYBE) ++d.beeps;
      d.tier = MAYBE;
    };
    // a frame from a2 to a1 through a3; sig2 / sig1: that address has a MAYBE signature
    const auto frame = [&](const uint8_t* a2, const uint8_t* a1, const uint8_t* a3, bool tie, bool sig2, bool sig1,
                           uint32_t now) {
      // (no router here is only a serial-number neighbour of another: a sender
      // that is a silenced fleet router, or a radio of one, is surely tied to it)
      const FleetTie senderTie = fleetRouterSlot(cache, N, a2, now, GAP) >= 0 ? FLEET_TIE_SURE : FLEET_TIE_NONE;
      const FleetFrame rides = fleetFrameRule(cache, N, a2, a1, a3, tie, senderTie, now, GAP);
      if (rides != FLEET_FRAME_NONE) {
        if (sig2) silence(a2, false, a2, a1, a3, now);
        if (rides == FLEET_FRAME_ALL && sig1) silence(a1, false, a2, a1, a3, now);
        return;
      }
      if (sig2) sight(a2, now);
      if (sig1) sight(a1, now);
    };
    // a beacon with a fleet's name
    const auto fleetBeacon = [&](const uint8_t* ap, uint32_t now) { silence(ap, true, ap, nullptr, ap, now); };
    const auto silenced = [&](const uint8_t* mac) {
      for (const Dev& c : cache)
        if (c.valid && memcmp(c.mac, mac, 6) == 0) return c.suppressed;
      return false;
    };
    const auto beeps = [&](const uint8_t* mac) {
      for (const Dev& c : cache)
        if (c.valid && memcmp(c.mac, mac, 6) == 0) return c.beeps;
      return 0;
    };

    const uint8_t school[6]  = {0x24, 0xA4, 0x3C, 0x00, 0x00, 0x50};   // a school's access point (fleet name, no signature)
    const uint8_t engine[6]  = {0x24, 0xA4, 0x3C, 0x12, 0x34, 0x50};   // a fire engine's access point (the same)
    const uint8_t router[6]  = {0x00, 0x30, 0x44, 0xCC, 0xDD, 0x10};   // a patrol car's router
    const uint8_t client[6]  = {0x00, 0x30, 0x44, 0xCC, 0xDD, 0x11};   // ... its radio that uses other networks
    const uint8_t laptop[6]  = {0x00, 0x19, 0x87, 0x10, 0x20, 0x30};   // a laptop with a MAYBE signature

    // A patrol car passes a school. The school's access point answers the
    // laptop's scan; the laptop and the car's router talk all the time. Nobody
    // in the car is silenced. (Before: the answer silenced the laptop, the
    // laptop its router, and each kept the other silenced.)
    clear();
    for (uint32_t t = 0; t < 120 * S; t += S) {
      if (t < 15 * S) {
        fleetBeacon(school, t);
        frame(school, laptop, school, false, false, true, t);      // probe response to the laptop
      }
      frame(laptop, router, router, true, true, true, t);
      frame(router, laptop, router, true, true, true, t);
      if (silenced(laptop) || silenced(router)) {
        fail(0, "patrol car in earshot of a school, second " + std::to_string(t / S), "nobody silenced",
             silenced(laptop) ? "laptop silenced" : "router silenced");
        break;
      }
    }
    if (!silenced(school)) fail(0, "the school's access point", "silenced", "not");

    // A fire engine's access point hides its name and has no signature. A
    // laptop joins it under the fleet's name and the two talk for ten minutes:
    // the laptop stays silenced throughout, and never beeps. (The rider's own
    // traffic keeps the router heard.)
    clear();
    silence(engine, true, laptop, engine, engine, 0);             // the join request: the router ...
    silence(laptop, false, laptop, engine, engine, 0);            // ... and the laptop that sent it
    bool held = true;
    for (uint32_t t = S; t <= 600 * S && held; t += S) {
      frame(laptop, engine, engine, true, true, false, t);
      frame(engine, laptop, engine, true, false, true, t);
      held = silenced(laptop);
      if (!held) fail(0, "fire engine's laptop, second " + std::to_string(t / S), "still silenced", "let go");
    }
    if (beeps(laptop) != 0) fail(0, "fire engine's laptop, ten minutes of traffic", "0 beeps", std::to_string(beeps(laptop)));
    // ... a minute without traffic (only scans of its own, which tie nobody)
    // while the engine's fleet name is still heard: silenced
    for (uint32_t t = 601 * S; t <= 660 * S; t += S) {
      fleetBeacon(engine, t);
      sight(laptop, t);
    }
    if (!silenced(laptop) || beeps(laptop) != 0) fail(0, "idle rider, its router still heard", "still silenced", "let go");
    // ... and with the engine gone for half a minute, the laptop is on its own
    for (uint32_t t = 661 * S; t < 660 * S + GAP; t += S) sight(laptop, t);
    if (!silenced(laptop)) fail(0, "rider, its router gone 29 s", "still silenced", "let go");
    sight(laptop, 660 * S + GAP);
    if (silenced(laptop) || beeps(laptop) != 1) fail(0, "rider, its router gone 30 s", "let go, 1 beep", "not");

    // A patrol car's router uses a school's network through its client radio
    // for 15 s. That radio rides on the school, and the router's other radio
    // goes quiet with it, as a rider too: it does not silence the laptop, and
    // both are let go when the school has gone. (Before: the other radio
    // counted as a fleet router and nothing let the car go.)
    clear();
    sight(router, 0);
    strcpy(slot(router, 0).ssid, "........");   // heard as an access point (its name hidden): a router, nobody's laptop
    sight(laptop, 0);
    for (uint32_t t = S; t <= 700 * S; t += S) {
      if (t <= 15 * S) {
        fleetBeacon(school, t);
        frame(client, school, school, true, true, false, t);
      } else {
        sight(client, t);
      }
      frame(laptop, router, router, true, true, true, t);
      frame(router, laptop, router, true, true, true, t);
      if (silenced(laptop)) {
        fail(0, "laptop of a car whose router uses a school network, second " + std::to_string(t / S), "not silenced",
             "silenced");
        break;
      }
      if (t == 15 * S && !(silenced(client) && silenced(router)))
        fail(0, "router using a school network", "both radios silenced", "not");
      if (t == 50 * S && (silenced(client) || silenced(router)))
        fail(0, "router 35 s after it left the school network", "both radios let go", "still silenced");
    }
    if (silenced(router) || silenced(client)) fail(0, "router 10 min after the school", "alerting", "silenced");

    // A fleet router's own other radio is a router, not a rider: silenced with
    // it, it still silences what uses it.
    clear();
    const uint8_t engine2[6] = {0x26, 0xA4, 0x3C, 0x12, 0x34, 0x50};   // the engine's second network
    sight(engine2, 0);
    fleetBeacon(engine, S);
    frame(laptop, engine2, engine2, true, true, false, 2 * S);
    if (!silenced(engine2) || !silenced(laptop)) fail(0, "traffic through a fleet router's other radio", "silenced", "not");
    // A radio silenced as a rider whose own router then gives a fleet's name
    // is not let go while that router is heard.
    clear();
    for (uint32_t t = 0; t <= 5 * S; t += S) {
      fleetBeacon(school, t);
      frame(engine2, school, school, true, true, false, t);
    }
    for (uint32_t t = 6 * S; t <= 60 * S; t += S) {
      fleetBeacon(engine, t);
      sight(engine2, t);
    }
    if (!silenced(engine2) || beeps(engine2) != 0)
      fail(0, "rider whose own router is a fleet's by now", "still silenced", "let go");

    // A patrol car's router four serial numbers from a fire engine's, bought
    // in one order. Whether it counts as the fleet's router is its own tie
    // (senderTie: fleetTie over the cache, tools/track_test.cpp runs the whole
    // of it), not its address being a small step away.
    clear();
    const uint8_t fire[6]   = {0x00, 0x30, 0x44, 0x00, 0x00, 0x10};   // the fire engine's router, its fleet name heard
    const uint8_t patrol[6] = {0x00, 0x30, 0x44, 0x00, 0x00, 0x14};   // the patrol car's
    const uint8_t bcast[6]  = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
    fleetBeacon(fire, 0);
    // it has given its own name (no tie) and answers the scanning fire engine: nobody is silenced
    if (fleetFrameRule(cache, N, patrol, fire, patrol, false, FLEET_TIE_NONE, S, GAP) != FLEET_FRAME_NONE)
      fail(0, "named neighbour's scan answer to the fleet router", "silences nobody", "silences its sender");
    // ... nor by its own beacon
    if (fleetFrameRule(cache, N, patrol, bcast, patrol, false, FLEET_TIE_NONE, S, GAP) != FLEET_FRAME_NONE)
      fail(0, "named neighbour's own beacon", "silences nobody", "silences its sender");
    // nameless so far (tied as a neighbour): its own management frame silences it, the caller says as what
    if (fleetFrameRule(cache, N, patrol, laptop, patrol, false, FLEET_TIE_NEIGHBOUR, S, GAP) != FLEET_FRAME_SENDER)
      fail(0, "nameless neighbour's management frame", "silences its sender", "not");
    // the fire engine's router itself: its beacon and its scan answers keep it silenced
    if (fleetFrameRule(cache, N, fire, bcast, fire, false, FLEET_TIE_SURE, S, GAP) != FLEET_FRAME_SENDER ||
        fleetFrameRule(cache, N, fire, patrol, fire, false, FLEET_TIE_SURE, S, GAP) != FLEET_FRAME_SENDER)
      fail(0, "the fleet router's own beacon and scan answer", "silences its sender", "not");
    // traffic from the named neighbour to the fleet's own router is the fleet's, whoever sends it
    if (fleetFrameRule(cache, N, patrol, fire, fire, true, FLEET_TIE_NONE, S, GAP) != FLEET_FRAME_ALL)
      fail(0, "named neighbour's data frame to the fleet router", "silences both ends", "not");
    // ... what it sends to its own laptop is not
    if (fleetFrameRule(cache, N, patrol, laptop, patrol, true, FLEET_TIE_NONE, S, GAP) != FLEET_FRAME_NONE)
      fail(0, "named neighbour's data frame to its own laptop", "silences nobody", "silences both ends");
    std::printf("fleet riders over the cache: scan answer, hidden fire engine, router on a school network, other radio, "
                "a neighbour by serial number\n");
  }

  // Capture filter: a join request to a router's extra network on a derived
  // address passes (its hidden name comes from it); other frames and other
  // addresses are not let through by this rule.
  {
    const uint8_t extra[6]  = {0x02, 0x30, 0x44, 0x12, 0x34, 0x50};   // next to a Cradlepoint 00:30:44:...
    const uint8_t base[6]   = {0x00, 0x30, 0x44, 0x12, 0x34, 0x50};   // (passes by its static prefix, not this rule)
    const uint8_t phone[6]  = {0x02, 0x11, 0x22, 0x33, 0x44, 0x55};   // some other network on a random address
    const uint8_t group[6]  = {0x03, 0x30, 0x44, 0x12, 0x34, 0x50};
    if (!joinToDerivedAp(true, 0x00, extra) || !joinToDerivedAp(true, 0x02, extra))
      fail(0, "join / rejoin to 02:30:44:12:34:50", "passes", "dropped");
    if (joinToDerivedAp(true, 0x04, extra) || joinToDerivedAp(true, 0x08, extra) || joinToDerivedAp(false, 0x00, extra))
      fail(0, "other frames to 02:30:44:12:34:50", "not by this rule", "passes");
    if (joinToDerivedAp(true, 0x00, base) || joinToDerivedAp(true, 0x00, phone) || joinToDerivedAp(true, 0x00, group))
      fail(0, "join to an address that is no router's extra network", "not by this rule", "passes");
    // ... and is not coalesced away behind the authentication frame that comes
    // just before it. A watched sender's frames are coalesced by sender,
    // receiver and network, one in 200 ms: both frames have the same three.
    {
      const uint8_t watchedLaptop[6] = {0x00, 0x0B, 0xA5, 0x00, 0x00, 0x21};   // alerting on its name: on the watch list
      struct Stamp { uint8_t key[18]; uint32_t at; bool used; } last{};
      constexpr uint32_t WINDOW = 200;                                         // HDR_COALESCE_MS
      const auto throttlePass = [&](const uint8_t* a2, const uint8_t* a1, const uint8_t* a3, uint32_t now) {
        uint8_t key[18];
        memcpy(key, a2, 6); memcpy(key + 6, a1, 6); memcpy(key + 12, a3, 6);
        if (last.used && memcmp(last.key, key, 18) == 0 && (now - last.at) < WINDOW) return false;
        memcpy(last.key, key, 18);
        last.at   = now;
        last.used = true;
        return true;
      };
      // the watched-only branch of the capture filter for a frame from the laptop to the router
      const auto queued = [&](uint8_t subtype, uint32_t now) {
        const bool join = joinToDerivedAp(true, subtype, extra);
        return !watchedOnlyCoalesces(join) || throttlePass(watchedLaptop, extra, extra, now);
      };
      if (!queued(0x0B, 100000)) fail(0, "authentication frame from a watched sender", "queued", "dropped");
      if (!queued(0x00, 100004)) fail(0, "join request 4 ms after the authentication frame", "queued", "coalesced away");
      if (!queued(0x02, 100008)) fail(0, "rejoin request 8 ms after it", "queued", "coalesced away");
      if (queued(0x0B, 100050)) fail(0, "a second authentication frame within 200 ms", "coalesced", "queued");
      if (!queued(0x0B, 100300)) fail(0, "... and after 200 ms", "queued", "dropped");
    }
    std::printf("capture filter: a join request to a router's extra network passes, nothing else by this rule\n");
  }

  // Capture filter: frames with a fleet's name and nothing else are coalesced,
  // one a second for the same sender. Not a join request: a fire department's
  // laptop searches for its network, broadcast, and joins a hidden router on a
  // derived address 40 ms later.
  {
    struct Stamp { uint32_t at = 0; bool used = false; } last;               // one sender's fleet-name slot
    constexpr uint32_t WINDOW = 1000;                                        // FLEET_COALESCE_MS
    const auto throttlePass = [&](uint32_t now) {
      if (last.used && (now - last.at) < WINDOW) return false;
      last.at   = now;
      last.used = true;
      return true;
    };
    // the fleet-only branch of the capture filter
    const auto queued = [&](uint8_t subtype, uint32_t now) {
      if (!fleetNameFrameWanted(subtype, "HENRICOFIRE")) return false;
      return !fleetNameCoalesces(subtype) || throttlePass(now);
    };
    if (!queued(0x04, 100000)) fail(0, "search for a fire department's network", "queued", "dropped");
    if (!queued(0x00, 100040)) fail(0, "join request 40 ms after the search", "queued", "coalesced away");
    if (!queued(0x02, 100080)) fail(0, "rejoin request 80 ms after it", "queued", "coalesced away");
    if (queued(0x08, 100500)) fail(0, "a beacon within a second of the search", "coalesced", "queued");
    if (queued(0x05, 100600)) fail(0, "a scan answer within that second", "coalesced", "queued");
    if (queued(0x04, 100700)) fail(0, "a second search within that second", "coalesced", "queued");
    if (!queued(0x08, 101100)) fail(0, "... and after a second", "queued", "dropped");
    std::printf("capture filter: a join request is not coalesced behind a fleet-name search\n");
  }

  // Random locally administered addresses (phones' private addresses, most
  // virtual networks): how often a derived-BSSID match fires. It must stay
  // rare - before match-1's fix the Cradlepoint rule alone matched ~1 in 3,100.
  std::mt19937_64 rng(12345);
  const int N = 2000000;
  int hits = 0;
  for (int i = 0; i < N; ++i) {
    const uint64_t r = rng();
    uint8_t mac[6];
    for (int b = 0; b < 6; ++b) mac[b] = static_cast<uint8_t>(r >> (8 * b));
    mac[0] = static_cast<uint8_t>((mac[0] & ~0x01) | 0x02);     // unicast, locally administered
    if (matchDerivedApPrefix(mac)) ++hits;
  }
  const double rate = static_cast<double>(hits) / N;
  std::printf("random private addresses taken for a router's extra network: %d in %d (1 in %.0f)\n",
              hits, N, hits ? 1.0 / rate : 0.0);
  if (rate > 1.0 / 20000) fail(0, "derived-BSSID false positives", "fewer than 1 in 20,000", std::to_string(rate));

  std::printf("%d cases, %zu prefixes, %zu WPS, %zu Bluetooth names: %s\n", cases, NUM_PREFIX_TARGETS,
              NUM_WPS_TARGETS, NUM_BLE_NAME_TARGETS, failures ? "FAILED" : "all as expected");
  return failures ? 1 : 0;
}
