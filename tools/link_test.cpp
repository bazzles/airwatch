// Host test for the board link (airwatch_v2/airwatch_link.h), run by CI with
// AddressSanitizer + UBSan:
//   g++ -std=c++17 -O1 -fsanitize=address,undefined -o link_test tools/link_test.cpp && ./link_test
// 1. The CRC matches the bit-by-bit CRC-16/CCITT-FALSE (and its check value).
// 2. Frames come through in order through noise, fake frame starts and
//    corrupted frames: every good frame, no bad one, no memory errors.
// 3. A frame cut off on the wire: idle() gives up on it, so the frames after
//    it arrive at once, and a whole frame that was held back is not lost.
// 4. An update's answers: a late or impossible one is not taken for the answer
//    waited for.
// 5. A build sent to a helper is on trial: one that crashes at every start and
//    is put back is marked failed, one that stays up is kept.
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

// A frame cut off, then nothing: what follows must not wait for 1,200 more bytes.
static int cutOff() {
  static uint8_t big[LINK_MAX_PAYLOAD + LINK_OVERHEAD], small[64], inner[64];
  static uint8_t data[LINK_UPD_CHUNK];
  for (size_t i = 0; i < sizeof(data); ++i) data[i] = static_cast<uint8_t>(i * 7);
  LinkUpdData h{4096};
  const size_t nBig = linkEncode(big, LINK_UPD_DATA, LINK_ROLE_BT, &h, sizeof(h), data, sizeof(data));
  LinkConfig c{};
  c.flags = LINK_CFG_FAST;
  const size_t nSmall = linkEncode(small, LINK_CONFIG, LINK_ROLE_ALL, &c, sizeof(c));
  static LinkParser ps;
  int configs = 0, others = 0;
  auto on = [&](const LinkParser& q) {
    if (q.type() == LINK_CONFIG && q.len() == sizeof(LinkConfig) && q.payload()[0] == LINK_CFG_FAST) ++configs;
    else ++others;
  };
  // 1. the first 300 bytes of a piece, then settings frames
  for (size_t i = 0; i < 300; ++i) ps.feed(big[i], on);
  if (!ps.midFrame()) { printf("cut off: not waiting in the middle of a frame\n"); return 1; }
  for (size_t i = 0; i < nSmall; ++i) ps.feed(small[i], on);
  if (configs != 0) { printf("cut off: the test no longer shows the wait\n"); return 1; }   // held back, as before
  const uint32_t badBefore = ps.badFrames;
  ps.idle(on);
  if (configs != 1 || others != 0 || ps.midFrame() || ps.badFrames == badBefore) {
    printf("cut off: after idle() %d settings frames (1 expected), %d others\n", configs, others);
    return 1;
  }
  for (size_t i = 0; i < nSmall; ++i) ps.feed(small[i], on);        // and the next one arrives at once
  if (configs != 2) { printf("cut off: the frame after idle() did not arrive\n"); return 1; }
  ps.idle(on);                                                       // between frames: nothing to do
  if (configs != 2 || others != 0) { printf("idle() between frames did something\n"); return 1; }
  // 2. a false start inside a false start, each hiding the real frame behind it
  const uint8_t fake[] = {0xA5, 0x5A, 0x33, 0x01, 0xB0, 0x04};      // "1,200 bytes follow"
  for (uint8_t b : fake) ps.feed(b, on);
  for (uint8_t b : fake) ps.feed(b, on);
  const size_t nInner = linkEncode(inner, LINK_CONFIG, LINK_ROLE_ALL, &c, sizeof(c));
  for (size_t i = 0; i < nInner; ++i) ps.feed(inner[i], on);
  ps.feed(0xA5, on);                                                 // and a lone start byte at the end
  ps.idle(on);
  if (configs != 3 || others != 0 || ps.midFrame()) { printf("cut off: a frame behind two false starts was lost\n"); return 1; }
  // 3. cut off at every length, random contents after: never a memory error, always back to "between frames"
  srand(11);
  for (size_t cut = 1; cut < nBig; cut += 37) {
    for (size_t i = 0; i < cut; ++i) ps.feed(big[i], on);
    const int g = rand() % 40;
    for (int k = 0; k < g; ++k) ps.feed(rand() % 4 == 0 ? 0xA5 : rand() % 4 == 1 ? 0x5A : rand() & 0xFF, on);
    ps.idle(on);
    if (ps.midFrame()) { printf("cut off at %zu: still in the middle of a frame\n", cut); return 1; }
    const int before = configs;
    for (size_t i = 0; i < nSmall; ++i) ps.feed(small[i], on);
    if (configs != before + 1) { printf("cut off at %zu: the next frame did not arrive\n", cut); return 1; }
  }
  // 4. the whole piece still arrives when nothing is cut
  for (size_t i = 0; i < nBig; ++i) ps.feed(big[i], on);
  if (others != 1) { printf("a whole piece did not arrive\n"); return 1; }
  printf("cut-off frames: given up after a pause, what follows arrives at once, nothing behind them lost\n");
  return 0;
}

