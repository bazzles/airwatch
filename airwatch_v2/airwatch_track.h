// AirWatch: small rules of the device tracker (which slot goes when the cache
// is full, when a device that came back sounds again, what a sighting of a
// silenced device does, when a refused beep is tried again). Plain C++ (no
// Arduino calls), so tools/track_test.cpp runs this same code on a PC.
// Tiers are the firmware's TIER_ order: a higher number is more serious.
#pragma once
#include <stdint.h>

// The cache is full of devices heard in the last half minute and one has to
// go: should A go before B? A silenced (fleet) device first, then the lowest
// tier, then the one silent longest. So a POLICE alert goes only when every
// slot holds one, and then the one heard least recently.
static inline bool evictBefore(uint8_t tierA, bool silencedA, uint32_t silentMsA,
                               uint8_t tierB, bool silencedB, uint32_t silentMsB) {
  const uint8_t a = silencedA ? 0 : tierA, b = silencedB ? 0 : tierB;
  return a != b ? a < b : silentMsA > silentMsB;
}

// A device heard again in the same encounter (silent for less than the gap that
// makes a new one): does its new-alert sound play again? Yes for one already
// announced as POLICE that had gone out of range (silent for presenceMs: the
// screen had cleared and the heartbeat had stopped, so it looked gone). Until
// now it came back with nothing but the heartbeat picking up again. A MAYBE
// stays silent: a faint network at the edge of range drops in and out.
static inline bool returnSounds(bool announcedPolice, uint32_t silentMs, uint32_t presenceMs) {
  return announcedPolice && silentMs >= presenceMs;
}

// A sighting of a tracked device. False: the device is silenced as a fleet and
// this is not police-specific evidence, so the sighting is ignored. Otherwise
// police evidence ends the silence, and an alert already written to the
// journal is written again when it ends. The journal flag was cleared before
// the silence was lifted, where it was skipped for a silenced device: one
// silenced after it had alerted (its line says ended=fleet) and then shown to
// be police by its last frame never got a line for the POLICE alert.
static inline bool sightingCounts(bool& silenced, bool& journaled, bool policeEvidence) {
  if (silenced) {
    if (!policeEvidence) return false;
    silenced = false;
  }
  journaled = false;
  return true;
}

// A new-alert sound refused because one of the same tier has just played: try
// again in a moment? Yes after a held-back beep that sounded late (it says
// nothing about this device), and yes for a held-back beep itself. That one
// was asked about again only while the device had been heard in the last
// second, so when the refusal fell on the last frame heard from it for a few
// seconds, its beep was never played.
static inline bool retryRefusedBeep(bool heldBack, bool lastWasLate) {
  return heldBack || lastWasLate;
}
