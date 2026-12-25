// Saving what is still in range when the power may go (airwatch_v2/airwatch_checkpoint.h) on a PC.
//   g++ -std=c++17 -O1 -Wall -Wextra -fsanitize=address,undefined -o /tmp/checkpoint_test tools/checkpoint_test.cpp && /tmp/checkpoint_test
#include <cstdio>
#include "../airwatch_v2/airwatch_checkpoint.h"

static int wrong = 0;
static void check(bool got, bool want, const char* what) {
  if (got != want) { ++wrong; std::printf("WRONG: %s: got %d, want %d\n", what, got, want); }
}

// Plays an alert that began at t0 and stays in range, second by second, and
// returns how many lines it got up to `until`. stops: {from, to} pairs when the car stood still.
static int lines(uint32_t t0, uint32_t until, const uint32_t (*stops)[2], int nStops, uint32_t* firstAt = nullptr) {
  uint32_t lastAt = 0;
  int n = 0;
  for (uint32_t now = t0; now <= until; now += 1000) {
    uint32_t stopSince = 0;
    for (int i = 0; i < nStops; ++i)
      if (now >= stops[i][0] && now < stops[i][1]) stopSince = stops[i][0];
    if (checkpointDue(now, t0, lastAt, stopSince)) {
      if (!n && firstAt) *firstAt = now;
      lastAt = now;
      ++n;
    }
  }
  return n;
}

