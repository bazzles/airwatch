// Host test for the board link (airwatch_v2/airwatch_link.h), run by CI with
// AddressSanitizer + UBSan:
//   g++ -std=c++17 -O1 -fsanitize=address,undefined -o link_test tools/link_test.cpp && ./link_test
// 1. The CRC matches the bit-by-bit CRC-16/CCITT-FALSE (and its check value).
// 2. Frames come through in order through noise, fake frame starts and
//    corrupted frames: every good frame, no bad one, no memory errors.
#include <cstdio>
#include <cstdlib>
#include <vector>
#include "../airwatch_v2/airwatch_link.h"

static uint16_t crcBitwise(const uint8_t* p, size_t n, uint16_t crc = 0xFFFF) {
  while (n--) {
    crc ^= static_cast<uint16_t>(*p++) << 8;
    for (int i = 0; i < 8; ++i) crc = (crc & 0x8000) ? static_cast<uint16_t>((crc << 1) ^ 0x1021) : static_cast<uint16_t>(crc << 1);
  }
  return crc;
}

static int run(int fakeStarts) {
  srand(7 + fakeStarts);
  std::vector<uint8_t> wire;
  std::vector<std::vector<uint8_t>> sent;
  static uint8_t out[LINK_MAX_PAYLOAD + LINK_OVERHEAD];
  for (int i = 0; i < 2000; ++i) {
    const int g = rand() % 20;
    for (int k = 0; k < g; ++k) {
      if (fakeStarts && rand() % 2) {            // A5 5A + a believable header
        wire.push_back(0xA5); wire.push_back(0x5A); wire.push_back(rand() & 0xFF); wire.push_back(rand() & 0xFF);
        wire.push_back(rand() % 5); wire.push_back(0);
      } else {
        wire.push_back(rand() % 3 == 0 ? 0xA5 : rand() & 0xFF);
      }
    }
    std::vector<uint8_t> p(rand() % (i % 50 == 0 ? LINK_MAX_PAYLOAD + 1 : 300));
    for (auto& b : p) b = rand() & 0xFF;
    const size_t n = linkEncode(out, LINK_BLE_ADV, LINK_ROLE_BT, p.data(), p.size());
    if (!n) { printf("encode refused %zu bytes\n", p.size()); return 1; }
    const bool corrupt = (i % 97 == 0) && !p.empty();
    if (corrupt) out[6 + rand() % p.size()] ^= 0x10;
    wire.insert(wire.end(), out, out + n);
    if (!corrupt) sent.push_back(p);
  }
  // Every sent frame must arrive, in order. Random bytes that happen to carry a
  // valid CRC-16 (1 in 65536 per fake start) can add a stray frame: allowed,
  // a few at most, since on the real wire stray bytes only come at start-up.
  static LinkParser ps;
  size_t got = 0, next = 0;
  for (uint8_t c : wire) ps.feed(c, [&](const LinkParser& q) {
    ++got;
    if (next < sent.size() && q.len() == sent[next].size() &&
        (q.len() == 0 || memcmp(q.payload(), sent[next].data(), q.len()) == 0)) ++next;
  });
  const size_t extra = got - next;
  printf("%s: %zu frames sent, all %s in order, %zu stray\n", fakeStarts ? "fake frame starts" : "noise",
         sent.size(), next == sent.size() ? "arrived" : "NOT", extra);
  return (next == sent.size() && extra <= 3) ? 0 : 1;
}

int main() {
  srand(3);
  static uint8_t b[1300];
  for (int t = 0; t < 20000; ++t) {
    const size_t n = rand() % sizeof(b);
    for (size_t i = 0; i < n; ++i) b[i] = rand();
    const uint16_t seed = rand();
    if (crcBitwise(b, n, seed) != linkCrc16(b, n, seed)) { printf("CRC mismatch\n"); return 1; }
  }
  const uint8_t check[] = "123456789";
  if (linkCrc16(check, 9) != 0x29B1) { printf("CRC check value wrong\n"); return 1; }
  printf("CRC: table matches bit-by-bit on 20000 buffers, check value 29B1\n");
  // The Bluetooth board stands in for the main board's scan only while it hears something.
  if (!linkBtCovers(true, true, 2, 0) || !linkBtCovers(true, true, 3, LINK_BT_DEAF_MS - 1) ||
      linkBtCovers(true, true, 2, LINK_BT_DEAF_MS) ||      // listening, it says, and silent: the main board scans too
      linkBtCovers(true, true, 1, 0) ||                    // not listening
      linkBtCovers(true, false, 2, 0) || linkBtCovers(false, true, 2, 0)) {
    printf("linkBtCovers wrong\n");
    return 1;
  }
  printf("Bluetooth board: stands in only while up, listening and hearing\n");
  return run(0) | run(1);
}
