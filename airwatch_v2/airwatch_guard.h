// Checks before the main board takes a firmware file, and before it opens its
// own Wi-Fi network:
//  1. is an uploaded file this board's firmware at all (MarkScan);
//  2. does an update from the receiver carry the right signature (fwSig...);
//  3. did an update that was marked "on trial" ever become the running build
//     (updateFromTag / updateNeverSwitched), and what the installing build's
//     own trial was (updateWasText / updateCutOffPutsBack), and whether the
//     build to go back to ever ran (updateOtherIsUntried);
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
// receiver now also sends HMAC-SHA256, as 64 hex digits:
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
//
// What is signed: one line saying what the image is for, then the image. The
// first signature was over the image alone, so every image the receiver had
// ever sent stayed good for every other request: a recorded Bluetooth-board
// build (the same chip) could be handed to the main board in answer to its
// own check, or an older build, or another car's. The line names the board,
// its chip, the car, a number the board made up for this one request (n= in
// its request, so an answer recorded earlier fits no later request) and the
// build's name. The board makes the line from what it asked for and the
// receiver from what it was asked (firmware_sig_what in server/receiver.py:
// the two must give the same bytes; both tests hold the same example).
constexpr size_t FW_SIG_WHAT_MAX = 160;

// A car's name as the receiver files it (car_key in server/receiver.py):
// small letters, digits, _ and -, 24 at most.
inline void fwCarKey(char* out, size_t outLen, const char* car) {
  size_t n = 0;
  if (!outLen) return;
  for (const char* p = car ? car : ""; *p && n + 1 < outLen && n < 24; ++p) {
    char c = *p;
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-') out[n++] = c;
  }
  out[n] = '\0';
}
// board: "main", "bt" or "c5". chip: "s3", "c3", "c6" or "c5". car: CAR_NAME
// ("" for a helper's build: those are not per car). nonce: as sent in n=.
// build: X-Build of the reply. false: it does not fit (nothing is signed so).
inline bool fwSigWhat(char* out, size_t outLen, const char* board, const char* chip, const char* car,
                      const char* nonce, const char* build) {
  char key[25];
  fwCarKey(key, sizeof(key), car);
  const int n = snprintf(out, outLen, "AirWatch update|%s|%s|%s|%s|%s\n", board, chip, key, nonce, build);
  return n > 0 && static_cast<size_t>(n) < outLen;
}
// The number made up for one request, as 16 hex digits.
inline void fwNonceText(char out[17], uint32_t a, uint32_t b) {
  snprintf(out, 17, "%08lx%08lx", static_cast<unsigned long>(a), static_cast<unsigned long>(b));
}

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

// On the board, and on a PC that has mbedtls (the board's own library), so
// tools/guard_test.cpp runs this very code against known answers: it was
// built for the board only, and a mistake here would have refused every
// update on a board with UPDATE_KEY with no test to show it.
#if __has_include(<mbedtls/md.h>)
#include <mbedtls/md.h>
#define AIRWATCH_HAVE_FWMAC 1
// HMAC-SHA256 as the image goes by. begin(), add() for every piece (the line
// from fwSigWhat first), end().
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
// So the note says who wrote it: the installing build's name, where it runs
// from, and the chip's two counters of "which slot starts" as they stood
// (one of them goes up every time another slot is made the one to start). A
// build that finds its own name and place AND both counters unchanged is the
// one that was installing, and nothing was ever switched: the note is dropped.
//
// Name and place alone were not enough. A build from before this neither
// reads nor removes the note. Put back through the web page, it left the note
// in place, updated to the same new build again at its next arrival (into the
// same slot), and that build then found its own name and place in the old
// note and took itself off trial: a fresh install with no crash guard and no
// must-reach-home check. Two switches lie between, so the counters differ.
// (Power going in the middle of the switch itself can leave a counter changed
// and the old build starting: it is then on trial for nothing, which is the
// safe side.)
struct UpdateSwitches {
  bool     known = false;        // the counters could be read
  uint32_t a = 0, b = 0;
};
inline void updateFromTag(char* out, size_t outLen, const char* build, uint32_t runningAt, const UpdateSwitches& sw) {
  snprintf(out, outLen, "%s@%lx#%lx.%lx", build, static_cast<unsigned long>(runningAt),
           static_cast<unsigned long>(sw.a), static_cast<unsigned long>(sw.b));
}
// from: the note's tag ("" in a note written by a build from before this).
inline bool updateNeverSwitched(const char* from, const char* build, uint32_t runningAt, const UpdateSwitches& sw) {
  if (!from || !from[0] || !runningAt || !sw.known) return false;
  char mine[96];
  updateFromTag(mine, sizeof(mine), build, runningAt, sw);
  return strcmp(from, mine) == 0;
}

