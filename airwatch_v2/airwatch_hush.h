// AirWatch: no repeat MAYBE beeps while stopped. Plain C++ (no Arduino calls),
// so tools/hush_test.cpp runs this same code on a PC. Needs airwatch_sigs.h
// first (macsAreSiblings).
//
// While you are stopped, a MAYBE (or quieter) alert does not beep again when
// the same device - or another radio of the same router - already beeped on
// this drive within HUSH_WINDOW_MS and within HUSH_RADIUS_M of here: a faint
// network at the edge of range drops in and out while you wait. It still beeps
// when it comes back HUSH_STRONGER_DB stronger than its best before (getting
// closer), when it beeped somewhere else (it is new here), and when it first
// appears while you are moving or without a GPS fix. The caller never asks for
// POLICE.
//
// Only a sound at least as serious holds one back: a MINOR tick never silences
// the MAYBE that follows it. And a beep held back is not lost for good: while
// the device is still heard, the caller asks beepRecheck() about once a second.
#pragma once
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>

constexpr uint32_t HUSH_WINDOW_MS   = 15UL * 60UL * 1000UL;
constexpr float    HUSH_RADIUS_M    = 300.0f;   // ~1,000 ft
constexpr int      HUSH_STRONGER_DB = 10;
constexpr size_t   HUSH_SLOTS       = 64;       // beeps remembered this drive (oldest replaced)

// tier = what it sounded as (higher = more serious, the firmware's TIER_ order)
struct BeepRecord { uint8_t mac[6]; uint32_t at; float lat, lon; int8_t best; uint8_t tier; bool used; };
struct BeepMemory { BeepRecord r[HUSH_SLOTS]; size_t next; };

static BeepRecord* beepRecordOf(BeepMemory& m, const uint8_t mac[6]) {
  for (BeepRecord& r : m.r)
    if (r.used && memcmp(r.mac, mac, 6) == 0) return &r;
  return nullptr;
}

static bool beepWasHere(const BeepRecord& r, float lat, float lon) {
  const float dy = (lat - r.lat) * 111320.0f;
  const float dx = (lon - r.lon) * 111320.0f * cosf(r.lat * 0.01745329f);
  return dx * dx + dy * dy <= HUSH_RADIUS_M * HUSH_RADIUS_M;
}

// A new-alert beep just played. Without a GPS fix there is no place to compare
// with later, so it is not remembered (and can never hold back a later one).
static void beepNote(BeepMemory& m, const uint8_t mac[6], uint32_t now, bool fix,
                     float lat, float lon, int8_t best, uint8_t tier) {
  if (!fix) return;
  BeepRecord* r = beepRecordOf(m, mac);
  if (r && (now - r->at) < HUSH_WINDOW_MS && beepWasHere(*r, lat, lon)) {
    if (best > r->best) r->best = best;      // the same stop: its strongest signal here
    if (tier < r->tier) return;              // a MINOR tick doesn't stretch a MAYBE's time or place
  } else {                                   // new, or a beep somewhere else / long ago: start afresh
    if (!r) {
      r = &m.r[m.next];
      m.next = (m.next + 1) % HUSH_SLOTS;
      memcpy(r->mac, mac, 6);
      r->used = true;
    }
    r->best = best;
  }
  r->tier = tier;
  r->at = now;
  r->lat = lat;
  r->lon = lon;
}

// The strongest signal of an encounter that beeped counts as "before", for it and
// its router's other radios. (Not for a device still held back: it would raise its
// own bar as it comes closer.)
static void beepEncounterBest(BeepMemory& m, const uint8_t mac[6], int8_t best) {
  BeepRecord* r = beepRecordOf(m, mac);
  if (r && best > r->best) r->best = best;
}

// May this encounter's strongest signal be counted so yet? (announced = it has an
// alert, heldBack = hushed, pending = its new-alert sound is waiting for a louder
// one to finish.) Asked about once a second while it is heard. Not while the
// sound is pending: the retry asks beepHush() again, and a bar raised to this
// encounter's own signal would hold back a beep nobody has heard yet.
static bool beepBarWhileHeard(bool announced, bool heldBack, bool pending) {
  return announced && !heldBack && !pending;
}

// The same when the encounter is over (sounded = it was heard at least once). One
// that ended still waiting for its first sound was never heard. One that was
// heard counts, though its return sound is still pending. An alert that made no
// sound for another reason (covered by one just played, muted, ALERT_SOUND)
// is not pending, and counts.
static bool beepBarAtEnd(bool announced, bool heldBack, bool pending, bool sounded) {
  return announced && !heldBack && !(pending && !sounded);
}

// Has it (or another radio of the same router) come HUSH_STRONGER_DB closer than
// before? A beep with no signal of its own (-127: only traffic sent to it was
// heard) is beaten by any real signal: now it is heard itself.
static bool beepCloser(int8_t best, int8_t before) {
  return best > -127 && (before == -127 || best >= before + HUSH_STRONGER_DB);
}

// Hold this beep back? stopped = a fresh GPS fix and under the stopped speed.
// best = its strongest signal this encounter so far (-127 = none, e.g. traffic sent to it).
// tier = what it would sound as.
static bool beepHush(const BeepMemory& m, const uint8_t mac[6], uint32_t now, bool stopped,
                     float lat, float lon, int8_t best, uint8_t tier) {
  if (!stopped) return false;
  bool here = false, own = false;
  int8_t before = -127;                      // the strongest of the router's radios that beeped here
  for (const BeepRecord& r : m.r) {
    if (!r.used || r.tier < tier || (now - r.at) >= HUSH_WINDOW_MS) continue;
    if (memcmp(r.mac, mac, 6) != 0 && !macsAreSiblings(r.mac, mac)) continue;
    if (!beepWasHere(r, lat, lon)) continue;                              // it beeped somewhere else
    here = true;
    if (memcmp(r.mac, mac, 6) == 0) own = true;
    if (r.best > before) before = r.best;
  }
  if (here && !own && before == -127) return true;    // its other radio beeped, no signal to compare with
  return here && !beepCloser(best, before);
}

// A beep was held back and the device is still heard: sound it now? Yes when it
// has come closer, or has come along: along = you have gone HUSH_RADIUS_M while
// hearing it this time, and it beeped that far from here. Not merely because the
// car pulls away (it may have beeped well before the light) or the 15 minutes are
// up: every router at a traffic light would beep as you leave it. since = when the router's
// first radio now in range was first heard (the caller looks): a radio of it
// that has beeped since then has spoken for all of them.
static bool beepRecheck(const BeepMemory& m, const uint8_t mac[6], uint32_t since, bool fix,
                        float lat, float lon, int8_t best, uint8_t tier, bool along) {
  if (!fix) return false;
  bool any = false, here = false;
  int8_t before = -127;
  for (const BeepRecord& r : m.r) {
    if (!r.used || r.tier < tier) continue;
    if (memcmp(r.mac, mac, 6) != 0 && !macsAreSiblings(r.mac, mac)) continue;
    if (static_cast<int32_t>(r.at - since) >= 0) return false;            // beeped in this encounter
    any = true;
    if (!beepWasHere(r, lat, lon)) continue;
    here = true;
    if (r.best > before) before = r.best;
  }
  return any && (here ? beepCloser(best, before) : along);
}
