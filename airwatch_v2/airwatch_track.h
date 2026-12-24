// AirWatch: three small rules of the detection loop, in their own file so the
// same code runs on the board and on a PC (tools/track_test.cpp): how long a
// lead's channel is revisited, what counts as a cruiser cluster, and when a
// deaf Wi-Fi radio is given up on. Plain C++: no Arduino calls.
#pragma once
#include <cstddef>
#include <cstdint>
#include "airwatch_sigs.h"

// --- Tracking: revisiting a lead's channel between sweep stops ---
// At most TRACK_MAX_MS per device: a parked unit must not slow the sweep for
// long. And only while it is still being heard: a lead stays "in range" for
// 8 s after its last frame (PRESENCE_TIMEOUT_MS), and its channel was revisited
// for all of that, so one frame from a car going the other way cost every
// other channel three eighths of its time for 8 s. While it is tracked the
// board is on its channel every 400 ms; silent for TRACK_QUIET_MS there, it
// has gone (heard again, tracking carries on within the same budget).
// Times are millis(); trackStart is never 0 here.
constexpr uint32_t TRACK_MAX_MS   = 10000;
constexpr uint32_t TRACK_QUIET_MS = 3000;
static inline bool trackWanted(uint32_t now, uint32_t trackStart, uint32_t lastSeen) {
  return (now - trackStart) < TRACK_MAX_MS && (now - lastSeen) < TRACK_QUIET_MS;
}

// --- Cruiser cluster: two kinds of police-type gear in range at once ---
// macs / roles: the MAYBE devices in range and the kind of gear each is (one
// GEAR_* bit, 0 = none). True when two of them of different kinds are two
// different things. The kinds used to be ORed together, so one router whose
// two radios got different labels (its own maker on one address, a name that
// reads as a camera or a laptop on the next) was a "cluster" by itself.
// Radios of one router (macsAreSiblings) now count once.
static inline bool clusterOfTwo(const uint8_t (*macs)[6], const uint8_t* roles, size_t n) {
  for (size_t i = 0; i < n; ++i) {
    if (!roles[i]) continue;
    for (size_t j = i + 1; j < n; ++j) {
      if (!roles[j] || roles[j] == roles[i]) continue;
      if (!macsAreSiblings(macs[i], macs[j])) return true;
    }
  }
  return false;
}

// --- The Wi-Fi radio hears nothing and cannot be switched back on ---
// After a minute without a single frame listening mode is switched off and on
// (wifiWatchdog). When a step of that failed it was counted and tried again a
// minute later, for ever: a driver that refuses every time left the board deaf
// on Wi-Fi for the rest of the drive. After this many failed tries in a row
// (no frame in between) the board restarts instead, as a crash, so a new build
// that does this is undone like one that crashes (updateGuardBoot).
constexpr uint8_t WIFI_REARM_FAILS_RESTART = 3;
static inline uint8_t rearmStreak(uint8_t streak, bool failed) {
  return failed ? static_cast<uint8_t>(streak < 255 ? streak + 1 : 255) : 0;
}
static inline bool rearmRestartDue(uint8_t streak) { return streak >= WIFI_REARM_FAILS_RESTART; }
