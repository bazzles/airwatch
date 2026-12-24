// Checks before the main board takes a firmware file, and before it opens its
// own Wi-Fi network:
//  1. is an uploaded file this board's firmware at all (MarkScan);
//  2. does an update from the receiver carry the right signature (fwSig...);
//  3. did an update that was marked "on trial" ever become the running build
//     (updateFromTag / updateNeverSwitched);
//  4. are the passwords in secrets.h still the example's (secretIsExample).
//
// Functions here, not in the sketch, so tools/guard_test.cpp runs them on a PC.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

// ---- 1. Is this file the main board's firmware? ----
// The web page took any file the chip would start: a helper board's build or
// a bench sketch (the Bluetooth board is the same chip) was installed and
// started, and such a sketch has no web page and no update check, so only USB
// got the board back. The chip's own header cannot tell them apart (every
// Arduino build carries the same project name), so the file is searched for a
// line of text only this firmware has, while it is written. Two are accepted:
// FW_MARK, printed at start-up by every build from here on, and FW_MARK_OLD,
// a line of the web page's upload that every build with a web page has had
// since Nov 2026, so the build before this one can still be put back.
// (Changing either text refuses builds that have the old wording.)
constexpr char FW_MARK[]     = "AirWatch main board firmware";
constexpr char FW_MARK_OLD[] = "[WEB] firmware installed, rebooting";

// Finds one text in a file that arrives in pieces (the text may lie across two).
class MarkScan {
 public:
  explicit MarkScan(const char* needle) : needle_(needle), len_(strlen(needle)) {
    if (len_ > sizeof(fail_)) len_ = sizeof(fail_);
    // how far a failed match can fall back and still be inside the text
    size_t k = 0;
    if (len_) fail_[0] = 0;
    for (size_t i = 1; i < len_; ++i) {
      while (k && needle_[i] != needle_[k]) k = fail_[k - 1];
      if (needle_[i] == needle_[k]) ++k;
      fail_[i] = static_cast<uint8_t>(k);
    }
  }
  void reset() { at_ = 0; found_ = false; }
  void feed(const uint8_t* p, size_t n) {
    if (found_ || !len_) return;
    for (size_t i = 0; i < n; ++i) {
      const char c = static_cast<char>(p[i]);
      while (at_ && c != needle_[at_]) at_ = fail_[at_ - 1];
      if (c == needle_[at_]) ++at_;
      if (at_ == len_) { found_ = true; return; }
    }
  }
  bool found() const { return found_; }

 private:
  const char* needle_;
  size_t      len_, at_ = 0;
  bool        found_ = false;
  uint8_t     fail_[64];
};
static_assert(sizeof(FW_MARK) <= 64 && sizeof(FW_MARK_OLD) <= 64, "MarkScan holds 64 characters");

// ---- 2. The receiver's signature on an update ----
// An update came over plain HTTP with an MD5 from the same reply: whoever
// answered at the receiver's address could hand the board any firmware. The
// receiver now also sends HMAC-SHA256 over the image, as 64 hex digits:
//  - X-Sig, keyed with the upload token. A board without UPDATE_KEY checks
//    this one: a wrong one is refused, a missing one accepted (a receiver from
//    before this sends none). That catches a wrong or damaged build, but not
//    someone on the home network, who can read the token from any upload.
//  - X-Sig-Key, keyed with AIRWATCH_UPDATE_KEY when the receiver has one. A
//    board built with UPDATE_KEY in secrets.h (the same value) takes no update
//    without the right one. That key never travels, so it keeps that one out.
// Both are sent, so the build that brings UPDATE_KEY to a board (which still
// checks X-Sig) installs. Changing UPDATE_KEY later is not like that: a board
// with the old key refuses builds signed with the new one, and needs the new
// build once through its web page (or USB).
enum FwSig : uint8_t {
  FW_SIG_GOOD     = 0,
  FW_SIG_NOT_SENT = 1,       // no X-Sig in the reply
  FW_SIG_WRONG    = 2,       // sent, and not this image's under this key (or it could not be worked out here)
};
// mac: the 32 bytes worked out here, or nullptr when that failed. hex: X-Sig as sent.
inline FwSig fwSigCheck(const uint8_t* mac, const char* hex) {
  if (!hex || !hex[0]) return FW_SIG_NOT_SENT;
  if (!mac || strlen(hex) != 64) return FW_SIG_WRONG;
  unsigned diff = 0;                               // every digit looked at, whatever the first ones were
  for (size_t i = 0; i < 64; ++i) {
    const char c = hex[i];
    const int v = (c >= '0' && c <= '9') ? c - '0' : (c >= 'a' && c <= 'f') ? c - 'a' + 10
                : (c >= 'A' && c <= 'F') ? c - 'A' + 10 : -1;
    if (v < 0) return FW_SIG_WRONG;
    const unsigned want = (i & 1) ? (mac[i / 2] & 0x0Fu) : (mac[i / 2] >> 4);
    diff |= static_cast<unsigned>(v) ^ want;
  }
  return diff ? FW_SIG_WRONG : FW_SIG_GOOD;
}
// required: UPDATE_KEY is set.
inline bool fwSigAccept(FwSig s, bool required) {
  return s == FW_SIG_GOOD || (s == FW_SIG_NOT_SENT && !required);
}

