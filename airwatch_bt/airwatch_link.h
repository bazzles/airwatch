// AirWatch board link: how the main board and its two helper boards talk.
//
// Identical copies live in airwatch_v2/, airwatch_bt/ and airwatch_c5/ (an
// Arduino sketch can only include files from its own folder);
// server/test_smoke.py fails if they differ. Change all three together.
//
// Wiring (docs/perfboard.md): each helper's TX goes to its own main-board RX
// pin; the main board's one link TX drives both helpers' RX pins, so frames
// from the main board name the board they are for.
//
// Frame: A5 5A <type> <role> <len lo> <len hi> <payload ...> <crc lo> <crc hi>
//   role:  helper -> main: who sent it.  main -> helper: who it is for.
//   crc:   CRC-16/CCITT-FALSE over type, role, len and payload.
// Bytes that do not make a frame with a good CRC are skipped, so a board that
// boots and prints its start-up text on the same wire does no harm.
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>

constexpr uint32_t LINK_BAUD        = 2000000;   // short wires on one board: plenty of margin
constexpr uint8_t  LINK_PROTO       = 4;         // bump when a message layout changes
constexpr size_t   LINK_MAX_PAYLOAD = 1200;      // a whole beacon (36 + 1028 bytes), an update chunk
constexpr size_t   LINK_OVERHEAD    = 8;         // sync 2 + type + role + len 2 + crc 2
constexpr size_t   LINK_UPD_CHUNK   = 1024;      // firmware bytes per update frame

enum LinkRole : uint8_t {
  LINK_ROLE_MAIN = 0,
  LINK_ROLE_BT   = 1,     // XIAO ESP32-S3, Bluetooth
  LINK_ROLE_C5   = 2,     // XIAO ESP32-C5, 5 GHz Wi-Fi
  LINK_ROLE_ALL  = 0xFF,
};

enum LinkType : uint8_t {
  // helper -> main
  LINK_HELLO      = 0x01,   // LinkHello: at start-up and every 10 s
  LINK_STATUS     = 0x02,   // LinkStatus: every second
  LINK_BLE_ADV    = 0x10,   // LinkBleAdv + advert payload
  LINK_WIFI_FRAME = 0x20,   // LinkWifiHdr + the frame from its first byte
  LINK_UPD_REPLY  = 0x41,   // LinkUpdReply
  // main -> helper
  LINK_CONFIG     = 0x81,   // LinkConfig: every 5 s; at once when focus5g changes, every 1 s while set
  LINK_UPD_BEGIN  = 0xC0,   // LinkUpdBegin
  LINK_UPD_DATA   = 0xC1,   // LinkUpdData + up to LINK_UPD_CHUNK bytes
  LINK_UPD_END    = 0xC2,   // (empty): check the MD5, install, restart
  LINK_UPD_ABORT  = 0xC3,   // (empty)
};

struct __attribute__((packed)) LinkHello {
  uint8_t  proto;            // LINK_PROTO
  uint8_t  role;
  char     build[24];        // NUL-terminated
  uint32_t uptimeMs;
  uint8_t  resetReason;      // esp_reset_reason()
  uint8_t  rolledBack;       // 1: the last update crashed and was undone
  uint8_t  chip;             // esp_chip_info() model: the Bluetooth board can be an S3, C3 or C6
};

// The chip's short name, as the builder and the receiver use it ("" = unknown).
inline const char* linkChipName(uint8_t model) {
  switch (model) {
    case 9:  return "s3";    // CHIP_ESP32S3
    case 5:  return "c3";    // CHIP_ESP32C3
    case 13: return "c6";    // CHIP_ESP32C6
    case 23: return "c5";    // CHIP_ESP32C5
    default: return "";
  }
}

// Does the Bluetooth board stand in for the main board's own Bluetooth scan?
// Only while it is up, its STATUS is fresh and says it is listening, AND it
// has heard something lately. Its "listening" bit only says the scan was
// started: a board with a dead antenna, or a controller that has gone quiet,
// kept that bit set and kept the main board's scan off, with nothing in the
// car listening for Bluetooth and nothing to show for it. A car is never
// without adverts for long (a phone, the car itself); if this one really is,
// the main board scanning as well for a while costs nothing that matters.
constexpr uint32_t LINK_BT_DEAF_MS = 90000;
inline bool linkBtCovers(bool up, bool statusFresh, uint8_t statusFlags, uint32_t msSinceHeardGrew) {
  return up && statusFresh && (statusFlags & 2) && msSinceHeardGrew < LINK_BT_DEAF_MS;
}