int main() {
  constexpr uint32_t S = 1000, T = 600 * S;
  // an alert while driving, no stop
  check(checkpointDue(T + 9 * S, T, 0, 0), false, "moving, 9 s old: not yet");
  check(checkpointDue(T + 10 * S, T, 0, 0), true, "moving, 10 s old: its first line");
  check(checkpointDue(T + 60 * S, T, T + 10 * S, 0), false, "50 s after the first: not yet");
  check(checkpointDue(T + 70 * S, T, T + 10 * S, 0), true, "a minute after the first");
  // pulling up next to it: saved 3 s into the stop, whatever its age
  check(checkpointDue(T + 4 * S, T, 0, T + 2 * S), false, "stopped 2 s");
  check(checkpointDue(T + 5 * S, T, 0, T + 2 * S), true, "stopped 3 s: saved before the key is turned");
  // it began while already parked: at once
  check(checkpointDue(T, T, 0, T - 60 * S), true, "an alert that begins while parked is saved at once");
  // a line, then a stop soon after: not twice within 20 s; a later stop: again
  check(checkpointDue(T + 20 * S, T, T + 10 * S, T + 15 * S), false, "a stop 10 s after its line");
  check(checkpointDue(T + 33 * S, T, T + 10 * S, T + 15 * S), true, "the same stop, 20 s after its line");
  check(checkpointDue(T + 40 * S, T, T + 30 * S, T + 5 * S), false, "a stop that began before its line: once per stop");
  // across the 49-day wrap of millis()
  const uint32_t W = 0xFFFFF000u;
  check(checkpointDue(W + 10 * S, W, 0, 0), true, "first line across the wrap");
  check(checkpointDue(W + 15 * S, W, W + 10 * S, W + 11 * S), false, "stopped across the wrap, too soon");
  check(checkpointDue(W + 40 * S, W, W + 10 * S, W + 11 * S), true, "stopped across the wrap");

  // parked beside a router for an hour: one every five minutes in the end, not one a minute
  const uint32_t parked[][2] = {{T, T + 3600 * S}};
  uint32_t first = 0;
  const int hour = lines(T + 30 * S, T + 3600 * S, parked, 1, &first);
  check(first == T + 30 * S, true, "parked: the first line at once");
  check(hour >= 12 && hour <= 16, true, "parked an hour: 12 to 16 lines");
  // followed for ten minutes through four red lights
  const uint32_t lights[][2] = {{T + 60 * S, T + 90 * S}, {T + 200 * S, T + 230 * S}, {T + 400 * S, T + 420 * S}, {T + 550 * S, T + 600 * S}};
  const int followed = lines(T, T + 600 * S, lights, 4);
  check(followed >= 5 && followed <= 9, true, "followed ten minutes: 5 to 9 lines");
  // the longest the newest line can be out of date at any moment of that drive: 5 minutes
  {
    uint32_t lastAt = 0, worst = 0;
    for (uint32_t now = T; now <= T + 600 * S; now += 1000) {
      uint32_t stopSince = 0;
      for (const auto& l : lights) if (now >= l[0] && now < l[1]) stopSince = l[0];
      if (checkpointDue(now, T, lastAt, stopSince)) lastAt = now;
      if (lastAt && now - lastAt > worst) worst = now - lastAt;
      // and never more than 3 s into a stop without a line newer than 20 s before it
      if (stopSince && now - stopSince >= CHECKPOINT_STOP_MS)
        check(lastAt != 0 && (static_cast<int32_t>(lastAt - stopSince) > 0 || stopSince - lastAt < CHECKPOINT_STOP_GAP_MS),
              true, "at every stop: a line from this stop, or one under 20 s older");
    }
    check(worst <= CHECKPOINT_GAP_MAX_MS, true, "never more than 5 minutes out of date");
  }

  // an alert heard again after its line was written, and quiet again ("comeback")
  check(comebackLineDue(T + 9 * S, T, 0, false, 0), true, "no finished line yet: written");
  check(comebackLineDue(T + 30 * S, T, T + 9 * S, false, 0), false, "back and gone 20 s after its line: waits");
  check(comebackLineDue(T + 68 * S, T, T + 9 * S, false, 0), false, "59 s after its line: waits");
  check(comebackLineDue(T + 69 * S, T, T + 9 * S, false, 0), true, "a minute after its line: written");
  check(comebackLineDue(T + 30 * S, T, T + 9 * S, true, 0), true, "it rose to POLICE meanwhile: at once");
  check(comebackLineDue(T + 500 * S, T, T + 200 * S, false, 0), true, "an old alert: after as long as it was old (200 s)");
  check(comebackLineDue(T + 399 * S, T, T + 200 * S, false, 0), false, "... not before");
  check(comebackLineDue(T + 1299 * S, T, T + 1000 * S, false, 0), false, "a very old one: not within 5 minutes");
  check(comebackLineDue(T + 1300 * S, T, T + 1000 * S, false, 0), true, "... and never more than 5 minutes");
  check(comebackLineDue(W + 30 * S, W, W + 9 * S, false, 0), false, "across the wrap: waits");
  check(comebackLineDue(W + 70 * S, W, W + 9 * S, false, 0), true, "across the wrap: written");
  {
    // a router at the edge of range for an hour: heard every 10 s, so "gone quiet" (8 s)
    // comes round every 10 s. It was a line each time.
    uint32_t lastLine = 0;
    int n = 0;
    for (uint32_t now = T + 8 * S; now <= T + 3600 * S; now += 10 * S)
      if (comebackLineDue(now, T, lastLine, false, 0)) { lastLine = now; ++n; }
    check(n >= 12 && n <= 20, true, "an hour of comebacks: a dozen or so lines, not 360");
  }

  {
    // ... and the car stops while a comeback's line waits: the power goes with the ignition,
    // and nothing wrote that line (it used to be written 8 s after the device went quiet)
    const uint32_t line = T + 608 * S;                 // followed 10 min, its finished line
    const uint32_t quiet = T + 740 * S;                // heard 2 more minutes, quiet again
    check(comebackLineDue(quiet, T, line, false, 0), false, "comeback, moving: waits (till 908 s)");
    check(comebackLineDue(quiet + 2 * S, T, line, false, quiet), false, "comeback, stopped 2 s: not yet");
    check(comebackLineDue(quiet + 3 * S, T, line, false, quiet), true, "comeback, stopped 3 s: written");
    check(comebackLineDue(quiet + 3 * S, T, line, false, T + 600 * S), false,
          "a stop from before its last line: that stop has had its line");
    check(comebackLineDue(T + 908 * S, T, line, false, T + 600 * S), true, "... the wait still ends");
    // young alert: line at 9 s, back and quiet at 30 s, the car stopped at 20 s
    check(comebackLineDue(T + 28 * S, T, T + 9 * S, false, T + 20 * S), false, "stop-and-go: not within 20 s of its line");
    check(comebackLineDue(T + 29 * S, T, T + 9 * S, false, T + 20 * S), true, "... then at once, not at 69 s");
    check(comebackLineDue(W + 12 * S, W - 300 * S, W - 30 * S, false, W + 9 * S), true, "a stop across the wrap");
    // parked next to the router at the edge of range for an hour: this stop's line, then the wait
    uint32_t lastLine = T + 9 * S;
    int n = 0;
    const uint32_t parked = T + 100 * S;
    for (uint32_t now = parked + 8 * S; now <= parked + 3600 * S; now += 10 * S)
      if (comebackLineDue(now, T, lastLine, false, parked)) { lastLine = now; ++n; }
    check(n >= 12 && n <= 21, true, "an hour of comebacks while parked: still a dozen or so lines");
  }

  // before a restart: still in range, or gone quiet? (8 s is the board's PRESENCE_TIMEOUT_MS)
  {
    constexpr uint32_t P = 8 * S, W = 0xFFFFFFFFu;
    check(inRangeAtRestart(T, T - 2 * S, P), true, "restart: heard 2 s ago is still in range");
    check(inRangeAtRestart(T, T - P + 1, P), true, "restart: just inside the 8 s");
    check(inRangeAtRestart(T, T - P, P), false, "restart: silent for 8 s has gone quiet");
    check(inRangeAtRestart(T, T - 600 * S, P), false, "restart: silent for ten minutes");
    // the full record's block is written first, with the detector running in
    // between: a device heard then has a lastSeen after a now read before it
    check(inRangeAtRestart(T, T + 350, P), true, "restart: heard during the block write is in range, not 49 days silent");
    check(inRangeAtRestart(T, T + 20 * S, P), true, "restart: ... however long that write took");
    check(inRangeAtRestart(W - 100, 250, P), true, "restart: heard during the write, across the wrap");
    check(inRangeAtRestart(3 * S, W - 2 * S, P), true, "restart: heard 5 s ago across the wrap");
    check(inRangeAtRestart(7 * S, W - 2 * S, P), false, "restart: silent 9 s across the wrap");
  }

  // the full record
  check(seenStopDue(T + 4 * S, T, 0), false, "full record: stopped 4 s");
  check(seenStopDue(T + 5 * S, T, 0), true, "full record: stopped 5 s");
  check(seenStopDue(T + 60 * S, T, T + 5 * S), false, "full record: once per stop");
  check(seenStopDue(T + 125 * S, T, T + 5 * S), true, "full record: still standing two minutes later");
  check(seenStopDue(T + 305 * S, T + 300 * S, T + 5 * S), true, "full record: the next stop");
  check(seenStopDue(T + 305 * S, 0, T + 5 * S), false, "full record: moving");
  check(seenStopLineDue(T, 0), true, "a device with no line yet");
  check(seenStopLineDue(T + 60 * S, T), false, "a device written a minute ago");
  check(seenStopLineDue(T + 120 * S, T), true, "a device written two minutes ago");
  if (wrong) { std::printf("%d wrong\n", wrong); return 1; }
  std::puts("still in range when the power goes: saved at each stop, a line every five minutes at most for a long alert; every case right");
  return 0;
}
