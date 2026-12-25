// The drive number (airwatch_v2/airwatch_drive.h), on a PC: the board's own code.
//   g++ -std=c++17 -O1 -Wall -Wextra -fsanitize=address,undefined -o /tmp/drive_test tools/drive_test.cpp && /tmp/drive_test
#include <cstdio>
#include "../airwatch_v2/airwatch_drive.h"

static int wrong = 0;
static void check(uint32_t got, uint32_t want, const char* what) {
  if (got != want) { ++wrong; std::printf("WRONG: %s: got %u, want %u\n", what, got, want); }
}

// What the receiver files a record under (remap_drives in server/receiver.py,
// which server/test_smoke.py holds to the same numbers). low 0: sent without a range.
static uint32_t receiverFiles(uint32_t n, uint32_t low, uint32_t was, uint32_t now) {
  if (!was || !now) return n;
  if (n == was) return now;
  if (low && low <= n && n < was && now > was - low) return now - (was - n);
  return n;
}

int main() {
  const uint32_t T = 1766400000;                     // a December 2026 evening
  uint32_t last = 0, at = 0;
  check(parseDriveReply("last=240 at=1766390000\n", last, at), 1, "reply read");
  check(last, 240, "last"); check(at, 1766390000, "at");
  check(parseDriveReply("<html>404</html>", last, at), 0, "not a reply");
  check(parseDriveReply(nullptr, last, at), 0, "no reply");

  check(driveNumberAfter(1, 240, T - 86400, T), 241, "a new board, first drive");
  check(driveNumberAfter(1, 240, T - 86400, 0), 241, "a new board, no clock yet");
  check(driveNumberAfter(241, 240, T - 86400, T), 0, "the next drive as usual");
  check(driveNumberAfter(300, 240, T - 86400, T), 0, "ahead of the receiver: never back");
  check(driveNumberAfter(241, 241, T + 600, T), 0, "home twice in one drive: its own uploads");
  check(driveNumberAfter(241, 241, T - 3600, T), 242, "that number came before this drive began");
  check(driveNumberAfter(241, 241, T - 30, T), 0, "within the minute's margin");
  check(driveNumberAfter(241, 241, T - 3600, 0), 0, "same number, no clock: left alone");
  check(driveNumberAfter(5, 0, 0, T), 0, "a receiver with no drives yet");
  check(driveNumberAfter(5, 0xFFFFFFFFu, 0, T), 0, "a nonsense reply");
  // what the uploads say about records written before the number changed
  uint32_t was = 0, now = 0;
  check(parseDriveMap("1 241\n", was, now) && was == 1 && now == 241, 1, "the saved change is read back");
  check(parseDriveMap("", was, now), 0, "an empty file: nothing to say");
  check(parseDriveMap("241", was, now), 0, "half a line (power cut while saving)");
  check(parseDriveMap("0 241", was, now), 0, "no drive 0");
  check(parseDriveMap("241 241", was, now), 0, "no change is no change");
  check(parseDriveMap(nullptr, was, now), 0, "no text");
  // A board that counted several drives before it first reached the receiver:
  // all of them are renumbered, in order, to numbers the receiver does not have.
  {
    // erased board: drive 1 out, a failed join restarted it (drive 2); the receiver's last is 240
    const uint32_t low = driveRangeLow(1, 2), next = driveNumberAfter(2, 240, T - 86400, T);
    const uint32_t to = driveRangeNow(next, 2, low);
    check(low, 1, "the range starts at the first drive with records");
    check(to, 242, "this drive's number leaves room for the one before it");
    check(receiverFiles(1, low, 2, to), 241, "the drive before goes after the receiver's last");
    check(receiverFiles(2, low, 2, to), 242, "this drive");
    check(receiverFiles(3, low, 2, to), 3, "a number outside the range is left alone");
    check(receiverFiles(242, low, 2, to), 242, "what is written after the change keeps its number");
    // five drives away from home on a new board: none lands on a drive the receiver has
    const uint32_t to5 = driveRangeNow(driveNumberAfter(5, 240, T - 86400, T), 5, 1);
    for (uint32_t n = 1; n <= 5; ++n) check(receiverFiles(n, 1, 5, to5), 240 + n, "five drives, in order, all new");
    // a receiver from before ranges reads was/now only: this drive still gets a new number
    check(receiverFiles(5, 0, 5, to5), 245, "an older receiver: this drive renumbered as before");
    check(receiverFiles(4, 0, 5, to5), 4, "... and the earlier ones as before");
  }
  check(driveRangeLow(0, 7), 7, "no range kept: this drive only");
  check(driveRangeLow(9, 7), 7, "a range that starts after this drive: this drive only");
  check(driveRangeLow(7, 7), 7, "one drive");
  check(driveRangeLow(1, 5000), 5000, "a range too wide to believe (number set by hand): this drive only");
  check(driveRangeNow(241, 7, 0), 241, "no range: the first free number, as before");
  uint32_t low = 0;
  check(parseDriveMap("2 242 1\n", was, now, low) && was == 2 && now == 242 && low == 1, 1, "the range is read back");
  check(parseDriveMap("1 241\n", was, now, low) && was == 1 && now == 241 && low == 1, 1, "a file from before ranges");
  check(parseDriveMap("2 242 0", was, now, low) && low == 2, 1, "no drive 0 in a range");
  check(parseDriveMap("2 242 9", was, now, low) && low == 2, 1, "a range that starts after it ends");
  check(parseDriveMap("9 3 1", was, now, low) && low == 9, 1, "a range that would go below drive 1");
  check(parseDriveMap("241 241 1", was, now, low), 0, "no change is no change, with a range too");
  check(parseDriveMap("", was, now, low), 0, "an empty file, with a range too");
  check(parseDriveMap(nullptr, was, now, low), 0, "no text, with a range too");
  // The change is forgotten only when nothing under the old number is left.
  check(driveAllSent(true, false, false, false), 1, "everything went");
  check(driveAllSent(false, false, false, false), 0, "a main log did not go");
  check(driveAllSent(true, true, false, false), 0, "the full record is still on the board");
  check(driveAllSent(true, false, true, false), 0, "the crash history or home log did not go (or could not be set aside)");
  check(driveAllSent(true, false, false, true), 0, "a copy of either is still waiting");
  if (wrong) { std::printf("%d wrong\n", wrong); return 1; }
  std::printf("drive number: a new or erased board carries on after the receiver's last drive; every case right\n");
  return 0;
}