struct __attribute__((packed)) LinkStatus {
  uint32_t uptimeMs;
  uint32_t heard;            // adverts / frames received since start-up
  uint32_t sent;             // ... forwarded to the main board
  uint32_t shed;             // ... left out as repeats (same thing again within a moment)
  uint32_t dropped;          // ... lost: link busy
  uint16_t freeHeapKb;
  uint8_t  channel;          // 5 GHz board: the channel it is on now (0 for Bluetooth)
  uint8_t  flags;            // bit 0: Bluetooth long range on; bit 1: listening is running
  // version 3 on (a version-2 STATUS ends here; the main board reads these as 0):
  uint8_t  setup;            // 0 = every setup step worked; else the step that failed (LINK_SETUP_...)
  uint32_t cut;              // items sent cut short: Bluetooth adverts over 255 bytes, 5 GHz frames over the limit
  // version 4 on:
  uint32_t chFail;           // 5 GHz: channel changes the radio refused while cycling (it stayed where it was)
  uint32_t chFailMask;       // ... which channels: bit i = LINK_5G_CHANNELS[i]
};

// The 5 GHz board's channels, for LinkStatus.chFailMask (the board cycles these).
constexpr uint8_t LINK_5G_CHANNELS[] = {36, 40, 44, 48, 52, 56, 60, 64, 100, 104, 108, 112, 116, 120, 124, 128,
                                        132, 136, 140, 144, 149, 153, 157, 161, 165};
static_assert(sizeof(LINK_5G_CHANNELS) <= 32, "chFailMask has 32 bits");
inline int link5gIndex(uint8_t ch) {
  for (size_t i = 0; i < sizeof(LINK_5G_CHANNELS); ++i)
    if (LINK_5G_CHANNELS[i] == ch) return static_cast<int>(i);
  return -1;
}

// Setup steps a helper reports when one failed (LinkStatus.setup).
enum : uint8_t {
  LINK_SETUP_OK = 0,
  LINK_SETUP_BT_SCAN    = 1,   // Bluetooth: the scan would not start
  LINK_SETUP_5G_COUNTRY = 10,  // 5 GHz: country (US channels) refused
  LINK_SETUP_5G_BAND    = 11,  // 5 GHz: 5 GHz-only band refused
  LINK_SETUP_5G_FILTER  = 12,  // 5 GHz: frame filter refused
  LINK_SETUP_5G_CALLBACK= 13,  // 5 GHz: frame callback refused
  LINK_SETUP_5G_PROMISC = 14,  // 5 GHz: listening mode refused
  LINK_SETUP_5G_CHANNEL = 15,  // 5 GHz: the first channel refused
};
inline const char* linkSetupName(uint8_t s) {
  switch (s) {
    case LINK_SETUP_OK:          return "ok";
    case LINK_SETUP_BT_SCAN:     return "scan";
    case LINK_SETUP_5G_COUNTRY:  return "country";
    case LINK_SETUP_5G_BAND:     return "band";
    case LINK_SETUP_5G_FILTER:   return "filter";
    case LINK_SETUP_5G_CALLBACK: return "callback";
    case LINK_SETUP_5G_PROMISC:  return "promiscuous";
    case LINK_SETUP_5G_CHANNEL:  return "channel";
    default:                     return "other";
  }
}

struct __attribute__((packed)) LinkBleAdv {
  uint8_t addr[6];           // least-significant byte first, as NimBLE gives it
  uint8_t addrType;          // 0 public, 1 random (BLE_ADDR_PUBLIC / _RANDOM)
  int8_t  rssi;
  uint8_t flags;             // bit 0: extended advert (BLE 5); bit 1: long range (Coded PHY)
  uint8_t len;               // payload bytes that follow
};

struct __attribute__((packed)) LinkWifiHdr {
  uint8_t  channel;
  int8_t   rssi;
  uint8_t  pktType;          // 0 management, 2 data (read from the frame itself)
  uint8_t  reserved;
  uint16_t sigLen;           // the frame's length as received (with the 4-byte FCS): for the record
  // then min(sigLen, what fits) bytes of the frame. The 5 GHz board sends 4 bytes
  // more than the main board reads (36 + 1028 + 4), so the bytes that arrive
  // already tell a cut-short frame apart (ie_over=, no FCS trim) without sigLen.
};

