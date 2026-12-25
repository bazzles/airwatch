// Going into home / road mode and restarts on the way (airwatch_v2/airwatch_entry.h),
// on a PC: the board's own rules, driven through whole arrivals.
//   g++ -std=c++17 -O1 -Wall -Wextra -fsanitize=address,undefined -o /tmp/entry_test tools/entry_test.cpp && /tmp/entry_test
#include <cstdio>
#include <cstring>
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
  bool probation = false;                          // a build just installed, with one to go back to
  int  buildCrashes = 0;
  bool wentBack = false;
  EntryAway away;
  uint32_t now = 1000;

  void restart(bool bad, bool own) {
    e = entryRestart(bad, own, stage, retrying, skip);
    skip = e.skipSave ? SAVE_SKIP_MAGIC : 0;
    stage = 0;
    away = EntryAway{};
    if (probation && bad) ++buildCrashes;
    if (entryProbationSaves(probation, true, bad)) { e.skipSave = false; skip = 0; }
    if (probation && buildCrashes >= 3) { wentBack = true; probation = false; }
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
  // The same loop() a second at a time, no restart.
  void stay(EntryPlace p, uint32_t unheardMs, uint32_t s) {
    for (uint32_t i = 0; i < s; ++i, now += 1000)
      if (away.back(p, unheardMs + i * 1000, now)) { e = EntryRestart{}; skip = 0; retrying = false; tries = 0; }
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
  // In without the save, then it crashes there too (an upload, a power dip): still without it.
  {
    Board b; b.powerCut();
    b.tryHome(true, true);
    for (int i = 0; i < 6; ++i) {
      check(b.tryHome(true, true), true, "in without the save");
      b.restart(true, false);                     // stage is still "web": it crashed after joining
    }
    check(b.crashes, 1, "a crash after joining does not bring the save back");
  }
  // A build just installed: its save crashes three times and it goes back.
  {
    Board b; b.powerCut(); b.probation = true;
    for (int i = 0; i < 3; ++i) check(b.tryHome(true, true), false, "crashes on probation");
    check(b.wentBack, true, "goes back to the previous firmware");
    check(b.waits, 3, "with a wait before each try");
    check(b.e.skipSave, false, "which saves as usual");
    check(b.tryHome(false, true), true, "and gets in");
    check(b.saves, 4, "saved");
  }
  check(entryProbationSaves(true, false, true), false, "nothing to go back to: leave the save out");
  check(entryProbationSaves(true, true, false), false, "a power dip is not the build's fault");
  // It drives off during the back-off, no restart: the next arrival saves and counts.
  {
    Board b; b.powerCut();
    b.tryHome(true, true);
    b.stay(ENTRY_HOME, 0, 10); b.stay(ENTRY_OUTSIDE, 0, 600);
    check(b.e.skipSave, true, "away: a road-access retry still leaves it out");
    b.stay(ENTRY_HOME, 0, 5);
    check(b.e.skipSave, false, "home again: a new arrival");
    check(b.tryHome(false, true), true, "in");
    check(b.savesSkipped, 0, "saved"); check(b.saves, 2, "both arrivals tried");
    check(b.arrivals, 1, "the one that crashed first never got as far as counting");
  }
  // ... but a stray position, a weak signal or no news at all is not a drive.
  {
    Board b; b.powerCut();
    b.tryHome(true, true);
    b.stay(ENTRY_OUTSIDE, 0, 30); b.stay(ENTRY_HOME, 0, 5); b.stay(ENTRY_OUTSIDE, 0, 30); b.stay(ENTRY_HOME, 0, 5);
    b.stay(ENTRY_UNSURE, 0, 200); b.stay(ENTRY_HOME, 0, 5);
    check(b.e.skipSave, true, "the same arrival");
    b.stay(ENTRY_UNSURE, 0, 400); b.stay(ENTRY_HOME, 0, 1);
    check(b.e.skipSave, false, "no GPS, home Wi-Fi unheard for over 5 min: a new one");
  }
  // A new build must reach the receiver at home, or it goes back on its 4th
  // arrival. Starts at home with nothing to upload and no update check: the
  // one question the board asks is answered, and that now counts.
  // Trial is a model of the sketch's count (homeGuardArrival); what runs here
  // from the board is the rule for which answers count. That each request of
  // an arrival is held to that rule is in the sketch alone (syncDriveNumber,
  // fetchQuietList, homeProofAsk) and no PC test sees it.
  {
    struct Trial {
      bool unproven = true, wentBack = false;
      int  arrivals = 0;
      void arrive(int answer) {                       // homeGuardArrival, then the arrival's requests
        if (!unproven) return;
        if (arrivals >= 3) { wentBack = true; unproven = false; return; }
        ++arrivals;
        if (entryAnswerProvesHome(answer)) unproven = false;
      }
    };
    Trial ok;
    for (int i = 0; i < 4; ++i) ok.arrive(200);
    check(ok.wentBack, false, "three starts at home, the receiver answering: the build is kept");
    check(ok.arrivals, 1, "... from the first answer on");
    Trial old;
    for (int i = 0; i < 4; ++i) old.arrive(404);
    check(old.wentBack, false, "a receiver too old for the question still answered");
    Trial gone, token, broken;
    for (int i = 0; i < 4; ++i) { gone.arrive(-1); token.arrive(403); broken.arrive(500); }
    check(gone.wentBack, true, "no answer on three arrivals: back to the previous build");
    check(token.wentBack, true, "a refused token is not reaching the receiver");
    check(broken.wentBack, true, "nor is an error");
    check(entryAnswerProvesHome(204), true, "an update check's 'nothing newer'");
    check(entryAnswerProvesHome(0), false, "no code");
    check(entryAnswerProvesHome(401), false, "a password asked for");
  }
  // Whose trial notes: a build flashed over USB does not take over the last one's.
  {
    const uint8_t sumA[32] = {0x12, 0x34, 0x56, 0x78, 0x9a, 0xbc, 0xde, 0xf0, 1, 2, 3};
    const uint8_t sumB[32] = {0x12, 0x34, 0x56, 0x78, 0x9a, 0xbc, 0xde, 0xf1, 1, 2, 3};
    const uint8_t none[32] = {};
    char a[ENTRY_IMAGE_TEXT], b[ENTRY_IMAGE_TEXT], z[ENTRY_IMAGE_TEXT], shortSum[ENTRY_IMAGE_TEXT];
    entryImageText(a, sumA, sizeof(sumA));
    entryImageText(b, sumB, sizeof(sumB));
    entryImageText(z, none, sizeof(none));
    entryImageText(shortSum, sumA, 4);
    check(strcmp(a, "123456789abcdef0") == 0, true, "an image's name: 16 hex digits");
    check(strcmp(a, b) != 0, true, "another image, another name");
    check(z[0] == 0 && shortSum[0] == 0, true, "no checksum: no name");
    // the notes of a board as the sketch keeps them, through the same steps
    struct Notes {
      bool pending = false, unproven = false;
      int  arrivals = 0, crashes = 0, boots = 0;
      char img[ENTRY_IMAGE_TEXT] = "";
      void install() { pending = unproven = true; arrivals = crashes = boots = 0; img[0] = 0; }   // markUpdatePending
      void oldInstall() { pending = unproven = true; arrivals = crashes = boots = 0; }            // ... of a build from before the note
      void oldInstallNoUploads() { pending = true; crashes = 0; }                  // ... compiled without uploads: only these two
      void oldEndsTrial() { pending = unproven = false; }                          // such a build ends a trial: the note stays
      void counted() { if (unproven) ++boots; }                                    // homeGuardBoot, after updateGuardOwner
      void ranFiveMin() { pending = false; if (!unproven) img[0] = 0; }            // updateGuardTick
      void reachedHome() { unproven = false; if (!pending) img[0] = 0; }           // homeContactOk
      TrialNotes start(const char* mine) {                                         // updateGuardOwner
        const bool fresh = entryTrialFresh(pending, static_cast<unsigned>(crashes), unproven,
                                           static_cast<unsigned>(arrivals), static_cast<unsigned>(boots));
        const TrialNotes t = entryTrialNotes(pending || unproven, img, mine, fresh);
        if (t == TRIAL_NOTES_NEW) snprintf(img, sizeof(img), "%s", mine);
        if (t == TRIAL_NOTES_DONE) img[0] = 0;
        if (t == TRIAL_NOTES_OTHERS) { pending = unproven = false; arrivals = crashes = boots = 0; img[0] = 0; }
        counted();
        return t;
      }
    };
    Notes n;
    check(n.start(a), TRIAL_NOTES_MINE, "nothing on trial: nothing to do");
    n.install();
    check(n.start(a), TRIAL_NOTES_NEW, "the first start after an install writes the image down");
    check(n.start(a), TRIAL_NOTES_MINE, "its later starts: its own notes");
    n.arrivals = 3;                                   // three arrivals without reaching the receiver
    check(n.start(b), TRIAL_NOTES_OTHERS, "then another image over USB: not its notes");
    check(n.unproven || n.pending || n.arrivals, false, "... so it is not sent back for them");
    check(n.start(b), TRIAL_NOTES_MINE, "and nothing is on trial after that");
    n.install();                                      // that build installs an update in turn
    check(n.start(a), TRIAL_NOTES_NEW, "an update installed by it is on trial as usual");
    check(n.unproven && n.pending, true, "... with both notes kept");
    check(n.start(""), TRIAL_NOTES_MINE, "an image that cannot be read: the notes are left as they are");
    Notes old;                                        // installed by a build from before this: no image noted
    old.pending = old.unproven = true; old.arrivals = 2;
    check(old.start(a), TRIAL_NOTES_NEW, "notes without an image: taken as this build's, as before");
    check(old.arrivals, 2, "... counts and all");
    // The note goes when the trial ends. It stayed, and an update installed by
    // an older build (which leaves the note alone) lost its trial to it.
    Notes k;
    k.install();
    check(k.start(a), TRIAL_NOTES_NEW, "build A installed");
    k.ranFiveMin();
    check(k.img[0] != 0, true, "ran 5 min, still to reach home: still on trial, the note stays");
    check(k.start(a), TRIAL_NOTES_MINE, "... and is A's own at its next start");
    k.reachedHome();
    check(k.img[0] == 0, true, "reached home too: the trial is over and the note is gone");
    check(k.start(b), TRIAL_NOTES_MINE, "an older build put on by USB: nothing on trial");
    k.oldInstall();                                   // it installs an update and knows of no note
    check(k.start(a), TRIAL_NOTES_NEW, "that update is on trial as its own");
    check(k.pending && k.unproven, true, "... crash guard and must-reach-home both kept");
    Notes h;                                          // the other order: home first, then the 5 minutes
    h.install(); h.start(a); h.reachedHome();
    check(h.img[0] != 0, true, "reached home, crash check still running: the note stays");
    h.ranFiveMin();
    check(h.img[0] == 0, true, "... and goes with the crash check");
    Notes left;                                       // a proven build that left its note (before this)
    snprintf(left.img, sizeof(left.img), "%s", a);
    check(left.start(b), TRIAL_NOTES_DONE, "a note with nothing on trial is removed at the next start");
    left.oldInstall();
    check(left.start(a), TRIAL_NOTES_NEW, "... so an older build's install is not taken for a stranger's");
    check(entryTrialNotes(false, a, "", false), TRIAL_NOTES_DONE, "also when this image cannot be read");
    // A trial still running when an older build is put on by USB: that build
    // ends the trial and leaves the note. The update it installs next lost its
    // crash guard and its must-reach-home check to that note.
    Notes dg;
    dg.install();
    check(dg.start(a), TRIAL_NOTES_NEW, "build A installed, on trial");
    dg.oldEndsTrial();                                // an older build by USB runs the trial out
    check(dg.img[0] != 0, true, "the older build leaves A's note lying");
    dg.oldInstall();                                  // ... and installs another build
    check(dg.start(b), TRIAL_NOTES_NEW, "a fresh install beside another image's note: this build's own trial");
    check(dg.pending && dg.unproven, true, "... crash guard and must-reach-home both kept");
    check(strcmp(dg.img, b) == 0, true, "... and the note now names this image");
    check(dg.start(b), TRIAL_NOTES_MINE, "its next start: its own notes");
    check(dg.start(a), TRIAL_NOTES_OTHERS, "another image by USB after that first start: dropped as before");
    Notes cr;                                         // any count set: not an install's notes
    cr.install(); cr.start(a); cr.crashes = 1;
    check(cr.start(b), TRIAL_NOTES_OTHERS, "one crash counted: another image's notes, dropped");
    check(entryTrialNotes(true, a, b, entryTrialFresh(true, 0, true, 1, 0)), TRIAL_NOTES_OTHERS, "one arrival counted: dropped");
    check(entryTrialNotes(true, a, b, entryTrialFresh(true, 0, true, 0, 1)), TRIAL_NOTES_OTHERS, "one start counted: dropped");
    check(entryTrialNotes(true, a, b, entryTrialFresh(false, 0, true, 0, 0)), TRIAL_NOTES_OTHERS,
          "crash check over, still to reach home: no install leaves that, dropped");
    check(entryTrialNotes(true, a, a, false), TRIAL_NOTES_MINE, "its own image: its own, counts or not");
    check(entryTrialNotes(true, "", b, false), TRIAL_NOTES_NEW, "no image noted: taken as this build's, counts or not");
    check(entryTrialNotes(true, a, "", true), TRIAL_NOTES_MINE, "an image that cannot be read: left as they are, fresh or not");
    check(entryTrialNotes(false, a, b, false), TRIAL_NOTES_DONE, "nothing on trial: the note only goes");
    // A build that has reached home but not yet run its 5 minutes: on trial
    // for crashes, none counted, nothing to reach. Any build is in that state
    // after an update at home and a short stay, for days if it comes to that.
    // A bench build put on by USB then took the crash check over, and one that
    // crashed at start sent the board back to the other slot, marked bad.
    Notes five;
    five.install(); five.start(a); five.reachedHome();
    check(five.pending && !five.unproven && five.crashes == 0, true, "home reached, crash check still running");
    check(five.start(b), TRIAL_NOTES_OTHERS, "USB inside the crash check, no crash yet: not its trial, dropped");
    check(five.pending || five.unproven, false, "... so it is not on trial and cannot be switched away");
    check(five.img[0] == 0, true, "... and no note is left");
    check(five.start(b), TRIAL_NOTES_MINE, "its later starts: nothing on trial");
    Notes days;                                       // the same with the counts at nought, however that came about
    days.install(); days.start(a); days.reachedHome(); days.arrivals = days.boots = 0;
    check(days.start(b), TRIAL_NOTES_OTHERS, "the crash note alone is never an install's own, whatever the counts");
    check(entryTrialNotes(true, a, b, entryTrialFresh(true, 0, false, 0, 0)), TRIAL_NOTES_OTHERS,
          "on trial for crashes only, nothing counted: dropped");
    check(entryTrialNotes(true, a, b, entryTrialFresh(true, 0, true, 0, 0)), TRIAL_NOTES_NEW,
          "both notes and nothing counted: an install's own");
    // The price: an older build compiled without uploads writes the crash note
    // alone at an install. Beside a note it left lying, the update it installs
    // looks just like that bench build, and is dropped.
    Notes nu;
    nu.install(); nu.start(a); nu.start(a); nu.arrivals = 2;
    nu.oldEndsTrial();
    nu.oldInstallNoUploads();
    check(nu.start(b), TRIAL_NOTES_OTHERS, "a crash-only install beside another image's note: cannot be told from USB, dropped");
    Notes nu2;                                        // ... with no note lying about it is on trial as ever
    nu2.oldInstallNoUploads();
    check(nu2.start(b), TRIAL_NOTES_NEW, "a crash-only install with no image noted: this build's trial");
    check(nu2.pending, true, "... crash guard kept");
    Notes stuck;                                      // the limit: such a build that never ended must-reach-home
    stuck.install(); stuck.start(a);                  // unproven stays set, one start counted
    stuck.oldInstallNoUploads();
    check(stuck.start(b), TRIAL_NOTES_OTHERS, "unproven left set with a start counted: cannot be told from USB, dropped");
  }
  // Parked beside the home Wi-Fi outside the stored home area: what the line advises.
  {
    check(entrySpotAdvice(1100.0f, 300.0f, -60, -72), SPOT_ADVICE_STAY, "far off, strong signal: 5 minutes move the spot");
    check(entrySpotAdvice(1100.0f, 300.0f, -72, -72), SPOT_ADVICE_STAY, "... at the learning signal exactly too");
    check(entrySpotAdvice(1100.0f, 300.0f, -75, -72), SPOT_ADVICE_FORGET, "joinable but too weak to learn from: staying does nothing");
    check(entrySpotAdvice(200.0f, 300.0f, -60, -72), SPOT_ADVICE_HEALS, "150 to 300 m: the spot moves by itself, no 5 minutes");
    check(entrySpotAdvice(300.0f, 300.0f, -60, -72), SPOT_ADVICE_HEALS, "the 5-minute rule starts beyond 300 m");
    check(entrySpotAdvice(200.0f, 300.0f, -75, -72), SPOT_ADVICE_FORGET, "150 to 300 m with a weak signal: the command");
    check(strstr(entrySpotAdviceText(SPOT_ADVICE_STAY), "stay 5 min") != nullptr, true, "the text says so");
    check(strstr(entrySpotAdviceText(SPOT_ADVICE_HEALS), "stay 5 min") == nullptr &&
          strstr(entrySpotAdviceText(SPOT_ADVICE_FORGET), "stay 5 min") == nullptr, true, "... only there");
    check(strlen("home Wi-Fi in view, not joining: parked 20000000 m from the stored home spot ()") +
          strlen(entrySpotAdviceText(SPOT_ADVICE_HEALS)) < 160, true, "the longest line fits the home log's");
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
