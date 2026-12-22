// Host test for airwatch_v2/airwatch_zlog.h (compressed log blocks).
// miniz is the library the ESP32 has in ROM; CI downloads release 2.2.0:
//   gcc -c -O1 miniz/miniz.c -o miniz.o
//   g++ -std=c++17 -O1 -Wall -Wextra -fsanitize=address,undefined -Iminiz
//       tools/zlog_test.cpp miniz.o -o zlog_test && ./zlog_test
#include "miniz.h"
#include "../airwatch_v2/airwatch_zlog.h"
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <string>
#include <vector>

static tdefl_compressor comp;
static tinfl_decompressor decomp;
static uint8_t dict[TINFL_LZ_DICT_SIZE];

static unsigned R(std::mt19937& r) { return static_cast<unsigned>(r()); }

static std::string block(std::mt19937& rng, int lines, int n) {
  // shaped like a mark: header, then device lines (hex addresses, adverts)
  char buf[512];
  std::string s;
  snprintf(buf, sizeof(buf), "#MARK drive=272 mark=%d saw=POLICE type=NO_ALERT uptime=%us heard=%d\n", n,
           static_cast<unsigned>(R(rng) % 900), lines);
  s += buf;
  for (int i = 0; i < lines; ++i) {
    const bool ble = R(rng) & 1;
    snprintf(buf, sizeof(buf), "%s %02X:%02X:%02X:%02X:%02X:%02X %s rssi=-%u secs=%u ago=%ums first=%ums",
             ble ? "BLE " : "WIFI", R(rng) & 255, R(rng) & 255, R(rng) & 255, R(rng) & 255, R(rng) & 255, R(rng) & 255,
             ble ? "addr=random" : "frames=BP ch=6", 40 + R(rng) % 55, R(rng) % 30, R(rng) % 30000, R(rng) % 300000);
    s += buf;
    if (ble) {
      s += " cid=004C adv=";
      for (int k = 0; k < 24; ++k) { snprintf(buf, 3, "%02X", (k < 6) ? 0x1E : static_cast<unsigned>(R(rng) & 255)); s += buf; }
    } else {
      snprintf(buf, sizeof(buf), " ssid=\"Net%04u\" vie=0050F2,506F9A", static_cast<unsigned>(R(rng) % 10000));
      s += buf;
    }
    s += "\n";
  }
  return s;
}

static std::vector<uint8_t> encode(const std::string& text) {
  ZlogBuf b;
  b.grow = [](void* p, size_t n) { return realloc(p, n); };
  ZlogEncoder e;
  assert(e.begin(&comp, &b, 64));
  // in odd-sized pieces, like the board's printf calls
  for (size_t i = 0; i < text.size();) {
    const size_t k = std::min<size_t>(1 + (i * 7919) % 97, text.size() - i);
    assert(e.write(reinterpret_cast<const uint8_t*>(text.data() + i), k));
    i += k;
  }
  assert(e.finish());
  assert(e.plainBytes() == text.size());
  std::vector<uint8_t> v(b.p, b.p + b.len);
  free(b.p);
  return v;
}

static bool sink(void* u, const uint8_t* p, size_t n) {
  static_cast<std::string*>(u)->append(reinterpret_cast<const char*>(p), n);
  return true;
}

struct Result { std::string text; ZlogDecoder d; };
static Result decode(const std::vector<uint8_t>& z, size_t chunk) {
  Result r;
  r.d.begin(&decomp, dict, sink, &r.text);
  for (size_t i = 0; i < z.size(); i += chunk) r.d.feed(z.data() + i, std::min(chunk, z.size() - i));
  return r;
}

int main() {
  std::mt19937 rnd(7);
  std::vector<std::string> plain;
  std::vector<std::vector<uint8_t>> enc;
  for (int n = 1; n <= 6; ++n) {
    // 1 tiny note-sized block, then marks from 50 to 3000 lines (one far past the 32 KB window)
    const std::string t = (n == 1) ? std::string("#NOTE drive=272 mark=2 saw=NOTHING\n") : block(rnd, n == 6 ? 3000 : 50 * n * n, n);
    plain.push_back(t);
    enc.push_back(encode(t));
  }
  std::string all;
  std::vector<uint8_t> file;
  size_t plainBytes = 0;
  for (size_t i = 0; i < plain.size(); ++i) {
    all += plain[i];
    file.insert(file.end(), enc[i].begin(), enc[i].end());
    plainBytes += plain[i].size();
  }
  printf("%zu blocks: %zu plain bytes -> %zu stored (%.0f%%)\n", plain.size(), plainBytes, file.size(),
         100.0 * file.size() / plainBytes);
  assert(file.size() * 2 < plainBytes);            // random hex is the worst case; real marks shrink ~3x

  // every chunk size gives back exactly the text
  for (size_t chunk : {static_cast<size_t>(1), static_cast<size_t>(7), static_cast<size_t>(8),
                       static_cast<size_t>(1024), static_cast<size_t>(4096), file.size()}) {
    Result r = decode(file, chunk);
    assert(r.text == all);
    assert(r.d.clean() && r.d.blocks() == plain.size() && r.d.damaged() == 0);
  }

  // one damaged block (a flipped byte): skipped, the others come back whole
  {
    std::vector<uint8_t> bad = file;
    const size_t at = enc[0].size() + enc[1].size() + ZLOG_FRAME + enc[2].size() / 2;
    bad[at] ^= 0x5A;
    Result r = decode(bad, 4096);
    assert(r.d.damaged() == 1 && r.d.blocks() == plain.size() - 1 && !r.d.clean());
    assert(r.text.find(plain[0] + plain[1]) == 0);
    assert(r.text.size() >= plain[3].size() + plain[4].size() + plain[5].size());
    assert(r.text.compare(r.text.size() - (plain[3].size() + plain[4].size() + plain[5].size()),
                          std::string::npos, plain[3] + plain[4] + plain[5]) == 0);
  }
  // cut off mid-block: the whole blocks before it come back, and it says so
  {
    std::vector<uint8_t> cut(file.begin(), file.begin() + enc[0].size() + enc[1].size() + 100);
    Result r = decode(cut, 333);
    assert(r.d.partial() && r.d.blocks() == 2);
    assert(r.text.compare(0, plain[0].size() + plain[1].size(), plain[0] + plain[1]) == 0);
  }
  // not a frame (plain text, or a wrong version): stops there, nothing invented
  {
    std::vector<uint8_t> junk = file;
    junk[enc[0].size()] = '#';
    Result r = decode(junk, 4096);
    assert(r.d.lost() && r.d.blocks() == 1 && r.text == plain[0]);
  }
  printf("zlog: blocks round-trip at every chunk size; damaged, cut-off and foreign data handled\n");
  return 0;
}
