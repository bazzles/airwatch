// AirWatch: saving what is still in range. Plain C++ (no Arduino calls), so
// tools/checkpoint_test.cpp runs this same code on a PC.
//
// Power goes off with the ignition, without warning. An alert is written to the
// journal when it has gone quiet, and a device to the full record when its
// stay is over, so whatever was in range at that moment (the patrol car you
// parked next to) was in neither. Both logs already have a line for "still in
// range" (ongoing=yes) that a later line for the same alert or stay replaces
// on the receiver, so the board writes one early:
//  - when the car has stood still for a few seconds (the ignition nearly always
//    goes off after a stop), once per stop;
//  - for an alert, also a little after it began and then less and less often,
//    for the places with no GPS fix and the unit that stays with you for miles.
// Times are millis(); 0 for "never" / "moving".
#pragma once
#include <stdint.h>

constexpr uint32_t CHECKPOINT_STOP_MS      = 3000;    // stood still this long: save
constexpr uint32_t CHECKPOINT_STOP_GAP_MS  = 20000;   // stop-and-go: an alert's line no more often than this
constexpr uint32_t CHECKPOINT_FIRST_MS     = 10000;   // moving or no fix: an alert's first line after this
constexpr uint32_t CHECKPOINT_GAP_MS       = 60000;   // then after this, or the alert's age at its last line if longer,
constexpr uint32_t CHECKPOINT_GAP_MAX_MS   = 300000;  // but never longer than this
constexpr uint32_t SEEN_STOP_MS            = 5000;    // the full record: stood still this long
constexpr uint32_t SEEN_STOP_REPEAT_MS     = 120000;  // still standing (or a device already written): again after this

// The car has stood still (GPS) since stopSince, for at least forMs.
static inline bool stoodStill(uint32_t now, uint32_t stopSince, uint32_t forMs) {
  return stopSince != 0 && (now - stopSince) >= forMs;
}

// An alert not yet in the journal as finished: is a "still in range" line due?
// firstSeen: when the alert began. lastAt: its last such line (0 = none).
static inline bool checkpointDue(uint32_t now, uint32_t firstSeen, uint32_t lastAt, uint32_t stopSince) {
  const bool stopped = stoodStill(now, stopSince, CHECKPOINT_STOP_MS);
  if (lastAt == 0) return stopped || (now - firstSeen) >= CHECKPOINT_FIRST_MS;
  const uint32_t since = now - lastAt;
  // a stop that began after its last line
  if (stopped && since >= CHECKPOINT_STOP_GAP_MS && static_cast<int32_t>(stopSince - lastAt) > 0) return true;
  const uint32_t ageThen = lastAt - firstSeen;
  const uint32_t gap = ageThen < CHECKPOINT_GAP_MS ? CHECKPOINT_GAP_MS
                     : ageThen > CHECKPOINT_GAP_MAX_MS ? CHECKPOINT_GAP_MAX_MS : ageThen;
  return since >= gap;
}

// An alert that has gone quiet and has a finished line in the journal already
// (lastLineAt, 0 = none): it was heard again and has gone quiet again. Is its
// line due again? Every such comeback used to append the whole line (300 bytes
// and more, with its signal timeline): a router at the edge of range while
// parked, heard every ten seconds or so, wrote one each time, hundreds an hour,
// and the journal file holds 128 KB before its older half is dropped. Now a
// comeback's line waits as long as a "still in range" line would (a minute,
// more for an old alert, five at most), unless the alert has become stronger
// (MAYBE to POLICE): that is written at once.
// The wait had no rule for the car stopping, though the power goes with the
// ignition: an alert that came back, went quiet and was waiting here when the
// car was parked and switched off never had its end written (before the wait
// existed it was written 8 s after going quiet). A stop now ends the wait as
// it does for an alert still in range: 3 s after stopping, once per stop, and
// in stop-and-go not within 20 s of its last line. Once per stop, because the
// router at the edge of range is heard while parked: comebacks later in the
// same stop wait as before, so what can still be lost at power-off is a
// comeback that began after this stop's line, no more than a "still in range"
// line loses. Otherwise the line is written when the wait is over, when the
// slot is reused and before a reboot; the receiver keeps the latest per alert.
// stopSince: stood still (GPS) since, 0 = moving or no fix.
static inline bool comebackLineDue(uint32_t now, uint32_t firstSeen, uint32_t lastLineAt, bool stronger,
                                   uint32_t stopSince) {
  if (lastLineAt == 0 || stronger) return true;
  const uint32_t since = now - lastLineAt;
  // a stop that began after its last line
  if (stoodStill(now, stopSince, CHECKPOINT_STOP_MS) && since >= CHECKPOINT_STOP_GAP_MS &&
      static_cast<int32_t>(stopSince - lastLineAt) > 0) return true;
  const uint32_t ageThen = lastLineAt - firstSeen;
  const uint32_t gap = ageThen < CHECKPOINT_GAP_MS ? CHECKPOINT_GAP_MS
                     : ageThen > CHECKPOINT_GAP_MAX_MS ? CHECKPOINT_GAP_MAX_MS : ageThen;
  return since >= gap;
}

// Before a restart the board asks for itself, every alert not yet in the journal
// gets its line: was this one still in range (ongoing=yes) or had it gone quiet?
// now must be read after the full record's last block is written, and the
// comparison is signed all the same: that write runs the detector between its
// pieces, which stamps a device it hears with a time after a now read before
// the write. Unsigned, that read as 49 days of silence, and the body camera
// still next to the car was written as an alert that had ended.
static inline bool inRangeAtRestart(uint32_t now, uint32_t lastSeen, uint32_t presenceMs) {
  return static_cast<int32_t>(now - lastSeen) < static_cast<int32_t>(presenceMs);
}

// The full record: write the devices still in range and the waiting block now?
// lastAt: the last time this was done (0 = not yet this drive).
static inline bool seenStopDue(uint32_t now, uint32_t stopSince, uint32_t lastAt) {
  if (!stoodStill(now, stopSince, SEEN_STOP_MS)) return false;
  if (lastAt == 0 || static_cast<int32_t>(stopSince - lastAt) > 0) return true;   // this stop has none yet
  return (now - lastAt) >= SEEN_STOP_REPEAT_MS;
}

// ... and for one device still in range: has it no line yet, or an old one?
static inline bool seenStopLineDue(uint32_t now, uint32_t writtenAt) {
  return writtenAt == 0 || (now - writtenAt) >= SEEN_STOP_REPEAT_MS;
}
