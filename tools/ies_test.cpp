// The information-element parser (airwatch_v2/airwatch_ies.h) on a PC: known
// frames, elements cut short or running past the end, and a fuzz loop. Every
// frame is handed over in a heap block of exactly its length, so
// AddressSanitizer stops the test on a read one byte past what the radio gave.
//   g++ -std=c++17 -O1 -Wall -Wextra -fsanitize=address,undefined -o /tmp/ies_test tools/ies_test.cpp && /tmp/ies_test
#include <cstdio>
#include <cstring>
#include <memory>
#include <random>
#include <string>
#include <vector>
#include "../airwatch_v2/airwatch_ies.h"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++failures; } } while (0)

typedef std::vector<uint8_t> Bytes;

static Bytes operator+(Bytes a, const Bytes& b) { a.insert(a.end(), b.begin(), b.end()); return a; }
static Bytes text(const std::string& s) { return Bytes(s.begin(), s.end()); }

// One element: tag, length, body. len overrides the length byte (a lying sender).
static Bytes ie(uint8_t tag, const Bytes& body, int len = -1) {
  Bytes v = {tag, static_cast<uint8_t>(len < 0 ? body.size() : len)};
  return v + body;
}
// One WPS attribute: type and length big-endian, then the value.
static Bytes wpsAttr(uint16_t type, const std::string& value, int len = -1) {
  const size_t l = len < 0 ? value.size() : static_cast<size_t>(len);
  Bytes v = {static_cast<uint8_t>(type >> 8), static_cast<uint8_t>(type & 0xFF),
             static_cast<uint8_t>(l >> 8), static_cast<uint8_t>(l & 0xFF)};
  return v + text(value);
}
static Bytes wps(const Bytes& attrs) { return ie(221, Bytes{0x00, 0x50, 0xF2, 0x04} + attrs); }
// A Wi-Fi Direct element whose Device Info attribute carries this name.
static Bytes p2p(const std::string& name) {
  Bytes d(6, 0xAA);                                          // device address
  d = d + Bytes{0x01, 0x88} + Bytes{0x00, 0x03, 0x00, 0x50, 0xF2, 0x04, 0x00, 0x01} + Bytes{0x00};
  d = d + Bytes{0x10, 0x11, static_cast<uint8_t>(name.size() >> 8), static_cast<uint8_t>(name.size() & 0xFF)} + text(name);
  Bytes a = {0x0D, static_cast<uint8_t>(d.size() & 0xFF), static_cast<uint8_t>(d.size() >> 8)};
  return ie(221, Bytes{0x50, 0x6F, 0x9A, 0x09} + a + d);
}

// What the parser may never say, whatever it was given.
static void checkSane(const IeParseResult& r, size_t len) {
  CHECK(r.bytesConsumed <= len);
  CHECK(r.structurallyComplete == (r.bytesConsumed == len));
  CHECK(r.ssidLen <= AIRWATCH_MAX_SSID_LEN);
  CHECK(r.ssid[r.ssidLen] == '\0');
  CHECK(memchr(r.wpsText, '\0', sizeof(r.wpsText)) != nullptr);
  CHECK(r.ieCount <= len / 2);
  if (r.wpsStart >= 0) CHECK(r.wpsEnd > r.wpsStart && static_cast<size_t>(r.wpsEnd) <= len);
  else                 CHECK(r.wpsEnd == -1);
  if (r.wpsMatch) CHECK(r.wpsMatch == &wpsTargets[r.wpsMatchIdx] && r.wpsText[0] != '\0');
  for (const char* c = r.wpsText; *c; ++c) CHECK(*c >= 0x20 && *c < 0x7F && *c != '"');
}

