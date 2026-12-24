// Wi-Fi Direct device names (airwatch_v2/airwatch_p2p.h) on a PC.
//   g++ -std=c++17 -O1 -Wall -Wextra -fsanitize=address,undefined -o /tmp/p2p_test tools/p2p_test.cpp && /tmp/p2p_test
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <string>
#include <vector>
#include "../airwatch_v2/airwatch_p2p.h"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++failures; } } while (0)

// A P2P vendor element body: OUI + type, then the given attributes.
static std::vector<uint8_t> element(const std::vector<std::vector<uint8_t>>& attrs) {
  std::vector<uint8_t> v = {0x50, 0x6F, 0x9A, 0x09};
  for (const auto& a : attrs) v.insert(v.end(), a.begin(), a.end());
  return v;
}
static std::vector<uint8_t> attr(uint8_t id, const std::vector<uint8_t>& data) {
  std::vector<uint8_t> a = {id, static_cast<uint8_t>(data.size() & 0xFF), static_cast<uint8_t>(data.size() >> 8)};
  a.insert(a.end(), data.begin(), data.end());
  return a;
}
static std::vector<uint8_t> deviceInfo(const std::string& name, uint8_t secondary = 0, int nameTypeFix = 0x1011) {
  std::vector<uint8_t> d(6, 0xAA);                       // device address
  d.insert(d.end(), {0x01, 0x88});                       // config methods
  d.insert(d.end(), {0x00, 0x03, 0x00, 0x50, 0xF2, 0x04, 0x00, 0x01});   // primary type: printer
  d.push_back(secondary);
  for (uint8_t k = 0; k < secondary; ++k) d.insert(d.end(), 8, 0x11);
  d.push_back(static_cast<uint8_t>(nameTypeFix >> 8));
  d.push_back(static_cast<uint8_t>(nameTypeFix & 0xFF));
  d.push_back(static_cast<uint8_t>(name.size() >> 8));
  d.push_back(static_cast<uint8_t>(name.size() & 0xFF));
  d.insert(d.end(), name.begin(), name.end());
  return d;
}
static std::string got(const std::vector<uint8_t>& v) {
  const uint8_t* p; size_t n;
  if (!p2pDeviceName(v.data(), v.size(), p, n)) return "-";
  return std::string(reinterpret_cast<const char*>(p), n);
}

int main() {
  // the name, after other attributes and with secondary device types
  CHECK(got(element({attr(0x02, {0x25, 0x00}), attr(0x0D, deviceInfo("Brother PJ-773"))})) == "Brother PJ-773");
  CHECK(got(element({attr(0x0D, deviceInfo("GETAC-F110", 2))})) == "GETAC-F110");
  // not P2P, no Device Info, a different name type, an empty name
  {
    auto v = element({attr(0x0D, deviceInfo("X"))}); v[3] = 0x04;   // WPS's type, not P2P's
    CHECK(got(v) == "-");
  }
  CHECK(got(element({attr(0x02, {0x25, 0x00})})) == "-");
  CHECK(got(element({attr(0x0D, deviceInfo("ABC", 0, 0x1012))})) == "-");
  CHECK(got(element({attr(0x0D, deviceInfo(""))})) == "-");
  // cut short anywhere: never a name past the end, never a read past it
  {
    const auto full = element({attr(0x02, {0x25, 0x00}), attr(0x0D, deviceInfo("Toughbook 33", 1))});
    for (size_t cut = 0; cut < full.size(); ++cut) {
      std::vector<uint8_t> v(full.begin(), full.begin() + cut);
      const uint8_t* p; size_t n;
      if (p2pDeviceName(v.data(), v.size(), p, n)) CHECK(p + n <= v.data() + v.size());
    }
    CHECK(got(full) == "Toughbook 33");
  }
  // a name length larger than its attribute: refused
  {
    auto d = deviceInfo("ABCD"); d[d.size() - 5] = 0x40;            // the name's length: 0x40 + ...
    CHECK(got(element({attr(0x0D, d)})) == "-");
  }
  // random bytes after a P2P header: never a read past the end (ASan checks it)
  std::mt19937 rng(7);
  for (int k = 0; k < 200000; ++k) {
    std::vector<uint8_t> v = {0x50, 0x6F, 0x9A, 0x09};
    const size_t n = rng() % 80;
    for (size_t j = 0; j < n; ++j) v.push_back(static_cast<uint8_t>(rng()));
    const uint8_t* p; size_t len;
    if (p2pDeviceName(v.data(), v.size(), p, len)) CHECK(p >= v.data() && p + len <= v.data() + v.size() && len > 0);
  }
  CHECK(got({}) == "-");
  if (failures) { std::printf("p2p_test: %d failure(s)\n", failures); return 1; }
  std::printf("p2p_test: Wi-Fi Direct device names read; cut-off, wrong and random elements refused\n");
  return 0;
}
