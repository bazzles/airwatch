// Checks before a firmware file is taken (airwatch_v2/airwatch_guard.h), on a PC: the board's own code.
//   g++ -std=c++17 -O1 -Wall -Wextra -fsanitize=address,undefined -o /tmp/guard_test tools/guard_test.cpp && /tmp/guard_test
// With mbedtls (the board's own library) installed, add -DGUARD_NEED_MAC ... -lmbedcrypto: the board's
// HMAC code (FwMac) is then run against known answers too. Without it that part is left out and said so;
// GUARD_NEED_MAC makes a missing library an error (the CI step), so it cannot be left out unnoticed.
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
#include "../airwatch_v2/airwatch_guard.h"
#include "../airwatch_v2/secrets.example.h"   // the example's passwords must all be known as examples
#if defined(GUARD_NEED_MAC) && !defined(AIRWATCH_HAVE_FWMAC)
#error "GUARD_NEED_MAC: mbedtls/md.h was not found (install libmbedtls-dev, or add -I for it)"
#endif

static int wrong = 0;
static void check(bool ok, const char* what) {
  if (!ok) { ++wrong; std::printf("WRONG: %s\n", what); }
}

// The file in pieces of `piece` bytes: is the text found?
static bool scan(const std::vector<uint8_t>& file, const char* needle, size_t piece) {
  MarkScan s(needle);
  for (size_t i = 0; i < file.size(); i += piece)
    s.feed(file.data() + i, std::min(piece, file.size() - i));
  return s.found();
}

#ifdef AIRWATCH_HAVE_FWMAC
// The board's HMAC over `data` given in pieces of `piece` bytes, as 64 hex digits ("" = it failed).
static std::string macHex(const char* key, const std::string& data, size_t piece) {
  FwMac m;
  m.begin(key);
  for (size_t i = 0; i < data.size(); i += piece)
    m.add(reinterpret_cast<const uint8_t*>(data.data()) + i, std::min(piece, data.size() - i));
  uint8_t out[32];
  if (!m.end(out)) return "";
  char hex[65];
  for (int i = 0; i < 32; ++i) snprintf(hex + 2 * i, 3, "%02x", out[i]);
  return hex;
}
#endif

