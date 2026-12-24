// Room on the log partition and the full record's "gone" test
// (airwatch_v2/airwatch_room.h) on a PC.
//   g++ -std=c++17 -O1 -Wall -Wextra -fsanitize=address,undefined -o /tmp/room_test tools/room_test.cpp && /tmp/room_test
#include <cstdio>
#include "../airwatch_v2/airwatch_room.h"

static int wrong = 0;
static void check(long long got, long long want, const char* what) {
  if (got != want) { ++wrong; std::printf("WRONG: %s: got %lld, want %lld\n", what, got, want); }
}

int main() {
  constexpr size_t KB = 1024, RESERVE = 256 * KB;      // MARK_LOG_RESERVE_BYTES
  // partition, free when samples stop, when the full record stops
  const size_t cases[][3] = {
    {3968 * KB, 1248 * KB, 992 * KB},                  // partitions.csv
    {2048 * KB, 768 * KB, 512 * KB},                   // from here down: as before
    {1408 * KB, 768 * KB, 512 * KB},
  };
  for (const auto& c : cases) {
    check(samplesFloorBytes(c[0], RESERVE), c[1], "samples stop");
    check(seenFloorBytes(c[0], RESERVE), c[2], "the full record stops");
    check(samplesFloorBytes(c[0], RESERVE) < c[0], true, "samples have some room");
  }
  constexpr uint32_t W = 30000;                        // MARK_WINDOW_MS
  check(heardLongAgo(600000, 600000 - W, W), true, "silent for the window");
  check(heardLongAgo(600000, 600000 - W + 1, W), false, "not quite");
  check(heardLongAgo(600000, 600120, W), false, "heard after this now was taken");
  check(heardLongAgo(10, 0xFFFFFFF0u, W), false, "across the 49-day wrap: just heard");
  check(heardLongAgo(W, 0xFFFFFFF0u, W), true, "across the wrap: gone");
  check(logMayErase(false, 1), true, "a new board: prepared on first use");
  check(logMayErase(true, 1), false, "one bad start: the logs are kept");
  check(logMayErase(true, LOG_ERASE_AFTER_STARTS - 1), false, "still kept");
  check(logMayErase(true, LOG_ERASE_AFTER_STARTS), true, "broken for good: started again");
  if (wrong) { std::printf("%d wrong\n", wrong); return 1; }
  std::puts("log room and the full record's gone test: every case right");
  return 0;
}
