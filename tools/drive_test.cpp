// The drive number (airwatch_v2/airwatch_drive.h), on a PC: the board's own code.
//   g++ -std=c++17 -O1 -Wall -Wextra -fsanitize=address,undefined -o /tmp/drive_test tools/drive_test.cpp && /tmp/drive_test
#include <cstdio>
#include "../airwatch_v2/airwatch_drive.h"

static int wrong = 0;
static void check(uint32_t got, uint32_t want, const char* what) {
  if (got != want) { ++wrong; std::printf("WRONG: %s: got %u, want %u\n", what, got, want); }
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
  if (wrong) { std::printf("%d wrong\n", wrong); return 1; }
  std::printf("drive number: a new or erased board carries on after the receiver's last drive; every case right\n");
  return 0;
}
