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
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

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

// A new build is kept once the receiver has answered it at home. Which answers
// count: 200 and 204, and 404 (a receiver too old to know the question, but it
// is the receiver's program answering). No answer at all (below 0), a refused
// token (403) or an error does not: a wrong address or token must still send
// the build back. Every request of an arrival is held to this, not only the
// update check and a confirmed upload: a start at home has nothing to upload,
// and a build with updates switched off (testing your own) has no update check,
// so it was sent back on its 4th arrival with the receiver answering each time.
inline bool entryAnswerProvesHome(int code) {
  return code == 200 || code == 204 || code == 404;
}

// Whose are the trial notes in flash (on trial for crashes, still to reach
// home, and their counts)? They said nothing about which firmware they were
// for, and flashing over USB leaves them in place: the USB build took over the
// counts of the build before it and could be switched away on its first
// arrival home. The image now says which it is (the first bytes of the
// checksum in its header, as hex), written down at the first start after an
// update was installed (the installer removes the old note).
//
// The note also goes once the trial is over. It used to stay until the next
// install, and an install made by a build from before this (put on by USB
// later) does not remove it: the update that build installed found another
// image's note beside its own fresh ones, took them for a stranger's and
// dropped them, and so ran with no crash guard and no check that it reaches
// home. The sketch removes it where a trial ends, and a start that finds a
// note with nothing on trial removes it too (TRIAL_NOTES_DONE).
//
// That covers a trial that had ended. One still running when a build from
// before this is put on by USB keeps its note for as long as that build runs:
// it takes the trial over and ends it, and knows of no note to remove. The
// next update it installs then again found another image's note beside its own
// fresh ones and lost both checks, on the first update after going back to an
// old release (which is when the update is a fix nobody has tried). So notes
// that are plainly an install's own are kept, whatever image is written down:
// an install has just set them to "on trial, nothing counted", and the first
// start of the build it installed is the only start that finds them so (this
// is asked before that start is counted). A build put on by USB over one on
// trial finds at least that one start counted, and drops them as before.
// What counts as an install's own: on trial for crashes AND still to reach
// home, with no crash, no arrival and no start counted. The crash note alone
// is not enough, though an old build compiled without uploads writes only that
// one at an install. Every build is in exactly that state (on trial, no crash,
// nothing to reach any more) from the receiver's first answer until it has run
// 5 minutes in one go, and that survives power-off: after an update at home
// and a short stay it can last for days. A bench build put on by USB then took
// the crash check over, and one that crashed at start switched the board back
// to the other slot and was marked bad: the person at the bench found a
// firmware running that was not the one just flashed.
// Two limits:
// - An update installed from the web page by an old build without uploads,
//   beside the note of a trial that build took over by USB, is dropped: its
//   notes look exactly like those of a build put on by USB. It runs without
//   the crash guard (such a build has no must-reach-home check anyway).
// - Starts are counted only while a build still has to reach home, and never
//   by a build without uploads. When a build with uploads installs one
//   without, the notes stay as the install left them for that build's whole
//   crash check, and a build put on by USB over it inside those 5 minutes
//   takes the trial over with nothing counted.
//   onTrial  either note is set
//   noted    the image written down ("" = none yet)
//   mine     the running image ("" = could not be read: left as they are)
//   fresh    the notes are as an install leaves them (entryTrialFresh)
constexpr size_t ENTRY_IMAGE_TEXT = 17;      // 16 hex digits and the end
enum TrialNotes : uint8_t {
  TRIAL_NOTES_MINE = 0,    // nothing on trial, or this image's own notes: go on
  TRIAL_NOTES_NEW,         // the first start after an install: write this image down
  TRIAL_NOTES_OTHERS,      // another image's, with something counted: drop them, nothing is on trial
  TRIAL_NOTES_DONE,        // nothing on trial, an image still written down: remove it
};
// Are the notes as an install leaves them, and only an install? Both notes
// set and nothing counted (see above for why the crash note alone is not it).
inline bool entryTrialFresh(bool pending, unsigned crashes, bool unproven, unsigned arrivals, unsigned boots) {
  return pending && crashes == 0 && unproven && arrivals == 0 && boots == 0;
}
inline TrialNotes entryTrialNotes(bool onTrial, const char* noted, const char* mine, bool fresh) {
  if (!onTrial) return (noted && noted[0]) ? TRIAL_NOTES_DONE : TRIAL_NOTES_MINE;
  if (!mine || !mine[0]) return TRIAL_NOTES_MINE;
  if (!noted || !noted[0]) return TRIAL_NOTES_NEW;
  if (strcmp(noted, mine) == 0) return TRIAL_NOTES_MINE;
  return fresh ? TRIAL_NOTES_NEW : TRIAL_NOTES_OTHERS;   // NEW writes this image over the stale note
}
// The image's name for that note: its first 8 checksum bytes as hex. "" when
// there is no checksum (all zero), which entryTrialNotes reads as "not known".
inline void entryImageText(char out[ENTRY_IMAGE_TEXT], const uint8_t* sum, size_t len) {
  out[0] = '\0';
  bool any = false;
  for (size_t i = 0; sum && i < len; ++i) any = any || sum[i] != 0;
  if (!any || len < 8) return;
  for (size_t i = 0; i < 8; ++i) snprintf(out + 2 * i, 3, "%02x", static_cast<unsigned>(sum[i]));
}

// Parked beside the home Wi-Fi, yet outside the stored home area: what the
// one line about it advises. The line said "stay 5 min" every time. That rule
// (the spot is taken as moved) only applies beyond moveM from the stored spot
// and only with the signal at learnRssi or better; nearer than that the spot
// moves part of the way here on each start by itself, and with a weaker signal
// staying does nothing at all.
enum SpotAdvice : uint8_t {
  SPOT_ADVICE_FORGET = 0,   // only the command helps
  SPOT_ADVICE_STAY,         // stay 5 minutes, or the command
  SPOT_ADVICE_HEALS,        // it moves toward here on each start; or the command
};
inline SpotAdvice entrySpotAdvice(float metres, float moveM, int rssi, int learnRssi) {
  if (rssi < learnRssi) return SPOT_ADVICE_FORGET;
  return metres > moveM ? SPOT_ADVICE_STAY : SPOT_ADVICE_HEALS;
}
inline const char* entrySpotAdviceText(SpotAdvice a) {
  switch (a) {
    case SPOT_ADVICE_STAY:  return "wrong? stay 5 min, or send: home forget";
    case SPOT_ADVICE_HEALS: return "it moves toward here on each start; or send: home forget";
    default:                return "wrong? send: home forget";
  }
}