static int answers() {
  const uint32_t size = 5000;
  auto r = [](uint8_t code, uint32_t off) { return LinkUpdReply{code, off}; };
  const bool ok =
      // after BEGIN: ready is at 0; a late "got up to 2048" from an earlier try is not it
      linkBeginSays(r(LINK_UPD_OK, 0)) == LINK_SAYS_GO && linkBeginSays(r(LINK_UPD_OK, 2048)) == LINK_SAYS_WAIT &&
      linkBeginSays(r(LINK_UPD_ERR, 0)) == LINK_SAYS_STOP && linkBeginSays(r(LINK_UPD_DONE, 0)) == LINK_SAYS_STOP &&
      // after the piece 1024..2047: taken (2048), not taken (1024), back to an earlier one (0)
      linkDataSays(r(LINK_UPD_OK, 2048), 1024, 1024) == LINK_SAYS_GO &&
      linkDataSays(r(LINK_UPD_OK, 1024), 1024, 1024) == LINK_SAYS_GO &&
      linkDataSays(r(LINK_UPD_OK, 0), 1024, 1024) == LINK_SAYS_GO &&
      // more than it was ever sent: not believed (it used to move the sender forward)
      linkDataSays(r(LINK_UPD_OK, 2049), 1024, 1024) == LINK_SAYS_WAIT &&
      linkDataSays(r(LINK_UPD_OK, size), 1024, 1024) == LINK_SAYS_WAIT &&
      linkDataSays(r(LINK_UPD_OK, 0xFFFFFFFFu), 1024, 1024) == LINK_SAYS_WAIT &&
      linkDataSays(r(LINK_UPD_OK, size), 4096, size - 4096) == LINK_SAYS_GO &&       // the last, short piece
      linkDataSays(r(LINK_UPD_ERR, 1024), 1024, 1024) == LINK_SAYS_STOP &&
      // after END: a late answer to the last piece is not "refused"
      linkEndSays(r(LINK_UPD_OK, size), size) == LINK_SAYS_WAIT && linkEndSays(r(LINK_UPD_OK, 4096), size) == LINK_SAYS_WAIT &&
      linkEndSays(r(LINK_UPD_DONE, size), size) == LINK_SAYS_GO &&
      linkEndSays(r(LINK_UPD_DONE, 4096), size) == LINK_SAYS_STOP &&                 // installed something else
      linkEndSays(r(LINK_UPD_BADMD5, size), size) == LINK_SAYS_STOP && linkEndSays(r(LINK_UPD_ERR, 0), size) == LINK_SAYS_STOP;
  if (!ok) { printf("update answers wrong\n"); return 1; }
  printf("update answers: a late or impossible one is not the answer waited for\n");
  return 0;
}

