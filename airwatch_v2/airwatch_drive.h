// AirWatch: the drive number. Plain C++ (no Arduino calls), so
// tools/drive_test.cpp runs this same code on a PC.
//
// The board counts its drives in its own storage (/boot.txt). A new board, or
// one whose storage was erased, would start again at drive 1, and the review
// server keys marks, corrections and capture health by drive number, so old
// and new drives of the same number would be mixed up. On each arrival home
// the board asks the receiver for the highest drive number uploaded so far
// (GET /drive: "last=<n> at=<unix time of its newest file>") and, when it is
// behind, carries on after it.
#pragma once
#include <cstdint>
#include <cstdio>

// "last=240 at=1734820000" -> true and the two numbers.
static bool parseDriveReply(const char* body, uint32_t& last, uint32_t& at) {
  unsigned long l = 0, a = 0;
  if (!body || std::sscanf(body, "last=%lu at=%lu", &l, &a) != 2) return false;
  last = static_cast<uint32_t>(l);
  at = static_cast<uint32_t>(a);
  return true;
}

// The drive number this drive should have, or 0 to keep the one it has.
// current: this drive's number now. bootAt: when this drive began (Unix time),
// 0 when the clock is not known yet.
//  - The receiver has a higher drive: this board is behind (new, or its
//    storage was erased): last + 1.
//  - It has this very number, from files that arrived before this drive began
//    (a minute's margin): another board's, or before an erase: last + 1.
//    The same number uploaded during this drive (arriving home twice without a
//    restart) is this drive's own: kept. Without a clock this case is left alone.
static uint32_t driveNumberAfter(uint32_t current, uint32_t last, uint32_t at, uint32_t bootAt) {
  if (last == 0 || last == 0xFFFFFFFFu) return 0;
  if (current < last) return last + 1;
  if (current == last && bootAt && at && at + 60 < bootAt) return last + 1;
  return 0;
}

// Records written before the number changed keep the old one (they are already
// in the log, some of it compressed), so the board tells the receiver with
// every upload, "was=<old>&now=<new>", until those logs have all gone up; the
// receiver files them under the new number. Kept in a small file, "<was> <now>",
// because an upload that fails is tried again on a later drive.
[[maybe_unused]] static bool parseDriveMap(const char* text, uint32_t& was, uint32_t& now) {
  unsigned long w = 0, n = 0;
  if (!text || std::sscanf(text, "%lu %lu", &w, &n) != 2 || !w || !n || w == n) return false;
  was = static_cast<uint32_t>(w);
  now = static_cast<uint32_t>(n);
  return true;
}

// Every start is a new drive number, and the board asks the receiver only once
// it has joined at home. So a new or erased board has usually counted more than
// one drive by then: the way out, a stop, the way back, or a first join that
// failed and restarted it. Only the number of the start that was running when
// it asked was renumbered; the records of the starts before it went up as
// drive 1, 2 ... and were filed with the receiver's long-gone drives 1, 2 ...
// Now the board keeps "low", the lowest drive number that can still have
// records on it (the drive of its last complete upload; a new board: its first
// start), and the whole range low..was is renumbered, in order, to numbers
// the receiver does not have yet:
//    was -> now,  was-1 -> now-1,  ...  low -> now-(was-low) = last+1.
// So the new number of this drive leaves room below it for the earlier ones.
//
// A range wider than DRIVE_RANGE_MAX is not believed (a drive number set by
// hand in between): then only this drive is renumbered, as before.
constexpr uint32_t DRIVE_RANGE_MAX = 500;
static uint32_t driveRangeLow(uint32_t low, uint32_t was) {
  return (low && low <= was && was - low <= DRIVE_RANGE_MAX) ? low : was;
}
// next: driveNumberAfter()'s answer (the first free number). This drive's new number.
static uint32_t driveRangeNow(uint32_t next, uint32_t was, uint32_t low) {
  return next + (was - driveRangeLow(low, was));
}

// Whether an arrival's uploads left nothing on the board under an old drive
// number, so the change above can be forgotten and "low" moved up to this drive.
//  mainSent: marks, alerts, samples and, if it was tried, the full record went.
//  seenLeft: the full record is still on the board.
//  sideFailed: the crash history or the home log did not go. They are sent last
//    and on their own (no "UPLOAD FAIL" for them), so mainSent says nothing
//    about them: forgetting the change then filed their lines with old drives.
//  sidePending: a copy of either, set aside to be sent, is still there.
static bool driveAllSent(bool mainSent, bool seenLeft, bool sideFailed, bool sidePending) {
  return mainSent && !seenLeft && !sideFailed && !sidePending;
}

// The saved change with its range: "<was> <now> <low>". A file from before
// ranges ("<was> <now>"), or a low that does not fit, is that one drive only.
static bool parseDriveMap(const char* text, uint32_t& was, uint32_t& now, uint32_t& low) {
  unsigned long w = 0, n = 0, l = 0;
  const int got = text ? std::sscanf(text, "%lu %lu %lu", &w, &n, &l) : 0;
  if (got < 2 || !w || !n || w == n) return false;
  was = static_cast<uint32_t>(w);
  now = static_cast<uint32_t>(n);
  low = driveRangeLow(got == 3 ? static_cast<uint32_t>(l) : 0, was);
  if (now <= was - low) low = was;       // the range would reach drive 0 or below
  return true;
}