#if defined(ARDUINO) && __has_include(<mbedtls/md.h>)
#include <mbedtls/md.h>
// HMAC-SHA256 as the image goes by. begin(), add() for every piece, end().
struct FwMac {
  mbedtls_md_context_t ctx;
  bool on = false;
  void begin(const char* key) {
    mbedtls_md_init(&ctx);
    const mbedtls_md_info_t* info = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
    on = info && mbedtls_md_setup(&ctx, info, 1) == 0 &&
         mbedtls_md_hmac_starts(&ctx, reinterpret_cast<const unsigned char*>(key), strlen(key)) == 0;
    if (!on) mbedtls_md_free(&ctx);
  }
  void add(const uint8_t* p, size_t n) {
    if (on && n && mbedtls_md_hmac_update(&ctx, p, n) != 0) { mbedtls_md_free(&ctx); on = false; }
  }
  void drop() {                                    // the image did not arrive whole: nothing to check
    if (on) mbedtls_md_free(&ctx);
    on = false;
  }
  // false: it could not be worked out (out is not valid)
  bool end(uint8_t out[32]) {
    if (!on) return false;
    const bool ok = mbedtls_md_hmac_finish(&ctx, out) == 0;
    mbedtls_md_free(&ctx);
    on = false;
    return ok;
  }
};
#endif

// ---- 3. Did the update on trial ever start? ----
// A new build is "on trial" (crashes counted, undone after three) from a note
// the installing build leaves. The note was written after the step that makes
// the new build the one to start: power going between the two left a new
// build with no guard at all. Written before that step instead, it can also
// outlive an install that never finished (power going a moment earlier), and
// then the OLD build would find it at its next start and put itself on trial.
// So the note says who wrote it: the installing build's name and where it
// runs from. A build that finds its own name and place in it is the one that
// was installing, not a new one: the note is dropped.
inline void updateFromTag(char* out, size_t outLen, const char* build, uint32_t runningAt) {
  snprintf(out, outLen, "%s@%lx", build, static_cast<unsigned long>(runningAt));
}
// from: the note's tag ("" in a note written by a build from before this).
inline bool updateNeverSwitched(const char* from, const char* build, uint32_t runningAt) {
  if (!from || !from[0] || !runningAt) return false;
  char mine[80];
  updateFromTag(mine, sizeof(mine), build, runningAt);
  return strcmp(from, mine) == 0;
}

// ---- 4. Passwords still the example's? ----
// secrets.example.h copied to secrets.h and built as it is gave a board whose
// own Wi-Fi network and web page (with firmware upload) open with passwords
// anyone can read in the repository. With one of them still in place the
// board does not open its network, and says so at every start.
// (tools/guard_test.cpp reads secrets.example.h: a new example value there
// that is not listed here fails the test.)
inline bool secretIsExample(const char* v) {
  static const char* const examples[] = {
    "change me please", "road password", "my wifi password", "a long random string",
    "another long random string",
  };
  if (!v) return false;
  for (const char* e : examples)
    if (strcmp(v, e) == 0) return true;
  return false;
}