// The helper as its guard makes it behave (airwatch_helper.h): it says HELLO at
// every start and every 10 s after, goes back to the old build on the fourth
// start of a new one that keeps crashing, and reports "undid an update" for a
// minute. Returns what the main board makes of the HELLOs it gets to see.
static LinkHello hello(const char* build, uint32_t upMs, uint8_t rolledBack) {
  LinkHello h{};
  h.proto = LINK_PROTO;
  h.role = LINK_ROLE_BT;
  snprintf(h.build, sizeof(h.build), "%s", build);
  h.uptimeMs = upMs;
  h.rolledBack = rolledBack;
  return h;
}
static int trial() {
  const char* sent = "2612241200-new";
  const char* old = "2612010900-old";
  bool ok = true;
  // 1. The finding: three starts of the new build, each with a HELLO and a
  // crash, then the old build again. The first HELLO used to settle it as
  // "installed"; now none of the three does, and the old build's does.
  for (int crashAfterMs : {300, 29000, 45000}) {        // abort() in setup, the setup watchdog, a crash in loop()
    LinkTrial got = LINK_TRIAL_WAIT;
    for (int start = 0; start < 3 && got == LINK_TRIAL_WAIT; ++start)
      for (int up = 0; up < crashAfterMs && got == LINK_TRIAL_WAIT; up += 10000)
        got = linkTrialSays(sent, hello(sent, static_cast<uint32_t>(up), 0));
    if (got != LINK_TRIAL_WAIT) { printf("trial: a HELLO of a build that then crashed settled it (%d)\n", got); ok = false; }
    got = linkTrialSays(sent, hello(old, 0, 1));
    if (got != LINK_TRIAL_FAILED) { printf("trial: the old build back did not fail the new one\n"); ok = false; }
  }
  // 2. The main board was busy for the minute in which the helper reported
  // "undid an update": the first HELLO it sees has the flag cleared already.
  if (linkTrialSays(sent, hello(old, 70000, 0)) != LINK_TRIAL_FAILED) { printf("trial: needs the rolled-back flag\n"); ok = false; }
  // 3. One-way link: the new build runs, never hears the main board and goes
  // back at 3 minutes. Up 60 s is not "kept"; nothing below the guard's time is.
  for (uint32_t up = 0; up < 180000 + 9999; up += 10000)
    if (linkTrialSays(sent, hello(sent, up, 0)) != LINK_TRIAL_WAIT) { printf("trial: kept at %lu ms, before the guard decided\n", static_cast<unsigned long>(up)); ok = false; }
  if (linkTrialSays(sent, hello(old, 0, 1)) != LINK_TRIAL_FAILED) ok = false;
  // 4. A good build: kept at the first HELLO past the guard's time.
  if (linkTrialSays(sent, hello(sent, LINK_TRIAL_KEPT_MS, 0)) != LINK_TRIAL_KEPT ||
      linkTrialSays(sent, hello(sent, 3600000, 0)) != LINK_TRIAL_KEPT) { printf("trial: a build that stayed up is not kept\n"); ok = false; }
  // 5. Nothing on trial, or a HELLO with no build name: nothing to decide.
  if (linkTrialSays("", hello(old, 500000, 1)) != LINK_TRIAL_WAIT || linkTrialSays(sent, hello("", 500000, 0)) != LINK_TRIAL_WAIT) ok = false;
  // 6. A name that fills the field with no NUL at its end is read to the field's end only.
  LinkHello full = hello(sent, LINK_TRIAL_KEPT_MS, 0);
  memset(full.build, 'x', sizeof(full.build));
  if (linkTrialSays(sent, full) != LINK_TRIAL_FAILED) ok = false;
  // 7. The arrival check. The helper went back while the main board was not
  // looking (it was restarting, or uploading), and the check is the first to
  // see the old build's HELLO: what it then tells the receiver as skipped is
  // the build on trial, so that build is not sent again. The trial is over.
  {
    char tr[LINK_BUILD_LEN], bad[LINK_BUILD_LEN] = "";
    snprintf(tr, sizeof(tr), "%s", sent);
    if (linkTrialSettle(tr, bad, hello(old, 4000, 1)) != LINK_TRIAL_FAILED || strcmp(bad, sent) != 0 || tr[0]) {
      printf("trial: the arrival check would ask with bad=\"%s\" and get %s again\n", bad, sent); ok = false;
    }
    // ... and a later HELLO of the old build changes nothing more.
    if (linkTrialSettle(tr, bad, hello(old, 14000, 1)) != LINK_TRIAL_WAIT || strcmp(bad, sent) != 0) ok = false;
    // Still too early to say: the check goes out as before, both left alone.
    char bad2[LINK_BUILD_LEN] = "2611150800-older";
    snprintf(tr, sizeof(tr), "%s", sent);
    if (linkTrialSettle(tr, bad2, hello(sent, 60000, 0)) != LINK_TRIAL_WAIT || strcmp(tr, sent) != 0 ||
        strcmp(bad2, "2611150800-older") != 0) { printf("trial: an open trial was touched\n"); ok = false; }
    // Kept: the earlier skipped build is forgotten, as when the loop settles it.
    if (linkTrialSettle(tr, bad2, hello(sent, LINK_TRIAL_KEPT_MS, 0)) != LINK_TRIAL_KEPT || bad2[0] || tr[0]) {
      printf("trial: a kept build left a trial or a skipped build behind\n"); ok = false;
    }
    // A name that fills the field (23 characters) is copied whole and ended.
    char longTr[LINK_BUILD_LEN] = "2612241200-abcdefghijkl", bad3[LINK_BUILD_LEN];
    memset(bad3, 'x', sizeof(bad3));
    if (linkTrialSettle(longTr, bad3, hello(old, 0, 0)) != LINK_TRIAL_FAILED || strcmp(bad3, "2612241200-abcdefghijkl") != 0) ok = false;
  }
  if (!ok) { printf("build on trial wrong\n"); return 1; }
  printf("build on trial: a HELLO before a crash settles nothing, the old build back fails it, 190 s up keeps it\n");
  return 0;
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
  return run(0) | run(1) | cutOff() | answers() | trial();
}