// LinkConfig.flags (a board that does not know a bit ignores it)
constexpr uint8_t LINK_CFG_BT_CODED = 1;   // Bluetooth long range (Coded PHY) on
constexpr uint8_t LINK_CFG_FAST     = 2;   // driving fast: devices are in range for a few seconds only

struct __attribute__((packed)) LinkConfig {
  uint8_t flags;             // LINK_CFG_...
  // 5 GHz board: a channel to revisit between its other stops, for a target the
  // main board is waiting on (its name) or alerting on; 0 = none. Sent at once
  // when it changes and every second while set; the 5 GHz board drops it when
  // not refreshed for LINK_FOCUS_TTL_MS. (Was reserved: older boards ignore it.)
  uint8_t focus5g;
  uint8_t reserved[2];
};
constexpr uint32_t LINK_FOCUS_TTL_MS = 2500;
static_assert(sizeof(LinkConfig) == 4, "LinkConfig layout is shared with older boards");

struct __attribute__((packed)) LinkUpdBegin {
  uint32_t size;
  char     md5[33];          // lowercase hex, NUL-terminated
  char     build[24];
};

struct __attribute__((packed)) LinkUpdData {
  uint32_t offset;           // then the bytes
};

enum LinkUpdCode : uint8_t {
  LINK_UPD_OK      = 0,      // ready (after BEGIN) / got everything up to `offset` (after DATA)
  LINK_UPD_DONE    = 1,      // checked and installed: restarting into it
  LINK_UPD_ERR     = 2,      // gave up: `offset` is where
  LINK_UPD_BADMD5  = 3,
};

struct __attribute__((packed)) LinkUpdReply {
  uint8_t  code;
  uint32_t offset;
};

// What the main board makes of a helper's answer during an update. The helper
// answers every update frame, and the main board sends a piece again when no
// answer came in time, so an answer can arrive late: after the next frame has
// gone out. Each answer says where the helper has got to, so a late one is
// told apart from the one waited for by what it says:
//  - after BEGIN, "ready" is at 0; "got everything up to N" is a late answer
//    to a piece of an earlier try, and used to be taken as "ready";
//  - after a piece, the helper cannot have more than it was sent: an answer
//    that says so (a damaged or stale one) used to move the sender forward;
//  - after END, only "installed" or a refusal is an answer. "Got everything up
//    to N" is a late answer to a piece, and used to be read as "the update was
//    not accepted" while the helper installed it and restarted.
enum LinkSays : uint8_t {
  LINK_SAYS_WAIT = 0,        // not the answer waited for: keep waiting
  LINK_SAYS_GO   = 1,        // ready / carry on from `offset` / installed
  LINK_SAYS_STOP = 2,        // refused or gave up
};
inline LinkSays linkBeginSays(const LinkUpdReply& r) {
  if (r.code != LINK_UPD_OK) return LINK_SAYS_STOP;
  return r.offset == 0 ? LINK_SAYS_GO : LINK_SAYS_WAIT;
}
// off: where the piece just sent starts; n: its length.
inline LinkSays linkDataSays(const LinkUpdReply& r, uint32_t off, uint32_t n) {
  if (r.code != LINK_UPD_OK) return LINK_SAYS_STOP;
  return r.offset <= off + n ? LINK_SAYS_GO : LINK_SAYS_WAIT;
}
inline LinkSays linkEndSays(const LinkUpdReply& r, uint32_t size) {
  if (r.code == LINK_UPD_OK) return LINK_SAYS_WAIT;
  return (r.code == LINK_UPD_DONE && r.offset == size) ? LINK_SAYS_GO : LINK_SAYS_STOP;
}
// END is sent again once when nothing came back in this time: a lost END left
// the helper waiting (it gives up by itself after 15 s) and the update undone.
constexpr uint32_t LINK_END_AGAIN_MS = 5000;