// Parses a copy that ends exactly where the frame ends.
static IeParseResult parse(const Bytes& v) {
  std::unique_ptr<uint8_t[]> exact(new uint8_t[v.size()]);
  if (!v.empty()) memcpy(exact.get(), v.data(), v.size());
  IeParseResult r;
  memset(&r, 0xA5, sizeof(r));                               // nothing may be left as it was
  parseRawIEsSingle(exact.get(), v.size(), r);
  checkSane(r, v.size());
  return r;
}
static IeParseResult parseFlexible(const Bytes& v, bool allowTrim, bool& trimmed) {
  std::unique_ptr<uint8_t[]> exact(new uint8_t[v.size()]);
  if (!v.empty()) memcpy(exact.get(), v.data(), v.size());
  IeParseResult r;
  memset(&r, 0xA5, sizeof(r));
  parseRawIEsFlexible(exact.get(), v.size(), allowTrim, r, trimmed);
  CHECK(r.bytesConsumed <= v.size());
  return r;
}
static std::string label(const IeParseResult& r) { return r.wpsMatch ? r.wpsMatch->label : "-"; }

int main() {
  // matchers in airwatch_sigs.h this test has no use for
  (void)&matchBleNameMask; (void)&macsAreSiblings; (void)&matchDerivedApPrefix; (void)&buildPrefixFirstOctetMap;

  const Bytes rates = ie(1, {0x82, 0x84, 0x8B, 0x96});

  // --- an ordinary beacon: name, rates, channel, a WPS block that names a police laptop ---
  {
    const Bytes w = wps(wpsAttr(0x104A, "\x10") + wpsAttr(0x1021, "Getac Technology") + wpsAttr(0x1023, "F110"));
    const Bytes f = ie(0, text("Example Net")) + rates + ie(3, {6}) + w;
    const IeParseResult r = parse(f);
    CHECK(r.structurallyComplete && r.bytesConsumed == f.size() && r.ieCount == 4);
    CHECK(r.ssidIeSeen && !r.wildcardSsid && !r.hiddenSsid);
    CHECK(r.ssidLen == 11 && strcmp(r.ssid, "Example Net") == 0);   // as sent: the caller upper-cases
    CHECK(r.dsChannel == 6);
    CHECK(label(r) == "Getac System HW" && strcmp(r.wpsText, "Getac Technology") == 0);
    CHECK(r.wpsStart == static_cast<int16_t>(f.size() - w.size()) && r.wpsEnd == static_cast<int16_t>(f.size()));
    CHECK(!r.remoteId);
  }

  // --- nothing at all, and one stray byte ---
  {
    IeParseResult r;
    memset(&r, 0xA5, sizeof(r));
    parseRawIEsSingle(nullptr, 40, r);
    CHECK(r.structurallyComplete && r.bytesConsumed == 0 && r.ieCount == 0 && !r.wpsMatch && r.wpsStart == -1);
    r = parse({});
    CHECK(r.structurallyComplete && r.ieCount == 0 && !r.ssidIeSeen);
    r = parse({0});
    CHECK(!r.structurallyComplete && r.bytesConsumed == 0 && r.ieCount == 0);
    r = parse(rates + Bytes{7});                                   // a whole element, then half a header
    CHECK(!r.structurallyComplete && r.bytesConsumed == rates.size() && r.ieCount == 1);
  }

  // --- network names: searched-for-anything, hidden, too long, sent twice ---
  {
    IeParseResult r = parse(ie(0, {}) + rates);
    CHECK(r.ssidIeSeen && r.wildcardSsid && !r.hiddenSsid && r.ssidLen == 0 && r.structurallyComplete);
    r = parse(ie(0, Bytes(8, 0)));
    CHECK(r.ssidIeSeen && !r.wildcardSsid && r.hiddenSsid && r.ssidLen == 0 && r.ssid[0] == '\0');
    r = parse(ie(0, Bytes(32, 'A')));
    CHECK(r.ssidLen == 32 && strlen(r.ssid) == 32);
    r = parse(ie(0, Bytes(255, 'B')) + ie(3, {11}));               // longer than any real name: cut, not overrun
    CHECK(r.ssidLen == 32 && strlen(r.ssid) == 32 && r.dsChannel == 11 && r.structurallyComplete);
    r = parse(ie(0, text("FIRST")) + ie(0, text("SECOND")));       // only the first counts
    CHECK(strcmp(r.ssid, "FIRST") == 0 && r.ieCount == 2);
    r = parse(ie(0, {}) + ie(0, text("LATER")));                   // a wildcard first stays a wildcard
    CHECK(r.wildcardSsid && r.ssidLen == 0);
    r = parse(ie(3, {}) + ie(3, {1, 2, 3}));                       // an empty channel element says nothing
    CHECK(r.dsChannel == 1 && r.structurallyComplete);
  }

  // --- a length that runs past the end: stop there, keep what came before ---
  {
    const Bytes good = ie(0, text("PATROL")) + ie(3, {1});
    IeParseResult r = parse(good + ie(221, {0x00, 0x50, 0xF2, 0x04}, 200));
    CHECK(!r.structurallyComplete && r.bytesConsumed == good.size() && r.ieCount == 2);
    CHECK(strcmp(r.ssid, "PATROL") == 0 && r.dsChannel == 1 && r.wpsStart == -1 && !r.wpsMatch);
    r = parse(ie(0, text("AB"), 255));                             // the name itself lies about its length
    CHECK(!r.structurallyComplete && r.bytesConsumed == 0 && !r.ssidIeSeen && r.ssidLen == 0);
    r = parse(Bytes{221, 255});
    CHECK(!r.structurallyComplete && r.ieCount == 0);
  }

  // --- vendor elements too short to hold an OUI and a type ---
  for (size_t n = 0; n < 4; ++n) {
    const Bytes body = {0x00, 0x50, 0xF2, 0x04};
    const IeParseResult r = parse(ie(221, Bytes(body.begin(), body.begin() + n)) + ie(3, {9}));
    CHECK(r.structurallyComplete && r.wpsStart == -1 && r.dsChannel == 9 && !r.remoteId);
  }

  // --- inside WPS: empty, cut attributes, a lying attribute length, long values ---
  {
    IeParseResult r = parse(wps({}));
    CHECK(r.structurallyComplete && r.wpsStart == 0 && r.wpsEnd == 6 && !r.wpsMatch);
    r = parse(wps(Bytes{0x10, 0x21, 0x00}));                       // three of an attribute's four header bytes
    CHECK(r.structurallyComplete && !r.wpsMatch);
    r = parse(wps(wpsAttr(0x1021, "GETAC", 400)));                 // says 400 bytes, has 5: not read
    CHECK(r.structurallyComplete && !r.wpsMatch);
    r = parse(wps(wpsAttr(0x1021, "GETAC", 0xFFFF)));
    CHECK(!r.wpsMatch);
    r = parse(wps(wpsAttr(0x1021, "") + wpsAttr(0x1023, "Toughbook 33")));
    CHECK(label(r) == "Panasonic Toughbook");
    r = parse(wps(wpsAttr(0x1021, "NOTHING", 300) + wpsAttr(0x1023, "GETAC")));   // nothing after a lie is trusted
    CHECK(!r.wpsMatch);
    const std::string longName = std::string(60, 'x') + "GETAC";   // the match would be past what is kept
    r = parse(wps(wpsAttr(0x1011, longName)));
    CHECK(!r.wpsMatch);
    const std::string kept = "GETAC " + std::string(100, 'y');
    r = parse(wps(wpsAttr(0x1011, kept)));
    CHECK(label(r) == "Getac System HW" && strlen(r.wpsText) == MAX_WPS_LEN);
    r = parse(wps(wpsAttr(0x1012, "GETAC")));                      // not a field that names the device
    CHECK(!r.wpsMatch);
    r = parse(wps(wpsAttr(0x1011, std::string("Getac \"B360\"\x01\xFF"))));   // logged between quotes: made printable
    CHECK(label(r) == "Getac System HW" && strcmp(r.wpsText, "Getac .B360...") == 0);
    r = parse(wps(wpsAttr(0x1021, "Cradlepoint") + wpsAttr(0x1023, "Getac")));    // the stronger one wins, in either order
    CHECK(label(r) == "Getac System HW" && strcmp(r.wpsText, "Getac") == 0);
    r = parse(wps(wpsAttr(0x1021, "Getac") + wpsAttr(0x1023, "Cradlepoint")));
    CHECK(label(r) == "Getac System HW" && strcmp(r.wpsText, "Getac") == 0);
    const Bytes first = wps(wpsAttr(0x1021, "Sierra Wireless"));
    r = parse(first + wps(wpsAttr(0x1023, "Toughbook")));          // two blocks: the first one's place, the best match
    CHECK(r.wpsStart == 0 && r.wpsEnd == static_cast<int16_t>(first.size()) && label(r) == "Panasonic Toughbook");
  }

  // --- a home cable modem's "Motorola" is not Motorola Solutions ---
  {
    IeParseResult r = parse(wps(wpsAttr(0x1021, "Motorola") + wpsAttr(0x1023, "APX")));
    CHECK(label(r) == "Motorola Device HW");
    r = parse(wps(wpsAttr(0x1021, "Motorola") + wpsAttr(0x1023, "SBG6700AC")));
    CHECK(!r.wpsMatch);
    r = parse(wps(wpsAttr(0x1021, "Motorola") + wpsAttr(0x1024, "MG7550")));
    CHECK(!r.wpsMatch);
    r = parse(wps(wpsAttr(0x1011, "MotorolaAP") + wpsAttr(0x1021, "Motorola")));
    CHECK(!r.wpsMatch);
  }

  // --- Wi-Fi Direct name with no WPS block, and drone Remote ID ---
  {
    IeParseResult r = parse(ie(0, text("DIRECT-xy")) + p2p("Brother PJ-773"));
    CHECK(label(r) == "PocketJet printer" && strcmp(r.wpsText, "Brother PJ-773") == 0 && r.wpsStart == -1);
    r = parse(p2p("Somebody's phone"));
    CHECK(!r.wpsMatch && r.structurallyComplete);
    Bytes cut = p2p("Brother PJ-773");
    cut[1] = static_cast<uint8_t>(cut[1] - 3);                     // the element ends inside the name
    cut.resize(cut.size() - 3);
    r = parse(cut);
    CHECK(!r.wpsMatch && r.structurallyComplete);
    r = parse(ie(221, {0xFA, 0x0B, 0xBC, 0x0D, 0x01, 0x02}));
    CHECK(r.remoteId);
    r = parse(ie(221, {0xFA, 0x0B, 0xBC, 0x0C}));                  // the OUI with another type
    CHECK(!r.remoteId);
    r = parse(ie(221, {0xFA, 0x0B, 0xBC}));
    CHECK(!r.remoteId);
  }

  // --- the radio's four check bytes on the end of a frame ---
  {
    const Bytes f = ie(0, text("Example Net")) + ie(3, {6}) + wps(wpsAttr(0x1021, "Getac"));
    const Bytes fcs = {0xDE, 0xAD, 0xBE, 0xEF};
    bool trimmed = true;
    IeParseResult r = parseFlexible(f, true, trimmed);             // clean as it is: nothing trimmed
    CHECK(!trimmed && r.structurallyComplete && r.bytesConsumed == f.size());
    r = parseFlexible(f + fcs, true, trimmed);
    CHECK(trimmed && r.structurallyComplete && r.bytesConsumed == f.size() && label(r) == "Getac System HW");
    r = parseFlexible(f + fcs, false, trimmed);                    // the frame was cut by the capture: no trim
    CHECK(!trimmed && !r.structurallyComplete && r.bytesConsumed == f.size() && label(r) == "Getac System HW");
    r = parseFlexible(Bytes{0, 9, 'x'}, true, trimmed);            // shorter than the check bytes
    CHECK(!trimmed && !r.structurallyComplete);
    r = parseFlexible(f + ie(0, text("AB"), 90) + fcs, true, trimmed);   // broken either way: the full frame's answer
    CHECK(!trimmed && !r.structurallyComplete && r.bytesConsumed == f.size());
    r = parseFlexible({}, true, trimmed);
    CHECK(!trimmed && r.structurallyComplete);
  }

  // --- a real-looking frame cut at every byte, and with every byte changed ---
  {
    const Bytes f = ie(0, text("Example Net")) + rates + ie(3, {6}) +
                    wps(wpsAttr(0x1021, "Motorola") + wpsAttr(0x1023, "SBG6700AC") + wpsAttr(0x1011, "Getac")) +
                    p2p("Brother PJ-773") + ie(221, {0xFA, 0x0B, 0xBC, 0x0D});
    CHECK(parse(f).structurallyComplete);
    for (size_t cut = 0; cut < f.size(); ++cut) {
      const IeParseResult r = parse(Bytes(f.begin(), f.begin() + cut));
      if (cut >= 13) CHECK(strcmp(r.ssid, "Example Net") == 0);
      bool trimmed;
      parseFlexible(Bytes(f.begin(), f.begin() + cut), true, trimmed);
    }
    for (size_t i = 0; i < f.size(); ++i)
      for (const uint8_t v : {0x00, 0x01, 0x04, 0x7F, 0x80, 0xFF}) {
        Bytes m = f;
        m[i] = v;
        parse(m);
      }
  }

  // --- fuzz: random bytes, and random elements with honest and lying lengths ---
  {
    std::mt19937 rng(20261224);
    const uint8_t tags[] = {0, 0, 3, 221, 221, 221, 1, 48, 255};
    const Bytes ouis[] = {{0x00, 0x50, 0xF2, 0x04}, {0x50, 0x6F, 0x9A, 0x09}, {0xFA, 0x0B, 0xBC, 0x0D}};
    const uint16_t types[] = {0x1011, 0x1021, 0x1023, 0x1024, 0x104A};
    const char* words[] = {"GETAC", "Motorola", "SBG6700AC", "MG7550", "MotorolaAP", "Cradlepoint", "PJ-773", ""};
    for (int round = 0; round < 60000; ++round) {
      Bytes f;
      const size_t want = rng() % 1100;                            // past RAW_IE_CAPTURE_MAX (1028)
      if (round % 3 == 0) {
        f.resize(want);
        for (uint8_t& b : f) b = static_cast<uint8_t>(rng());
      } else {
        while (f.size() < want) {
          const uint8_t tag = tags[rng() % 9];
          Bytes body;
          if (tag == 221 && rng() % 4) {
            body = ouis[rng() % 3];
            for (int k = rng() % 6; k > 0; --k) {
              std::string w = words[rng() % 8];
              if (rng() % 5 == 0) w += std::string(rng() % 80, 'z');
              const Bytes a = (body[0] == 0x50) ? Bytes{static_cast<uint8_t>(rng() % 16), static_cast<uint8_t>(rng() % 40), 0}
                                                : wpsAttr(types[rng() % 5], w, rng() % 6 ? -1 : static_cast<int>(rng() % 0x10000));
              if (body.size() + a.size() > 255) break;
              body = body + a;
            }
          }
          const size_t extra = rng() % 40;
          for (size_t k = 0; k < extra && body.size() < 255; ++k) body.push_back(static_cast<uint8_t>(rng() % 3 ? rng() : 0));
          f = f + ie(tag, body, rng() % 8 ? -1 : static_cast<int>(rng() % 256));
        }
        if (rng() % 4 == 0 && !f.empty()) f.resize(rng() % f.size());
      }
      parse(f);
      bool trimmed;
      parseFlexible(f, rng() % 2, trimmed);
    }
  }

  if (failures) { std::printf("%d failed\n", failures); return 1; }
  std::puts("information elements: known frames, cut and lying lengths, fuzz: every case right");
  return 0;
}
