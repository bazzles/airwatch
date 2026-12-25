// AirWatch: where home is, learned from the GPS while parked next to your own
// Wi-Fi. The pure part, in its own file so the same code runs on the board and
// on a PC (tools/homespot_test.cpp). Plain C++: no Arduino calls.
#pragma once
#include <cmath>
#include <cstdint>

// (moved here unchanged from airwatch_v2.ino)
static inline float metersBetween(float aLat, float aLon, float bLat, float bLon) {
  const float dy = (aLat - bLat) * 111320.0f;
  const float dx = (aLon - bLon) * 111320.0f * cosf(aLat * 0.01745329f);
  return sqrtf(dx * dx + dy * dy);
}

// The home spot was taken from whichever single fix was current when the stop
// had lasted long enough. A receiver that has just woken, or sits under a
// carport, can report a position hundreds of metres off for a second or two
// while saying it is stopped: one such fix was learned as home, or, parked at
// home for five minutes, read as "you moved" and replaced the spot. Now the
// position itself has to hold: every fix within HOME_SPOT_HOLD_M of where the
// count began, for the whole time. A fix further off starts the count again
// from there, so a jump that does not last is never used.
constexpr float HOME_SPOT_HOLD_M = 30.0f;
struct HomeSpotVote {
  float    lat = 0, lon = 0;   // where the count began
  uint32_t since = 0;          // millis() then
  bool     on = false;
};
static inline void homeVoteClear(HomeSpotVote& v) { v.on = false; }
// One stopped fix next to your Wi-Fi: how long (ms) the position has held.
static inline uint32_t homeVoteHeld(HomeSpotVote& v, uint32_t now, float lat, float lon) {
  if (!v.on || metersBetween(lat, lon, v.lat, v.lon) > HOME_SPOT_HOLD_M) {
    v.lat = lat; v.lon = lon; v.since = now; v.on = true;
  }
  return now - v.since;
}

// Parked next to your Wi-Fi d metres from the saved spot (not far enough to
// have moved house): the share of the way the saved spot moves toward today's,
// once per power-up. Close by, a fifth (parking is not always in the same
// place). Beyond joinM, the distance within which the board joins the Wi-Fi at
// once, the saved spot is plainly off (a wrong HOME_LAT / HOME_LON, a bad
// first fix): a fifth a day left the board several drives outside its own
// home area, where it does not join at all, so it goes half way.
static inline float homeRefineShare(float d, float joinM) {
  return d <= 10.0f ? 0.0f : d <= joinM ? 0.2f : 0.5f;
}
