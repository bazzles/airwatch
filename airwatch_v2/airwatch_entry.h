// Going into home or road mode, and what a restart in the middle of it means.
//
// The full record is closed (compressed and written) first. A crash there must
// count as a failed try like any other: back off (20 s, 40 s ... 5 min), and go
// in without that save next time. Before this, the board marked that it was on
// its way in only AFTER the save, so a save that crashed every time restarted
// the board every few seconds for as long as it stood at home, and it could
// never fetch the build that fixed it.
//
// The marks live in RTC memory (kept over a restart, random after a power cut).
// No Arduino here: tools/entry_test.cpp runs it on a PC.
#pragma once
#include <stdint.h>

constexpr uint32_t WEB_ACTIVE_MAGIC = 0x3EBACE00UL;   // joining, or the web page is up
constexpr uint32_t WEB_SAVING_MAGIC = 0x3EBA5A7EUL;   // closing the full record on the way in
constexpr uint32_t SAVE_SKIP_MAGIC  = 0x5C1B5A7EUL;   // this arrival goes in without that save

struct EntryRestart {
  bool inWeb;      // it crashed on the way in or in web mode: back off before the next try
  bool inSave;     // ... while closing the full record
  bool skipSave;   // go in without that save
};

// bad      crash, freeze or power dip
// own      the board's own restart (a join that failed restarts it too)
// stage    what was going on (WEB_*_MAGIC, or anything else)
// retrying the back-off of an earlier try at this arrival is on
// skip     SAVE_SKIP_MAGIC, or anything else
// Once a save has crashed, every further try at the SAME arrival leaves it out,
// also after a crash once it was in (joining ends the back-off, not the arrival);
// the next arrival tries it again (EntryAway, or its own restart on leaving).
inline EntryRestart entryRestart(bool bad, bool own, uint32_t stage, bool retrying, uint32_t skip) {
  EntryRestart e{};
  e.inSave   = bad && stage == WEB_SAVING_MAGIC;
  e.inWeb    = e.inSave || (bad && stage == WEB_ACTIVE_MAGIC);
  e.skipSave = e.inSave || (skip == SAVE_SKIP_MAGIC && (e.inWeb || (own && retrying)));
  return e;
}

// A build on probation (just installed) goes back to the previous firmware after
// three crashes. Leaving the save out would hide the crash that should send it
// back, so there it runs again (still with the back-off), as long as there is a
// firmware to go back to. A power dip is not the build's fault: that keeps the skip.
inline bool entryProbationSaves(bool onProbation, bool canGoBack, bool crashed) {
  return onProbation && canGoBack && crashed;
}

// Driving off without a restart ends the arrival too. Away = outside the home
// area for ENTRY_AWAY_MS, or, with no GPS fix, the home Wi-Fi unheard for
// ENTRY_UNHEARD_MS (long: a weak signal in the garage is not a drive). back() is
// true once, on coming home again, not on leaving: a retry of road access away
// from home still leaves the save out.
constexpr uint32_t ENTRY_AWAY_MS    = 60000;
constexpr uint32_t ENTRY_UNHEARD_MS = 300000;
enum EntryPlace : uint8_t { ENTRY_UNSURE, ENTRY_HOME, ENTRY_OUTSIDE };
struct EntryAway {
  uint32_t outsideSince = 0;
  bool     timing = false, away = false;
  bool back(EntryPlace place, uint32_t unheardMs, uint32_t now) {
    if (place == ENTRY_OUTSIDE) {
      if (!timing) { timing = true; outsideSince = now; }
      if (now - outsideSince >= ENTRY_AWAY_MS) away = true;
      return false;
    }
    timing = false;
    if (place == ENTRY_UNSURE) {
      if (unheardMs >= ENTRY_UNHEARD_MS) away = true;
      return false;
    }
    const bool b = away;
    away = false;
    return b;
  }
};

// Does this try count as a new arrival (for a new build that still has to reach
// home)? Retries of one arrival count once. A first try that crashed in the save
// never got as far as being counted, so the one after it is.
inline bool entryIsNewArrival(bool retrying, uint32_t tries, bool inSave) {
  if (!retrying || tries == 0) return true;
  return inSave && tries == 1;
}
