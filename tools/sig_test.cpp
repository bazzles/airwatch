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