int main() {
  // ---- 1. the main board's firmware, and files that are not ----
  srand(5);
  std::vector<uint8_t> image(200000);
  for (auto& b : image) b = static_cast<uint8_t>(rand());
  image[0] = 0xE9;
  const std::vector<uint8_t> helper = image;                  // the same chip, another sketch: no such text
  const size_t at = 123456;
  memcpy(image.data() + at, FW_MARK, sizeof(FW_MARK));
  std::vector<uint8_t> older = helper;
  memcpy(older.data() + 777, FW_MARK_OLD, sizeof(FW_MARK_OLD));
  for (size_t piece : {size_t(1), size_t(7), size_t(1436), size_t(1460), size_t(4096), image.size()}) {
    check(scan(image, FW_MARK, piece), "this firmware's text is found, whatever the pieces");
    check(!scan(helper, FW_MARK, piece) && !scan(helper, FW_MARK_OLD, piece), "a helper's file has neither text");
    check(scan(older, FW_MARK_OLD, piece) && !scan(older, FW_MARK, piece), "the build before this one: the older text");
  }
  // the text across the join of two pieces, at every split
  for (size_t split = 1; split < sizeof(FW_MARK) - 1; ++split) {
    MarkScan s(FW_MARK);
    s.feed(image.data(), at + split);
    check(!s.found(), "not found before all of it has arrived");
    s.feed(image.data() + at + split, image.size() - at - split);
    check(s.found(), "found across two pieces");
  }
  {
    // a start of the text, then the text: the first try must not hide the second
    const std::string twice = std::string(FW_MARK, 9) + FW_MARK;
    MarkScan s(FW_MARK);
    s.feed(reinterpret_cast<const uint8_t*>(twice.data()), twice.size());
    check(s.found(), "found after a false start");
    MarkScan r("aab");
    r.feed(reinterpret_cast<const uint8_t*>("aaab"), 4);
    check(r.found(), "a text that overlaps itself");
    r.reset();
    check(!r.found(), "reset for the next file");
    r.feed(reinterpret_cast<const uint8_t*>("ab"), 2);
    check(!r.found(), "nothing left over from the last file");
    // cut short of the last letter: not the text
    MarkScan c(FW_MARK);
    c.feed(reinterpret_cast<const uint8_t*>(FW_MARK), sizeof(FW_MARK) - 2);
    check(!c.found(), "all but the last letter is not the text");
    MarkScan e("");
    e.feed(image.data(), 100);
    check(!e.found(), "an empty text is never found");
  }

  // ---- 2. the receiver's signature ----
  uint8_t mac[32];
  for (int i = 0; i < 32; ++i) mac[i] = static_cast<uint8_t>(i * 9 + 1);
  char hex[65], upper[65];
  for (int i = 0; i < 32; ++i) { snprintf(hex + 2 * i, 3, "%02x", mac[i]); snprintf(upper + 2 * i, 3, "%02X", mac[i]); }
  check(fwSigCheck(mac, hex) == FW_SIG_GOOD && fwSigCheck(mac, upper) == FW_SIG_GOOD, "the right signature, either case");
  check(fwSigCheck(mac, "") == FW_SIG_NOT_SENT && fwSigCheck(mac, nullptr) == FW_SIG_NOT_SENT, "none sent");
  check(fwSigCheck(nullptr, "") == FW_SIG_NOT_SENT, "none sent and none worked out: still 'none sent'");
  check(fwSigCheck(nullptr, hex) == FW_SIG_WRONG, "sent, but it could not be worked out here: not accepted as good");
  for (int i = 0; i < 64; ++i) {                              // any one digit changed
    char bad[65];
    memcpy(bad, hex, 65);
    bad[i] = (bad[i] == '0') ? '1' : '0';
    check(fwSigCheck(mac, bad) == FW_SIG_WRONG, "one digit wrong");
  }
  {
    char cut[65], junk[65], longer[67];
    memcpy(cut, hex, 65); cut[63] = '\0';
    memcpy(junk, hex, 65); junk[10] = 'g';
    snprintf(longer, sizeof(longer), "%s0", hex);
    check(fwSigCheck(mac, cut) == FW_SIG_WRONG && fwSigCheck(mac, junk) == FW_SIG_WRONG &&
          fwSigCheck(mac, longer) == FW_SIG_WRONG, "too short, too long, not hex");
  }
  check(fwSigAccept(FW_SIG_GOOD, true) && fwSigAccept(FW_SIG_GOOD, false), "a good one is taken");
  check(!fwSigAccept(FW_SIG_WRONG, true) && !fwSigAccept(FW_SIG_WRONG, false), "a wrong one never");
  check(fwSigAccept(FW_SIG_NOT_SENT, false), "none, and no UPDATE_KEY: an older receiver still updates the board");
  check(!fwSigAccept(FW_SIG_NOT_SENT, true), "none, with UPDATE_KEY set: refused");

  // what is signed in front of the image: the same example as server/test_smoke.py (firmware_sig_what)
  char what[FW_SIG_WHAT_MAX], other[FW_SIG_WHAT_MAX];
  check(fwSigWhat(what, sizeof(what), "main", "s3", "Truck-2", "0123456789abcdef", "abc1234.beef") &&
        std::string(what) == "AirWatch update|main|s3|truck-2|0123456789abcdef|abc1234.beef\n",
        "the line that is signed: board, chip, car, the request's number, build");
  check(fwSigWhat(other, sizeof(other), "bt", "s3", "", "0123456789abcdef", "abc1234.beef") &&
        std::string(other) == "AirWatch update|bt|s3||0123456789abcdef|abc1234.beef\n" && std::string(other) != what,
        "a helper's build is signed as a helper's");
  {
    char car[25];
    fwCarKey(car, sizeof(car), " My Truck_2-b! ");
    check(std::string(car) == "mytruck_2-b", "a car's name as the receiver files it");
    fwCarKey(car, sizeof(car), "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123");
    check(std::string(car) == "abcdefghijklmnopqrstuvwx", "24 characters at most");
    fwCarKey(car, sizeof(car), nullptr);
    check(car[0] == '\0', "no car");
    char tiny[4];
    fwCarKey(tiny, sizeof(tiny), "abcdef");
    check(std::string(tiny) == "abc", "never past the end of what it is given");
    const std::string longBuild(200, 'b');
    check(!fwSigWhat(what, sizeof(what), "main", "s3", "", "0123456789abcdef", longBuild.c_str()),
          "a line that does not fit is not signed cut short");
    const std::string fits(FW_SIG_WHAT_MAX - 1 - strlen("AirWatch update|main|s3||0123456789abcdef|\n"), 'b');
    check(fwSigWhat(what, sizeof(what), "main", "s3", "", "0123456789abcdef", fits.c_str()) &&
          strlen(what) == FW_SIG_WHAT_MAX - 1 && what[FW_SIG_WHAT_MAX - 2] == '\n', "the longest that fits, whole");
    check(!fwSigWhat(what, sizeof(what), "main", "s3", "", "0123456789abcdef", (fits + "b").c_str()), "one more does not");
    char n[17];
    fwNonceText(n, 0x1234ABCDu, 0x5u);
    check(std::string(n) == "1234abcd00000005", "the request's number: 16 hex digits, small letters");
  }
#ifdef AIRWATCH_HAVE_FWMAC
  // The board's own HMAC code, against RFC 4231 (test cases 1, 2 and 6: a key longer than a block).
  {
    const std::string c2 = "what do ya want for nothing?";
    for (size_t piece : {size_t(1), size_t(5), size_t(64), size_t(2048)})
      check(macHex("Jefe", c2, piece) == "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843",
            "RFC 4231 case 2 through the board's code, whatever the pieces");
    check(macHex(std::string(20, '\x0b').c_str(), "Hi There", 3) ==
          "b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32cff7", "RFC 4231 case 1");
    check(macHex(std::string(131, '\xaa').c_str(), "Test Using Larger Than Block-Size Key - Hash Key First", 7) ==
          "60e431591ee0b67f0d8a26aacbf5b77f8e0bc6213728c5140546040f0ee37f54", "RFC 4231 case 6");
    // the whole of it as the board does it: the line, then the image; the receiver's test has the same digits
    fwSigWhat(what, sizeof(what), "main", "s3", "Truck-2", "0123456789abcdef", "abc1234.beef");
    const std::string signedHex = macHex("Jefe", std::string(what) + c2, 9);
    check(signedHex == "d207a9f2c94ff9163c574032835c0501d5b7380de9e42e5f4da4188c08ed91fa",
          "line and image: the digits the receiver sends for the same");
    FwMac m;                                                    // and through to the check the board makes
    m.begin("Jefe");
    m.add(reinterpret_cast<const uint8_t*>(what), strlen(what));
    m.add(reinterpret_cast<const uint8_t*>(c2.data()), c2.size());
    uint8_t sum[32];
    check(m.end(sum) && fwSigCheck(sum, signedHex.c_str()) == FW_SIG_GOOD, "the receiver's digits pass the board's check");
    // the same image recorded for another board, car, request or build name: not this one's
    const char* args[][5] = {{"bt", "s3", "", "0123456789abcdef", "abc1234.beef"},
                             {"main", "s3", "car2", "0123456789abcdef", "abc1234.beef"},
                             {"main", "s3", "Truck-2", "0123456789abcdee", "abc1234.beef"},
                             {"main", "s3", "Truck-2", "0123456789abcdef", "abc1234.bee0"}};
    for (const auto& a : args) {
      fwSigWhat(other, sizeof(other), a[0], a[1], a[2], a[3], a[4]);
      const std::string theirs = macHex("Jefe", std::string(other) + c2, 2048);
      check(theirs.size() == 64 && fwSigCheck(sum, theirs.c_str()) == FW_SIG_WRONG,
            "an answer signed for another board, car, request or build is refused");
    }
    check(fwSigCheck(sum, macHex("Jefe", c2, 2048).c_str()) == FW_SIG_WRONG, "the image alone, as it was signed before");
    check(fwSigCheck(sum, macHex("jefe", std::string(what) + c2, 2048).c_str()) == FW_SIG_WRONG, "another key");
    FwMac d;                                                    // given up half-way, never begun: no answer, no leak
    d.begin("Jefe");
    d.add(sum, 32);
    d.drop();
    check(!d.end(sum), "a dropped sum gives no answer");
    FwMac never;
    never.add(sum, 32);
    check(!never.end(sum), "a sum never begun gives no answer");
  }
#endif

  // ---- 3. the note of an update on trial ----
  // slot A at 0x10000, slot B at 0x210000; the chip's two counters as they stand
  const UpdateSwitches atNote{true, 4, 3};
  char tag[96];
  updateFromTag(tag, sizeof(tag), "abc1234.beef", 0x10000, atNote);
  check(std::string(tag) == "abc1234.beef@10000#4.3", "the note says who wrote it, and how the counters stood");
  // power went before the new build became the one to start: the installing build finds its own note
  check(updateNeverSwitched(tag, "abc1234.beef", 0x10000, atNote), "the installing build is not on trial");
  // the new build, in the other slot (the switch moved a counter on)
  check(!updateNeverSwitched(tag, "def5678.beef", 0x210000, UpdateSwitches{true, 4, 5}), "the new build is");
  // the same build installed again (two "dev" builds): the other slot, so still on trial
  check(!updateNeverSwitched(tag, "abc1234.beef", 0x210000, UpdateSwitches{true, 4, 5}),
        "the same name in the other slot is a new build");
  // a note left behind by a detour over an older firmware, then another build into the same slot
  check(!updateNeverSwitched(tag, "def5678.beef", 0x10000, UpdateSwitches{true, 6, 5}),
        "another build in the same slot is a new build");
  // The detour with the SAME build: abc1234 in slot A puts the build before it back through the web page
  // (switch 1: slot B starts). That build is from before the note had a writer and leaves it lying. At its
  // next arrival it updates to abc1234 again, into slot A (switch 2). Same name, same slot as in the note:
  // it took itself off trial. Two switches lie between, so it is a new install, on trial.
  check(!updateNeverSwitched(tag, "abc1234.beef", 0x10000, UpdateSwitches{true, 6, 5}),
        "the same build put back into the same slot after a detour is on trial");
  // ... and by the tag as it was, name and slot only, it would not have been
  check(!updateNeverSwitched("abc1234.beef@10000", "abc1234.beef", 0x10000, UpdateSwitches{true, 6, 5}) &&
        !updateNeverSwitched("abc1234.beef@10000", "abc1234.beef", 0x10000, atNote),
        "a note in the earlier form (no counters) never takes a build off trial");
  // one counter moved is enough (either one), and counters that cannot be read prove nothing
  check(!updateNeverSwitched(tag, "abc1234.beef", 0x10000, UpdateSwitches{true, 5, 3}) &&
        !updateNeverSwitched(tag, "abc1234.beef", 0x10000, UpdateSwitches{true, 4, 5}) &&
        !updateNeverSwitched(tag, "abc1234.beef", 0x10000, UpdateSwitches{true, 3, 4}), "any change of the counters");
  check(!updateNeverSwitched(tag, "abc1234.beef", 0x10000, UpdateSwitches{false, 4, 3}) &&
        !updateNeverSwitched(tag, "abc1234.beef", 0x10000, UpdateSwitches{}), "counters not read: on trial");
  {
    // a board flashed by USB and never updated: both counters blank
    const UpdateSwitches blank{true, 0xFFFFFFFFu, 0xFFFFFFFFu};
    char first[96];
    updateFromTag(first, sizeof(first), "abc1234.beef", 0x10000, blank);
    check(updateNeverSwitched(first, "abc1234.beef", 0x10000, blank) &&
          !updateNeverSwitched(first, "abc1234.beef", 0x10000, UpdateSwitches{true, 1, 0xFFFFFFFFu}),
          "blank counters, and the first switch ever");
  }
  // a note from a build before this (no tag), or the running slot not known: as before, on trial
  check(!updateNeverSwitched("", "abc1234.beef", 0x10000, atNote) &&
        !updateNeverSwitched(nullptr, "abc1234.beef", 0x10000, atNote) &&
        !updateNeverSwitched(tag, "abc1234.beef", 0, atNote), "no tag, or slot not known: on trial");
  {
    const std::string longest(39, 'x');                        // updateBadBuild holds 39 characters
    const UpdateSwitches big{true, 0xFFFFFFFEu, 0xFFFFFFFDu};
    char full[96];
    updateFromTag(full, sizeof(full), longest.c_str(), 0x7F0000, big);
    check(strlen(full) == 39 + 1 + 6 + 1 + 8 + 1 + 8 && updateNeverSwitched(full, longest.c_str(), 0x7F0000, big) &&
          !updateNeverSwitched(full, longest.c_str(), 0x7F0000, UpdateSwitches{true, 0xFFFFFFFEu, 0xFFFFFFFCu}),
          "the longest build name fits, counters and all");
  }

  // ---- 3b. the installing build was on trial itself, and the power went ----
  {
    // Build abc1234 arrived by update and cannot reach the receiver: one arrival counted, one crash, 4 starts.
    // A fix is uploaded to it through the web page and the car is switched off before the new build is in place.
    const char* img = "00112233aabbccdd";
    UpdateTrialWas was;
    was.pending = true; was.crashes = 1; was.unproven = true; was.arrivals = 1; was.boots = 4;
    char text[UPDATE_WAS_TEXT];
    check(updateWasText(text, sizeof(text), img, was) && strcmp(text, "00112233aabbccdd:1:1:1:1:4") == 0,
          "a build on trial keeps what its notes were, with its image");
    const UpdateTrialWas back = updateCutOffPutsBack(text, img);
    check(back.pending && back.unproven && back.crashes == 1 && back.arrivals == 1 && back.boots == 4,
          "the same image starting again carries on with its own trial and its own counts");
    // flashed over USB after the cut, same name and slot: another image, so nothing of the old one's is taken over
    const UpdateTrialWas usb = updateCutOffPutsBack(text, "ffeeddccbbaa9988");
    check(!usb.pending && !usb.unproven && usb.crashes == 0 && usb.arrivals == 0 && usb.boots == 0,
          "another image inherits nothing");
    const UpdateTrialWas unknown = updateCutOffPutsBack(text, "");
    check(!unknown.pending && !unknown.unproven && !updateCutOffPutsBack(text, nullptr).pending,
          "the running image not known: nothing is put back");
    // an image whose text only begins the same
    check(!updateCutOffPutsBack(text, "00112233aabbccd").pending && !updateCutOffPutsBack(text, "00112233").unproven,
          "the whole image text has to match");

    // a build that was not on trial keeps nothing, and its cut-off install leaves nothing on trial (as before)
    UpdateTrialWas kept;
    kept.crashes = 2; kept.arrivals = 3; kept.boots = 9;      // counts left lying mean nothing without a trial
    char none[UPDATE_WAS_TEXT] = "x";
    check(!updateWasText(none, sizeof(none), img, kept) && none[0] == '\0', "not on trial: nothing kept");
    check(!updateCutOffPutsBack("", img).pending && !updateCutOffPutsBack(nullptr, img).unproven,
          "nothing kept: nothing on trial");
    // on trial with no image written down (no checksum in the image): cannot be tied to it, so not kept
    check(!updateWasText(none, sizeof(none), "", was) && !updateWasText(none, sizeof(none), nullptr, was) &&
          none[0] == '\0', "no image known: nothing kept");

    // only one of the two trials still running
    UpdateTrialWas crashOnly;
    crashOnly.pending = true; crashOnly.crashes = 2;
    check(updateWasText(text, sizeof(text), img, crashOnly), "crash check only: kept");
    const UpdateTrialWas c = updateCutOffPutsBack(text, img);
    check(c.pending && c.crashes == 2 && !c.unproven && c.arrivals == 0 && c.boots == 0, "crash check only: put back");
    UpdateTrialWas homeOnly;
    homeOnly.unproven = true; homeOnly.arrivals = 3; homeOnly.boots = 30;
    check(updateWasText(text, sizeof(text), img, homeOnly), "must-reach-home only: kept");
    const UpdateTrialWas h = updateCutOffPutsBack(text, img);
    check(!h.pending && h.crashes == 0 && h.unproven && h.arrivals == 3 && h.boots == 30,
          "must-reach-home only: put back");

    // the largest numbers fit, and a buffer too small keeps nothing rather than half
    UpdateTrialWas big;
    big.pending = big.unproven = true; big.crashes = 255; big.arrivals = 255; big.boots = 65535;
    check(updateWasText(text, sizeof(text), img, big) && strlen(text) == 16 + 1 + 1 + 4 + 2 + 4 + 6, "largest counts fit");
    const UpdateTrialWas b = updateCutOffPutsBack(text, img);
    check(b.pending && b.unproven && b.crashes == 255 && b.arrivals == 255 && b.boots == 65535, "largest counts read back");
    char small[20] = "x";
    check(!updateWasText(small, sizeof(small), img, big) && small[0] == '\0', "too small a buffer: nothing kept");

    // text that is not as written reads as nothing kept
    const char* const broken[] = {
      "00112233aabbccdd", "00112233aabbccdd:", "00112233aabbccdd:1:1:1:1", "00112233aabbccdd:1:1:1:1:",
      "00112233aabbccdd:1:1:1:1:4:7", "00112233aabbccdd:1:1:1:1:4 ", "00112233aabbccdd:2:1:1:1:4",
      "00112233aabbccdd:1:256:1:1:4", "00112233aabbccdd:1:1:1:256:4", "00112233aabbccdd:1:1:1:1:65536",
      "00112233aabbccdd:1:1:1:1:99999999999999999999", "00112233aabbccdd:1:-1:1:1:4", "00112233aabbccdd:1::1:1:4",
      "00112233aabbccdd:0:5:0:5:5", ":1:1:1:1:4",
    };
    for (const char* t : broken) {
      const UpdateTrialWas r = updateCutOffPutsBack(t, img);
      check(!r.pending && !r.unproven && r.crashes == 0 && r.arrivals == 0 && r.boots == 0, t);
    }
  }

  // ---- 3c. the build to go back to is the update that was cut off, and never ran ----
  {
    // Build abc1234 is on trial and cannot reach the receiver. A build is uploaded to it and the power goes
    // before the switch: abc1234 carries on with its trial, and the other slot now holds the upload, whole.
    const char* cutOff = "8899aabbccddeeff";               // the image written to the other slot
    check(updateOtherIsUntried(cutOff, cutOff), "the cut-off update in the other slot has never run");
    const UpdateTrialWas t = updateGoBackStartsWith(updateOtherIsUntried(cutOff, cutOff), true);
    check(t.pending && t.unproven && t.crashes == 0 && t.arrivals == 0 && t.boots == 0,
          "going back to it starts it as an update: both checks, every count from nothing");
    const UpdateTrialWas noHome = updateGoBackStartsWith(true, false);
    check(noHome.pending && !noHome.unproven, "a build without the must-reach-home check: the crash check alone");
    // no cut-off install: the other slot is the firmware from before, started with nothing on trial (as always)
    const UpdateTrialWas prev = updateGoBackStartsWith(updateOtherIsUntried("", "00112233aabbccdd"), true);
    check(!prev.pending && !prev.unproven && prev.crashes == 0 && prev.arrivals == 0 && prev.boots == 0,
          "the previous firmware starts with nothing on trial");
    check(!updateOtherIsUntried(nullptr, cutOff) && !updateOtherIsUntried("", cutOff), "no note: not untried");
    // a later install wrote another image over that slot: the old note says nothing about it
    check(!updateOtherIsUntried(cutOff, "00112233aabbccdd"), "another image in the slot: the note is not about it");
    check(!updateOtherIsUntried(cutOff, "8899aabbccddeef") && !updateOtherIsUntried("8899aabb", cutOff),
          "the whole image text has to match");
    // the slot cannot be read: nothing is taken for untried (there is nothing to go back to then anyway)
    check(!updateOtherIsUntried(cutOff, "") && !updateOtherIsUntried(cutOff, nullptr) && !updateOtherIsUntried("", ""),
          "the other slot not readable: not untried");
  }

  // ---- 4. the example's passwords ----
  check(secretIsExample(WEB_PASSWORD), "secrets.example.h WEB_PASSWORD is known as an example");
  check(secretIsExample(ROAD_AP_PASSWORD), "secrets.example.h ROAD_AP_PASSWORD is known as an example");
  check(secretIsExample(HOME_WIFI_PASSWORD), "secrets.example.h HOME_WIFI_PASSWORD is known as an example");
  check(secretIsExample("a long random string") && secretIsExample("another long random string"),
        "the example's upload token and update key");
  check(!secretIsExample("example-password") && !secretIsExample("") && !secretIsExample(nullptr) &&
        !secretIsExample("Change me please!") && !secretIsExample("road password 2"), "anything else is your own");

  if (wrong) { std::printf("%d wrong\n", wrong); return 1; }
  std::printf("uploaded files: this firmware's text found across any pieces, a helper's file has none\n");
  std::printf("update signature: right, wrong, cut, missing; required only with UPDATE_KEY; signed for one board, "
              "car and request\n");
#ifdef AIRWATCH_HAVE_FWMAC
  std::printf("update signature: the board's HMAC code gives RFC 4231's answers and the receiver's digits\n");
#else
  std::printf("update signature: the board's HMAC code NOT run (no mbedtls here; the CI step has it)\n");
#endif
  std::printf("update on trial: the installing build is not taken for the new one, nor a build put back for it\n");
  std::printf("update on trial: a build on trial that began an install the power cut off carries on with its own "
              "trial; another image inherits nothing\n");
  std::printf("example passwords: every one in secrets.example.h is known\n");
  return 0;
}
