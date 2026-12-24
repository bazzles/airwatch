// Checks before a firmware file is taken (airwatch_v2/airwatch_guard.h), on a PC: the board's own code.
//   g++ -std=c++17 -O1 -Wall -Wextra -fsanitize=address,undefined -o /tmp/guard_test tools/guard_test.cpp && /tmp/guard_test
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
#include "../airwatch_v2/airwatch_guard.h"
#include "../airwatch_v2/secrets.example.h"   // the example's passwords must all be known as examples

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

  // ---- 3. the note of an update on trial ----
  char tag[80];
  updateFromTag(tag, sizeof(tag), "abc1234.beef", 0x10000);
  check(std::string(tag) == "abc1234.beef@10000", "the note says who wrote it");
  // power went before the new build became the one to start: the installing build finds its own note
  check(updateNeverSwitched(tag, "abc1234.beef", 0x10000), "the installing build is not on trial");
  // the new build, in the other slot
  check(!updateNeverSwitched(tag, "def5678.beef", 0x210000), "the new build is");
  // the same build installed again (two "dev" builds): the other slot, so still on trial
  check(!updateNeverSwitched(tag, "abc1234.beef", 0x210000), "the same name in the other slot is a new build");
  // a note left behind by a detour over an older firmware, then another build into the same slot
  check(!updateNeverSwitched(tag, "def5678.beef", 0x10000), "another build in the same slot is a new build");
  // a note from a build before this (no tag), or the running slot not known: as before, on trial
  check(!updateNeverSwitched("", "abc1234.beef", 0x10000) && !updateNeverSwitched(nullptr, "abc1234.beef", 0x10000) &&
        !updateNeverSwitched(tag, "abc1234.beef", 0), "no tag, or slot not known: on trial");
  {
    const std::string longest(39, 'x');                        // updateBadBuild holds 39 characters
    char full[80];
    updateFromTag(full, sizeof(full), longest.c_str(), 0x7F0000);
    check(updateNeverSwitched(full, longest.c_str(), 0x7F0000), "the longest build name fits");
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
  std::printf("update signature: right, wrong, cut, missing; required only with UPDATE_KEY\n");
  std::printf("update on trial: the installing build is not taken for the new one\n");
  std::printf("example passwords: every one in secrets.example.h is known\n");
  return 0;
}