// What the installing build was itself, when it wrote that note.
// The note goes over the installing build's own trial notes (pending, crashes,
// unproven, arrivals, starts), and what they were was kept in memory only, for
// an install that fails while the board keeps running. Power going before the
// new build was in place started the same build again, the note was dropped as
// above, and with it went that build's own trial: a build still inside its
// crash check, or one that had not reached the receiver yet, was from then on
// never undone, however often it crashed or failed to get home. (A build is
// normally still inside its crash check when it arrives home and finds the
// next one, so the installing build being on trial is the usual case there.)
// So the installing build, when it is on trial, also writes down what its own
// notes were, with the image they belong to, in one piece of text; the start
// that drops the note puts them back.
//
// With the image, because the notes are only this build's while this image is
// the one running: flashed over USB after the cut, a build of the same name in
// the same slot would otherwise take over the counts of the one before it
// (what the image note exists to stop, entryTrialNotes in airwatch_entry.h).
struct UpdateTrialWas {
  bool     pending = false, unproven = false;
  uint8_t  crashes = 0, arrivals = 0;
  uint16_t boots = 0;
};
constexpr size_t UPDATE_WAS_TEXT = 48;       // 16 hex digits of the image, five small numbers
// The text to keep, or false (out = "") when there is nothing to keep: the
// build was not on trial, or it is not known which image its notes are for.
inline bool updateWasText(char* out, size_t outLen, const char* img, const UpdateTrialWas& w) {
  if (outLen) out[0] = '\0';
  if (!img || !img[0] || strchr(img, ':') || !(w.pending || w.unproven)) return false;
  const int n = snprintf(out, outLen, "%s:%u:%u:%u:%u:%u", img, w.pending ? 1u : 0u, static_cast<unsigned>(w.crashes),
                         w.unproven ? 1u : 0u, static_cast<unsigned>(w.arrivals), static_cast<unsigned>(w.boots));
  if (n > 0 && static_cast<size_t>(n) < outLen) return true;
  if (outLen) out[0] = '\0';
  return false;
}
// The start that finds its own note with nothing switched: what its trial
// notes are to be. saved: the text kept above ("" or nullptr when none was).
// mine: the running image's text (entryImageText; "" when not known).
// Kept for this very image: as they were. Anything else (none kept, another
// image's, text that does not read as written above): nothing on trial, which
// is right for a build that was not on trial when it began the install.
// The crash count comes back as it was: a start that is itself a crash is
// counted by the caller afterwards, as at any start of a build on trial.
inline UpdateTrialWas updateCutOffPutsBack(const char* saved, const char* mine) {
  const UpdateTrialWas none;
  if (!saved || !mine || !mine[0]) return none;
  const size_t n = strlen(mine);
  if (strncmp(saved, mine, n) != 0 || saved[n] != ':') return none;
  unsigned v[5] = {0, 0, 0, 0, 0};
  const char* p = saved + n;
  for (int i = 0; i < 5; ++i) {
    if (*p != ':') return none;
    ++p;
    if (*p < '0' || *p > '9') return none;
    for (; *p >= '0' && *p <= '9'; ++p) {
      v[i] = v[i] * 10 + static_cast<unsigned>(*p - '0');
      if (v[i] > 0xFFFFu) return none;
    }
  }
  if (*p || v[0] > 1 || v[1] > 0xFF || v[2] > 1 || v[3] > 0xFF) return none;
  UpdateTrialWas w;
  w.pending  = v[0] == 1;
  w.crashes  = static_cast<uint8_t>(v[1]);
  w.unproven = v[2] == 1;
  w.arrivals = static_cast<uint8_t>(v[3]);
  w.boots    = static_cast<uint16_t>(v[4]);
  return (w.pending || w.unproven) ? w : none;
}

// And what is in the other slot after such a cut.
// Both ways back (three crashes on trial, or never reaching the receiver) take
// the other slot to hold "the previous firmware": a build that ran here before
// this one, so it is started with nothing on trial. After a cut-off install
// that is no longer so: the update was written there whole and never started.
// A build whose trial was put back as above, and then failed, "went back" to
// that update: a build that had never run, started with no crash check and no
// must-reach-home check, and so never undone, with a build that starts still
// in the other slot.
// So the start that finds the cut also writes down which image now lies in the
// other slot ("untried"), and the ways back ask here. When that image is the
// one to go back to, it is started as an update is: on trial, with the build
// that leaves as its way back. The note names the image, so it stops counting
// by itself once another install has written over that slot, and the image
// removes it at its own first start (it is no longer untried then).
// note: the text kept ("" or nullptr when none). target: the text of the
// image in the other slot ("" when it cannot be read).
inline bool updateOtherIsUntried(const char* note, const char* target) {
  return note && note[0] && target && target[0] && strcmp(note, target) == 0;
}
// The trial notes the build gone back to starts with. untried: as above.
// homeCheck: this build has the must-reach-home check at all (AUTO_UPLOAD).
// Not untried: nothing on trial, the previous firmware as it always was.
inline UpdateTrialWas updateGoBackStartsWith(bool untried, bool homeCheck) {
  UpdateTrialWas w;                    // every count from nothing
  w.pending  = untried;
  w.unproven = untried && homeCheck;
  return w;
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
