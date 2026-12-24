// Wi-Fi Direct (P2P) device name from a vendor element, for the matchers and
// the logs. Plain C++ (no Arduino): tools/p2p_test.cpp runs it on a PC.
//
// Wi-Fi Direct devices (printers, laptops, phones, some cameras) announce
// themselves in a vendor element (tag 221) with the Wi-Fi Alliance's OUI
// 50:6F:9A and type 0x09. Inside it, attributes: id (1 byte), length (2 bytes,
// little-endian), data. The P2P Device Info attribute (0x0D) holds the
// device's address (6), config methods (2), primary device type (8), the
// number of secondary types (1) and those types (8 each), then its name as a
// WPS-style field: type 0x1011 (2 bytes, big-endian), length (2, big-endian),
// the name. A device can show this name with no WPS element at all.
//
// One element at a time: a P2P element split across two (rare, for long
// attribute lists) gives no name rather than a wrong one.
#pragma once
#include <cstddef>
#include <cstdint>

constexpr uint8_t P2P_OUI0 = 0x50, P2P_OUI1 = 0x6F, P2P_OUI2 = 0x9A, P2P_TYPE = 0x09;

// v = the vendor element's body (after its tag and length: OUI first), n = its
// length. True with name / nameLen set (not NUL-terminated) when it holds a
// device name; every read is bounded by n.
inline bool p2pDeviceName(const uint8_t* v, size_t n, const uint8_t*& name, size_t& nameLen) {
  name = nullptr;
  nameLen = 0;
  if (!v || n < 4 || v[0] != P2P_OUI0 || v[1] != P2P_OUI1 || v[2] != P2P_OUI2 || v[3] != P2P_TYPE) return false;
  size_t i = 4;
  while (i + 3 <= n) {
    const uint8_t id = v[i];
    const size_t len = static_cast<size_t>(v[i + 1]) | (static_cast<size_t>(v[i + 2]) << 8);
    const size_t body = i + 3;
    if (len > n - body) return false;              // runs past the element: not trusted
    if (id == 0x0D) {
      // address 6, config methods 2, primary type 8, count 1
      if (len < 17) return false;
      const size_t secondary = static_cast<size_t>(v[body + 16]) * 8;
      size_t f = 17 + secondary;                   // the name field, within this attribute
      if (f + 4 > len) return false;
      const uint16_t type = static_cast<uint16_t>((v[body + f] << 8) | v[body + f + 1]);
      const size_t flen = (static_cast<size_t>(v[body + f + 2]) << 8) | v[body + f + 3];
      if (type != 0x1011 || flen == 0 || flen > len - f - 4) return false;
      name = v + body + f + 4;
      nameLen = flen;
      return true;
    }
    i = body + len;
  }
  return false;
}
