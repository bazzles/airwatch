// Room on the log partition, and when a device in the full record has gone.
//
// Functions here, not in the sketch: the Arduino builder puts its own
// declarations before the sketch's first function, which has to come after all
// its types. No Arduino here: tools/room_test.cpp runs it on a PC.
#pragma once
#include <stddef.h>
#include <stdint.h>

// What stops first when storage runs low: samples, then the full record, then
// marks, then alerts. The full record is by far the biggest log (a few hours of
// dense traffic fill everything it may use), so it leaves a quarter of the
// storage: with the usual 3.9 MB that is ~730 KB of marks, some 40 crowded
// presses (it was 256 KB, about 14). A small partition keeps what it had:
// twice the marks' own reserve. Bytes that must stay free:
constexpr size_t seenFloorBytes(size_t total, size_t markReserve) {
  return total / 4 > 2 * markReserve ? total / 4 : 2 * markReserve;
}
constexpr size_t samplesFloorBytes(size_t total, size_t markReserve) {
  return seenFloorBytes(total, markReserve) + markReserve;
}

// Silent for windowMs? Signed: a mark or sample written just before runs the
// detector between its pieces, so lastHeard can be a moment after this now.
// Unsigned, that read as 49 days of silence, and every device heard during the
// write was logged as gone.
constexpr bool heardLongAgo(uint32_t now, uint32_t lastHeard, uint32_t windowMs) {
  return static_cast<int32_t>(now - lastHeard) >= static_cast<int32_t>(windowMs);
}

// The log partition would not open. Erasing it is right for a new board and
// wrong for one with a drive's marks on it: one bad read while the engine
// cranks must not cost them. So a partition that has opened before is erased
// only after it failed on this many power-ups in a row (each tried more than
// once); until then the board runs without its log and says so.
constexpr uint8_t LOG_ERASE_AFTER_STARTS = 3;
static inline bool logMayErase(bool openedBefore, uint8_t failedStarts) {
  return !openedBefore || failedStarts >= LOG_ERASE_AFTER_STARTS;
}