// A build just sent to a helper is on trial. The helper says HELLO with the
// new build's name as the first thing after its restart, before any of its
// radio code has run, and that HELLO used to count as "installed and
// running": a build that crashed at every start said it three times, went
// back to the old one, and the main board, which had stopped looking after
// the first, called it installed, never marked it bad, and sent it again on
// every arrival home. So the main board remembers the build it sent and
// decides from the HELLOs that follow (every 10 s):
//  - another build's name: the helper went back (between updates it changes
//    build no other way). Not judged by its "undid an update" flag: the helper
//    drops that after a minute, and the main board, busy with an upload, may
//    not have looked at a HELLO in that time;
//  - the build sent, up for longer than the helper's guard takes to decide
//    (kept after a minute with the main board heard, put back after three
//    without): it stays;
//  - anything else: too early to say.
enum LinkTrial : uint8_t {
  LINK_TRIAL_WAIT   = 0,
  LINK_TRIAL_KEPT   = 1,     // it runs the build and will keep it
  LINK_TRIAL_FAILED = 2,     // it went back to another build: skip this one
};
constexpr uint32_t LINK_TRIAL_KEPT_MS = 190000;  // the guard's 3 minutes and one HELLO more
// sent: the build on trial ("" = none). h: a HELLO from that helper.
inline LinkTrial linkTrialSays(const char* sent, const LinkHello& h) {
  if (!sent[0] || !h.build[0]) return LINK_TRIAL_WAIT;
  if (strncmp(sent, h.build, sizeof(h.build)) != 0) return LINK_TRIAL_FAILED;
  return h.uptimeMs >= LINK_TRIAL_KEPT_MS ? LINK_TRIAL_KEPT : LINK_TRIAL_WAIT;
}
// Settles a trial from one HELLO, for everything that acts on what the helper
// "has": the loop's look at each new HELLO, and the update check on arrival
// home. That check runs inside one long blocking stretch (upload, quiet list,
// this board's own update, up to 12 s of waiting for the helper to speak) in
// which the loop sees no HELLO at all. A helper that had gone back to its old
// build by then was asked about as "has the old one, nothing bad", and the
// receiver sent the failed build once more. So the check settles first too.
// trial, bad: the helper's build on trial and its skipped build, both
// LINK_BUILD_LEN bytes. Kept: nothing is skipped any more. Failed: the build
// on trial is the skipped one. Either way the trial is over (trial = "").
// Waiting: nothing is touched.
constexpr size_t LINK_BUILD_LEN = 24;
inline LinkTrial linkTrialSettle(char* trial, char* bad, const LinkHello& h) {
  const LinkTrial says = linkTrialSays(trial, h);
  if (says == LINK_TRIAL_WAIT) return says;
  if (says == LINK_TRIAL_KEPT) {
    bad[0] = '\0';
  } else {
    strncpy(bad, trial, LINK_BUILD_LEN - 1);
    bad[LINK_BUILD_LEN - 1] = '\0';
  }
  trial[0] = '\0';
  return says;
}

// CRC-16/CCITT-FALSE, a byte at a time from a 512-byte table (built by the
// compiler, kept in flash): ~6x faster than bit by bit at 2 Mbaud.
struct LinkCrcTable {
  uint16_t t[256];
  constexpr LinkCrcTable() : t() {
    for (int i = 0; i < 256; ++i) {
      uint16_t c = static_cast<uint16_t>(i << 8);
      for (int k = 0; k < 8; ++k) c = (c & 0x8000) ? static_cast<uint16_t>((c << 1) ^ 0x1021) : static_cast<uint16_t>(c << 1);
      t[i] = c;
    }
  }
};
static constexpr LinkCrcTable kLinkCrcTable{};

static inline uint16_t linkCrc16(const uint8_t* p, size_t n, uint16_t crc = 0xFFFF) {
  while (n--) crc = static_cast<uint16_t>((crc << 8) ^ kLinkCrcTable.t[((crc >> 8) ^ *p++) & 0xFF]);
  return crc;
}

// Builds a frame in out (room for len + LINK_OVERHEAD). Returns its length, 0 if too big.
static inline size_t linkEncode(uint8_t* out, uint8_t type, uint8_t role,
                                const void* a, size_t aLen, const void* b = nullptr, size_t bLen = 0) {
  const size_t len = aLen + bLen;
  if (len > LINK_MAX_PAYLOAD) return 0;
  out[0] = 0xA5; out[1] = 0x5A; out[2] = type; out[3] = role;
  out[4] = static_cast<uint8_t>(len); out[5] = static_cast<uint8_t>(len >> 8);
  if (aLen) memcpy(out + 6, a, aLen);
  if (bLen) memcpy(out + 6 + aLen, b, bLen);
  const uint16_t crc = linkCrc16(out + 2, 4 + len);
  out[6 + len] = static_cast<uint8_t>(crc); out[7 + len] = static_cast<uint8_t>(crc >> 8);
  return len + LINK_OVERHEAD;
}

