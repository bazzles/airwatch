// Network settings from a beacon's elements (airwatch_v2/airwatch_netcfg.h) on a PC.
//   g++ -std=c++17 -O1 -fsanitize=address,undefined -o /tmp/netcfg_test tools/netcfg_test.cpp && /tmp/netcfg_test
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <vector>
#include "../airwatch_v2/airwatch_netcfg.h"

using Bytes = std::vector<uint8_t>;
static int bad = 0;

static Bytes operator+(Bytes a, const Bytes& b) { a.insert(a.end(), b.begin(), b.end()); return a; }
static Bytes ie(uint8_t id, const Bytes& body) { return Bytes{id, static_cast<uint8_t>(body.size())} + body; }
static Bytes ht(uint8_t ch, uint8_t info, uint8_t seg2 = 0) {
  Bytes b(22, 0); b[0] = ch; b[1] = info;
  b[2] = static_cast<uint8_t>(seg2 << 5); b[3] = static_cast<uint8_t>(seg2 >> 3);
  return ie(61, b);
}
static Bytes vht(uint8_t w, uint8_t s0, uint8_t s1) { return ie(192, {w, s0, s1, 0, 0}); }
static Bytes rsn(const Bytes& akms) {
  Bytes b{1, 0, 0, 0x0F, 0xAC, 4, 1, 0, 0, 0x0F, 0xAC, 4, static_cast<uint8_t>(akms.size()), 0};
  for (uint8_t a : akms) b = b + Bytes{0, 0x0F, 0xAC, a};
  return ie(48, b + Bytes{0, 0});
}

static void check(const char* what, const Bytes& f, bool whole, const std::string& want) {
  // an exact-size heap copy, so the sanitizer catches any read past the end
  Bytes copy(f);
  copy.shrink_to_fit();
  char out[32];
  const std::string got = netCfgText(netCfgParse(copy.data(), copy.size(), whole), out);
  if (got != want) { printf("FAIL %s: %s, wanted %s\n", what, got.c_str(), want.c_str()); ++bad; }
}

int main() {
  const Bytes name = ie(0, {'u', 'n', 'i', 't'}), hidden = ie(0, {});
  const Bytes wpa1 = ie(221, {0x00, 0x50, 0xF2, 0x01, 1, 0});
  const Bytes wmm  = ie(221, {0x00, 0x50, 0xF2, 0x02, 1, 1});

  check("Axon's settings", hidden + rsn({2}) + ht(36, 0) + wmm, true, "20/psk");
  check("... with VHT, still 20", hidden + rsn({2}) + ht(149, 0) + vht(0, 0, 0), true, "20/psk");
  check("40 above", name + rsn({2}) + ht(36, 0x05), true, "40/psk");
  check("40 below", name + rsn({2}) + ht(40, 0x07), true, "40/psk");
  check("second channel named but not in use", name + rsn({2}) + ht(36, 0x01), true, "20/psk");
  check("80", name + rsn({2, 8}) + ht(36, 0x05) + vht(1, 42, 0), true, "80/psk+sae");
  check("160", name + rsn({8}) + ht(36, 0x05) + vht(1, 42, 50), true, "160/sae");
  check("160, old way", name + rsn({8}) + ht(36, 0x05) + vht(2, 50, 0), true, "160/sae");
  check("80+80", name + rsn({1}) + ht(36, 0x05) + vht(1, 42, 155), true, "80+80/ent");
  check("160, second centre in HT Operation", name + rsn({2}) + ht(36, 0x05, 50) + vht(1, 42, 0), true, "160/psk");
  check("fast roaming PSK", name + rsn({4, 6}) + ht(6, 0), true, "20/psk");
  check("accounts", name + rsn({5, 12}) + ht(6, 0), true, "20/ent");
  check("OWE", name + rsn({18}) + ht(6, 0), true, "20/owe");
  check("first WPA only", name + wpa1 + ht(6, 0), true, "20/wpa1");
  check("WPA and WPA2", name + wpa1 + rsn({2}) + ht(6, 0), true, "20/psk");
  check("open", name + ht(6, 0) + wmm, true, "20/open");
  check("802.11g", name + rsn({2}), true, "20/psk");
  check("RSN without its AKM list", name + ie(48, {1, 0}) + ht(6, 0), true, "20/other");
  check("somebody else's AKM", name + ie(48, {1, 0, 0, 15, 0xAC, 4, 1, 0, 0, 15, 0xAC, 4, 1, 0, 0x11, 0x22, 0x33, 1}) +
        ht(6, 0), true, "20/other");
  // cut short: nothing is concluded from what is not there
  check("cut, nothing found", name, false, "");
  check("cut after the RSN", name + rsn({2}), false, "?/psk");
  check("cut after HT 40: may be 80", name + ht(36, 0x05), false, "");
  check("cut after HT 20", name + ht(36, 0), false, "20/?");
  Bytes torn = name + rsn({2}) + ht(36, 0);
  torn.resize(torn.size() - 5);
  check("the last element runs over the end", torn, true, "?/psk");
  check("empty", {}, false, "");

  // the longest text the decoder can produce fits
  char out[32];
  netCfgText(NetCfg{NET_W_80P80, NET_SEC_PSK | NET_SEC_ENT | NET_SEC_SAE | NET_SEC_OWE | NET_SEC_OTHER}, out);
  if (strcmp(out, "80+80/psk+ent+sae+owe+other")) { printf("FAIL longest: %s\n", out); ++bad; }

  // rubbish: no read past the end, always terminated text
  std::mt19937 rng(7);
  const uint8_t ids[] = {0, 48, 61, 192, 221};
  for (int i = 0; i < 200000; ++i) {
    Bytes f;
    for (int k = rng() % 5; k >= 0; --k) {
      Bytes body(rng() % 24);
      for (auto& b : body) b = static_cast<uint8_t>(rng() % 4 ? rng() % 20 : rng());
      f = f + ie(ids[rng() % 5], body);
    }
    if (rng() % 2 && !f.empty()) f.resize(rng() % f.size());
    f.shrink_to_fit();
    netCfgText(netCfgParse(f.data(), f.size(), rng() % 2), out);
    if (strlen(out) >= sizeof(out)) { ++bad; break; }
  }
  if (bad) printf("%d check(s) failed\n", bad);
  else printf("netcfg_test: all checks passed\n");
  return bad ? 1 : 0;
}
