// Going into home / road mode and restarts on the way (airwatch_v2/airwatch_entry.h),
// on a PC: the board's own rules, driven through whole arrivals.
//   g++ -std=c++17 -O1 -Wall -Wextra -fsanitize=address,undefined -o /tmp/entry_test tools/entry_test.cpp && /tmp/entry_test
#include <cstdio>
#include "../airwatch_v2/airwatch_entry.h"

static int wrong = 0;
static void check(long got, long want, const char* what) {
  if (got != want) { ++wrong; std::printf("WRONG: %s: got %ld, want %ld\n", what, got, want); }
}

// A board at home, as far as these rules go: the RTC marks and the back-off.
// The restart handling is what setup() does with entryRestart()'s answer.
struct Board {
  uint32_t stage = 0xDEADBEEF, skip = 0x12345678;   // random after a power cut
  bool     retrying = false;
  uint32_t tries = 0;
  EntryRestart e{};
  int saves = 0, savesSkipped = 0, crashes = 0, arrivals = 0, joins = 0, waits = 0;

  void restart(bool bad, bool own) {
    e = entryRestart(bad, own, stage, retrying, skip);
    skip = e.skipSave ? SAVE_SKIP_MAGIC : 0;
    stage = 0;
    if (e.inWeb) { if (!retrying) tries = 0; retrying = true; ++tries; }
    if ((own || e.inWeb) && retrying) ++waits;
    else { retrying = false; tries = 0; }
  }
  void powerCut() { stage = 0xDEADBEEF; skip = 0x12345678; retrying = false; tries = 0; restart(false, false); }

  // One try: false = it restarted before it was in.
  bool tryHome(bool saveCrashes, bool joinWorks) {
    if (e.skipSave) ++savesSkipped;
    else {
      stage = WEB_SAVING_MAGIC;
      ++saves;
      if (saveCrashes) { ++crashes; restart(true, false); return false; }
    }
    stage = WEB_ACTIVE_MAGIC;
    if (entryIsNewArrival(retrying, tries, e.inSave)) ++arrivals;
    if (!joinWorks) {                             // its own restart, "try again"
      stage = 0;
      if (!retrying) tries = 0;
      retrying = true; ++tries;
      restart(false, true);
      return false;
    }
    retrying = false; tries = 0; ++joins;
    return true;
  }
};

int main() {
  // The restart loop: the save crashes every time. One crash, one wait, then it is in.
  {
    Board b; b.powerCut();
    check(b.tryHome(true, true), false, "save crashes");
    check(b.e.inWeb, true, "counts as a failed try");
    check(b.e.inSave, true, "in the save");
    check(b.waits, 1, "waits before the next try");
    check(b.tryHome(true, true), true, "the next try gets in");
    check(b.crashes, 1, "one crash, not a loop");
    check(b.savesSkipped, 1, "without the save");
    check(b.arrivals, 1, "one arrival, counted once");
    b.restart(false, true);                       // leaves home mode (its own restart)
    check(b.e.skipSave, false, "the next arrival saves again");
  }
  // ... and the home Wi-Fi does not answer for a while: still one crash, one arrival.
  {
    Board b; b.powerCut();
    b.tryHome(true, false);
    for (int i = 0; i < 5; ++i) b.tryHome(true, false);
    check(b.tryHome(true, true), true, "in after the network is back");
    check(b.crashes, 1, "retries of that arrival leave the save out");
    check(b.arrivals, 1, "retries count once");
  }
  // Nothing wrong: saved once, in at the first try.
  {
    Board b; b.powerCut();
    check(b.tryHome(false, true), true, "a normal arrival");
    check(b.saves, 1, "saved"); check(b.savesSkipped, 0, "nothing left out");
    check(b.arrivals, 1, "counted"); check(b.waits, 0, "no wait");
  }
  // The join fails, the save is fine: every retry saves, and it counts once.
  {
    Board b; b.powerCut();
    b.tryHome(false, false); b.tryHome(false, false);
    check(b.tryHome(false, true), true, "in at the third try");
    check(b.saves, 3, "saved each time"); check(b.arrivals, 1, "counted once");
  }
  // The join fails first, then a retry's save crashes: that arrival was counted already.
  {
    Board b; b.powerCut();
    b.tryHome(false, false);
    b.tryHome(true, false);
    check(b.tryHome(true, true), true, "in");
    check(b.arrivals, 1, "not counted twice");
  }
  // A power cut clears it: the save is tried again on the next drive.
  {
    Board b; b.powerCut();
    b.tryHome(true, true);
    b.powerCut();
    check(b.e.skipSave, false, "after a power cut"); check(b.e.inWeb, false, "no back-off either");
  }
  // Single restarts.
  const uint32_t none = 0;
  check(entryRestart(true, false, none, false, none).inWeb, false, "a crash while driving is not an entry crash");
  check(entryRestart(true, false, WEB_ACTIVE_MAGIC, false, none).inWeb, true, "a crash with the page up");
  check(entryRestart(true, false, WEB_ACTIVE_MAGIC, false, none).skipSave, false, "... has nothing to do with the save");
  check(entryRestart(true, false, WEB_ACTIVE_MAGIC, true, SAVE_SKIP_MAGIC).skipSave, true, "a crash while joining, same arrival");
  check(entryRestart(true, false, none, true, SAVE_SKIP_MAGIC).skipSave, false, "a crash elsewhere ends that arrival");
  check(entryRestart(false, true, WEB_SAVING_MAGIC, false, none).inWeb, false, "its own restart is no crash");
  check(entryRestart(false, false, 0xFFFFFFFF, true, 0xFFFFFFFF).skipSave, false, "random memory");

  if (wrong) { std::printf("%d wrong\n", wrong); return 1; }
  std::puts("going into home mode: a save that crashes costs one restart, not a loop; every case right");
  return 0;
}
