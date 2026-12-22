// AirWatch: no repeat MAYBE beeps while stopped. Plain C++ (no Arduino calls),
// so tools/hush_test.cpp runs this same code on a PC. Needs airwatch_sigs.h
// first (macsAreSiblings).
//
// While you are stopped, a MAYBE (or quieter) alert does not beep again when
// the same device - or another radio of the same router - already beeped on
// this drive within HUSH_WINDOW_MS and within HUSH_RADIUS_M of here: a faint
// network at the edge of range drops in and out while you wait. It still beeps
// when it comes back HUSH_STRONGER_DB stronger than its best before (getting
// closer), when it beeped somewhere else (it is new here), and whenever you
// are moving or there is no GPS fix. The caller never asks for POLICE.
#pragma once
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>

constexpr uint32_t HUSH_WINDOW_MS   = 15UL * 60UL * 1000UL;
constexpr float    HUSH_RADIUS_M    = 300.0f;   // ~1,000 ft
constexpr int      HUSH_STRONGER_DB = 10;
constexpr size_t   HUSH_SLOTS       = 64;       // beeps remembered this drive (oldest replaced)

struct BeepRecord { uint8_t mac[6]; uint32_t at; float lat, lon; int8_t best; bool used; };
struct BeepMemory { BeepRecord r[HUSH_SLOTS]; size_t next; };

static BeepRecord* beepRecordOf(BeepMemory& m, const uint8_t mac[6]) {
  for (BeepRecord& r : m.r)
    if (r.used && memcmp(r.mac, mac, 6) == 0) return &r;
  return nullptr;
}

// A new-alert beep just played. Without a GPS fix there is no place to compare
// with later, so it is not remembered (and can never hold back a later one).
static void beepNote(BeepMemory& m, const uint8_t mac[6], uint32_t now, bool fix,
                     float lat, float lon, int8_t best) {
  if (!fix) return;
  BeepRecord* r = beepRecordOf(m, mac);
  if (!r) {
    r = &m.r[m.next];
    m.next = (m.next + 1) % HUSH_SLOTS;
    memcpy(r->mac, mac, 6);
    r->best = -127;
    r->used = true;
  }
  r->at = now;
  r->lat = lat;
  r->lon = lon;
  if (best > r->best) r->best = best;
}

// An encounter with a device that alerted is over: its strongest signal counts as "before".
static void beepEncounterBest(BeepMemory& m, const uint8_t mac[6], int8_t best) {
  BeepRecord* r = beepRecordOf(m, mac);
  if (r && best > r->best) r->best = best;
}

// Hold this beep back? stopped = a fresh GPS fix and under the stopped speed.
// best = its strongest signal this encounter so far (-127 = none, e.g. traffic sent to it).
static bool beepHush(const BeepMemory& m, const uint8_t mac[6], uint32_t now, bool stopped,
                     float lat, float lon, int8_t best) {
  if (!stopped) return false;
  for (const BeepRecord& r : m.r) {
    if (!r.used || (now - r.at) >= HUSH_WINDOW_MS) continue;
    if (memcmp(r.mac, mac, 6) != 0 && !macsAreSiblings(r.mac, mac)) continue;
    const float dy = (lat - r.lat) * 111320.0f;
    const float dx = (lon - r.lon) * 111320.0f * cosf(r.lat * 0.01745329f);
    if (dx * dx + dy * dy > HUSH_RADIUS_M * HUSH_RADIUS_M) continue;      // it beeped somewhere else
    if (best > -127 && r.best > -127 && best >= r.best + HUSH_STRONGER_DB) return false;   // closer
    return true;
  }
  return false;
}