// Byte-at-a-time frame reader: feed(byte, onFrame) calls onFrame(parser) for
// every whole frame with a good CRC; type / role / payload / len describe it
// during that call. If something that looked like the start of a frame turns
// out not to be one (bad length or CRC), its bytes are read again from the
// next one, so stray bytes never swallow the real frames after them.
//
// A frame cut off on the wire (the sender restarted in the middle of it, or
// bytes were lost) leaves the reader waiting for the rest: up to 1,200 bytes.
// What came next was held back until that many had arrived, which on the main
// board's side of the wire, where a settings frame is 12 bytes every 5 s, is
// minutes of settings not reaching a helper. The sender writes a frame in one
// go, so nothing for LINK_IDLE_MS in the middle of one means it was cut off:
// the caller then calls idle(), which gives up on it and reads again what was
// held back.
constexpr uint32_t LINK_IDLE_MS = 100;           // a whole frame takes 6 ms at 2 Mbaud
class LinkParser {
 public:
  template <typename F>
  void feed(uint8_t c, F&& onFrame) {
    pend_[0] = c;
    run(1, onFrame);
  }
  bool midFrame() const { return st_ != 0; }
  // Nothing has arrived for LINK_IDLE_MS (the caller keeps the time).
  template <typename F>
  void idle(F&& onFrame) {
    if (st_ == 0) return;
    ++badFrames;
    while (st_ != 0) {                           // each round reads again at least one byte fewer
      const size_t keep = rawLen_ - 1;
      memcpy(pend_, raw_ + 1, keep);
      st_ = 0;
      rawLen_ = 0;
      run(keep, onFrame);
    }
  }
  uint8_t type() const { return hdr_[0]; }
  uint8_t role() const { return hdr_[1]; }
  const uint8_t* payload() const { return raw_ + 6; }
  size_t len() const { return want_; }
  uint32_t goodFrames = 0, badFrames = 0;

 private:
  // Reads the np bytes waiting in pend_.
  template <typename F>
  void run(size_t np, F&& onFrame) {
    size_t i = 0;
    while (i < np) {
      const int r = step(pend_[i++]);
      if (r == 1) {
        onFrame(*this);
      } else if (r < 0) {
        // replay: everything after the false start, then whatever was still waiting
        const size_t keep = rawLen_ > 0 ? rawLen_ - 1 : 0;
        const size_t rest = np - i;
        memmove(pend_ + keep, pend_ + i, rest);
        memcpy(pend_, raw_ + 1, keep);
        np = keep + rest;
        i = 0;
        st_ = 0;
        rawLen_ = 0;
      }
    }
  }
  // 0 = more needed, 1 = a frame, -1 = not a frame after all (replay)
  int step(uint8_t c) {
    if (st_ == 0) {
      if (c != 0xA5) return 0;
      raw_[0] = c; rawLen_ = 1; st_ = 1;
      return 0;
    }
    raw_[rawLen_++] = c;
    switch (st_) {
      case 1:
        if (c == 0x5A) { st_ = 2; return 0; }
        rawLen_ = 0; st_ = 0;
        if (c == 0xA5) { raw_[0] = c; rawLen_ = 1; st_ = 1; }
        return 0;
      case 2: hdr_[0] = c; st_ = 3; return 0;
      case 3: hdr_[1] = c; st_ = 4; return 0;
      case 4: hdr_[2] = c; st_ = 5; return 0;
      case 5:
        hdr_[3] = c;
        want_ = static_cast<size_t>(hdr_[2]) | (static_cast<size_t>(c) << 8);
        if (want_ > LINK_MAX_PAYLOAD) { ++badFrames; return -1; }
        st_ = want_ ? 6 : 7;
        return 0;
      case 6:
        if (rawLen_ == 6 + want_) st_ = 7;
        return 0;
      case 7: st_ = 8; return 0;
      case 8: {
        const uint16_t crc = static_cast<uint16_t>(raw_[rawLen_ - 2] | (c << 8));
        if (crc != linkCrc16(raw_ + 2, 4 + want_)) { ++badFrames; return -1; }
        ++goodFrames;
        st_ = 0;
        rawLen_ = 0;
        return 1;
      }
    }
    st_ = 0; rawLen_ = 0;
    return 0;
  }
  uint8_t st_ = 0, hdr_[4] = {};
  size_t  want_ = 0, rawLen_ = 0;
  uint8_t raw_[LINK_MAX_PAYLOAD + LINK_OVERHEAD];        // the frame being read, from its first byte
  // Bytes waiting to be (re)read. One frame's worth is enough: the first replay
  // holds at most a frame's bytes, and every later one is shorter than what it replaces.
  uint8_t pend_[LINK_MAX_PAYLOAD + LINK_OVERHEAD];
};
