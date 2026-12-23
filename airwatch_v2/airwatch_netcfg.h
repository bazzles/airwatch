// How a Wi-Fi network is set up, read from its beacon or probe answer: channel
// width and security. Logged as net= (marks, samples, the full record); nothing
// alerts on it. Tested on a PC by tools/netcfg_test.cpp.
//
// Why: a Cradlepoint is only a MAYBE, because utility fleets use them too. Axon
// tells agencies how to set up the router for its in-car cameras: 5 GHz only,
// 20 MHz wide, WPA2 with a password, not on a radar channel, the name perhaps
// hidden. Logged for every network, the signature finder can show whether those
// settings tell police routers from the others.
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>

struct NetCfg {
  uint8_t width;      // 0 = not known, else one of NET_W_...
  uint8_t security;   // NET_SEC_... bits, 0 = not known
};

enum : uint8_t { NET_W_20 = 1, NET_W_40, NET_W_80, NET_W_160, NET_W_80P80 };
enum : uint8_t {
  NET_SEC_NONE = 0x01,   // neither WPA nor WPA2/3 (open; old WEP looks the same here)
  NET_SEC_WPA  = 0x02,   // the first WPA only
  NET_SEC_PSK  = 0x04,   // WPA2 with a password
  NET_SEC_ENT  = 0x08,   // WPA2/3 with accounts (802.1X)
  NET_SEC_SAE  = 0x10,   // WPA3 with a password
  NET_SEC_OWE  = 0x20,   // encrypted without a password
  NET_SEC_OTHER= 0x40,   // RSN with something else
};

// VHT Operation width 1: the centres of its two 80 MHz halves (second 0 = one half only).
inline uint8_t netCfgVhtWidth(uint8_t seg0, uint8_t seg1) {
  const int gap = seg1 ? (seg1 > seg0 ? seg1 - seg0 : seg0 - seg1) : 0;
  return gap == 0 ? NET_W_80 : gap == 8 ? NET_W_160 : NET_W_80P80;
}

// The information elements of a beacon or probe answer (from the network name
// on). whole = false: the frame was cut short, so an element not found may still
// have been there, and nothing is concluded from its absence.
inline NetCfg netCfgParse(const uint8_t* ies, size_t len, bool whole) {
  NetCfg c = {0, 0};
  bool wpa1 = false, rsn = false, ht40 = false, htOp = false;
  uint8_t vhtWidth = 0, htSeg = 0, seg0 = 0;
  bool vht80 = false;
  size_t off = 0;
  while (off + 2 <= len) {
    const uint8_t id = ies[off], n = ies[off + 1];
    const uint8_t* p = ies + off + 2;
    if (off + 2 + n > len) { whole = false; break; }
    if (id == 61 && n >= 2) {                                // HT Operation: a second channel, and its use allowed
      htOp = true;
      const uint8_t second = p[1] & 0x03;
      ht40 = (second == 1 || second == 3) && (p[1] & 0x04);
      // some 160 MHz networks give the second centre here, not in VHT Operation
      if (n >= 4) htSeg = static_cast<uint8_t>(((p[2] | (p[3] << 8)) >> 5) & 0xFF);
    } else if (id == 192 && n >= 3) {                        // VHT Operation
      if (p[0] == 1) {
        vhtWidth = netCfgVhtWidth(p[1], p[2]);
        vht80 = p[2] == 0;
        seg0 = p[1];
      } else if (p[0] == 2) {
        vhtWidth = NET_W_160;
      } else if (p[0] == 3) {
        vhtWidth = NET_W_80P80;
      }
    } else if (id == 48) {                                   // RSN: version, group cipher, pairwise ciphers, AKMs
      rsn = true;
      size_t at = 2 + 4;
      if (at + 2 <= n) {
        at += 2 + 4 * static_cast<size_t>(p[at] | (p[at + 1] << 8));
        if (at + 2 <= n) {
          size_t count = static_cast<size_t>(p[at] | (p[at + 1] << 8));
          at += 2;
          for (; count && at + 4 <= n; --count, at += 4) {
            if (p[at] != 0x00 || p[at + 1] != 0x0F || p[at + 2] != 0xAC) { c.security |= NET_SEC_OTHER; continue; }
            switch (p[at + 3]) {
              case 2: case 4: case 6:                       c.security |= NET_SEC_PSK; break;
              case 1: case 3: case 5: case 11: case 12: case 13: c.security |= NET_SEC_ENT; break;
              case 8: case 9: case 24: case 25:             c.security |= NET_SEC_SAE; break;
              case 18:                                      c.security |= NET_SEC_OWE; break;
              default:                                      c.security |= NET_SEC_OTHER; break;
            }
          }
        }
      }
      if (!c.security) c.security = NET_SEC_OTHER;
    } else if (id == 221 && n >= 4 && p[0] == 0x00 && p[1] == 0x50 && p[2] == 0xF2 && p[3] == 0x01) {
      wpa1 = true;
    }
    off += 2 + static_cast<size_t>(n);
  }
  if (!rsn && whole) c.security = wpa1 ? NET_SEC_WPA : NET_SEC_NONE;
  if (vht80) vhtWidth = netCfgVhtWidth(seg0, htSeg);
  if (vhtWidth)   c.width = vhtWidth;
  else if (htOp && !ht40) c.width = NET_W_20;
  else if (htOp && whole) c.width = NET_W_40;                // cut short: it may be 80 or more
  else if (whole) c.width = NET_W_20;                        // no HT at all: 802.11a/b/g
  return c;
}

// "20/psk", "80/psk+sae", "40/ent"; "" when neither is known, "?" for one that is not.
inline const char* netCfgText(const NetCfg& c, char (&out)[32]) {
  static const char* const W[] = {"?", "20", "40", "80", "160", "80+80"};
  static const struct { uint8_t bit; const char* name; } S[] = {
    {NET_SEC_NONE, "open"}, {NET_SEC_WPA, "wpa1"}, {NET_SEC_PSK, "psk"}, {NET_SEC_ENT, "ent"},
    {NET_SEC_SAE, "sae"}, {NET_SEC_OWE, "owe"}, {NET_SEC_OTHER, "other"}};
  out[0] = '\0';
  if (!c.width && !c.security) return out;
  size_t n = static_cast<size_t>(snprintf(out, sizeof(out), "%s/", W[c.width <= NET_W_80P80 ? c.width : 0]));
  bool any = false;
  for (const auto& s : S)
    if ((c.security & s.bit) && n < sizeof(out)) {
      n += static_cast<size_t>(snprintf(out + n, sizeof(out) - n, "%s%s", any ? "+" : "", s.name));
      any = true;
    }
  if (!any && n + 1 < sizeof(out)) { out[n] = '?'; out[n + 1] = '\0'; }
  return out;
}
