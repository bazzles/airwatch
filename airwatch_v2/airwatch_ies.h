// AirWatch: the information-element parser, in its own file so the same code
// runs on the board and on a PC (tools/ies_test.cpp, with a fuzz loop under
// AddressSanitizer). It reads what a beacon, probe or association frame says
// about its sender: network name, channel, WPS fields, Wi-Fi Direct name,
// drone Remote ID. Every byte of that comes from whoever is transmitting, so
// every read is checked against the length the radio delivered.
// Moved here unchanged from airwatch_v2.ino. Plain C++: no Arduino calls.
#pragma once
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include "airwatch_match.h"
#include "airwatch_sigs.h"
#include "airwatch_p2p.h"

constexpr size_t AIRWATCH_MAX_SSID_LEN        = 32;
static_assert(AIRWATCH_MAX_SSID_LEN == AIRWATCH_FLEET_SSID_MAX, "airwatch_match.h copies names this long");
constexpr size_t MAX_WPS_LEN                  = 32;

// Drone Remote ID: the app code both radios look for, and the Wi-Fi vendor
// element's OUI (the sketch explains them next to BLE_REMOTE_ID_SERVICE).
constexpr uint8_t  REMOTE_ID_APP_CODE    = 0x0D;
constexpr uint32_t WIFI_REMOTE_ID_OUI    = 0xFA0BBC;

static inline void normalizeStringUpper(char* str) {
  for (; *str; ++str) {
    *str = static_cast<char>(toupper(static_cast<unsigned char>(*str)));
  }
}

// Declared before any function that takes it, so the Arduino preprocessor
// does not generate forward prototypes referencing an undefined type.
struct IeParseResult {
  char             ssid[AIRWATCH_MAX_SSID_LEN + 1];
  uint8_t          ssidLen;
  bool             hiddenSsid;      // name present but all zero bytes (a hidden network)
  uint8_t          dsChannel;       // channel the sender says it is on (DS element), 0 = none
  bool             ssidIeSeen;
  bool             wildcardSsid;
  const WPSTarget* wpsMatch;
  size_t           wpsMatchIdx;
  char             wpsText[MAX_WPS_LEN + 1];   // the WPS field that matched, as sent (printable)
  int16_t          wpsStart;
  int16_t          wpsEnd;
  bool             structurallyComplete;
  size_t           bytesConsumed;
  uint16_t         ieCount;
  bool             remoteId;        // drone Remote ID vendor element present
};

// ============================================================
// IE DESERIALIZER (used by both the capture callback and loop())
// ============================================================

static inline void initIeParseResult(IeParseResult& out) {
  memset(&out, 0, sizeof(out));
  out.wpsMatch = nullptr;
  out.wpsMatchIdx = 0;
  out.wpsStart = -1;
  out.wpsEnd = -1;
  out.structurallyComplete = true;
}

static inline void parseRawIEsSingle(const uint8_t* data, size_t len, IeParseResult& out) {
  initIeParseResult(out);
  if (!data || len == 0) return;

  size_t offset = 0;
  while (offset + 2 <= len) {
    const uint8_t tagId  = data[offset];
    const uint8_t tagLen = data[offset + 1];

    if (offset + 2 + tagLen > len) {
      out.structurallyComplete = false;
      out.bytesConsumed = offset;
      return;
    }

    const uint8_t* tagPayload = data + offset + 2;
    ++out.ieCount;

    if (tagId == 0 && !out.ssidIeSeen) {
      out.ssidIeSeen = true;
      out.wildcardSsid = (tagLen == 0);
      if (tagLen > 0) {
        bool allZero = true;
        for (uint8_t k = 0; k < tagLen && allZero; ++k) allZero = (tagPayload[k] == 0);
        if (allZero) {
          out.hiddenSsid = true;          // "hidden": length kept, name blanked - no name to match
        } else {
          const size_t copyLen = (tagLen > AIRWATCH_MAX_SSID_LEN) ? AIRWATCH_MAX_SSID_LEN : tagLen;
          memcpy(out.ssid, tagPayload, copyLen);
          out.ssid[copyLen] = '\0';
          out.ssidLen = static_cast<uint8_t>(copyLen);
        }
      }
    } else if (tagId == 3 && tagLen >= 1) {
      out.dsChannel = tagPayload[0];
    } else if (tagId == 221 && tagLen >= 4) {
      const uint32_t vendorOui = (static_cast<uint32_t>(tagPayload[0]) << 16) |
                                 (static_cast<uint32_t>(tagPayload[1]) << 8)  |
                                  static_cast<uint32_t>(tagPayload[2]);

      if (vendorOui == WIFI_REMOTE_ID_OUI && tagPayload[3] == REMOTE_ID_APP_CODE) out.remoteId = true;

      // Wi-Fi Alliance WPS: OUI 00:50:F2 Subtype 0x04
      if (vendorOui == 0x0050F2 && tagPayload[3] == 0x04) {
        if (out.wpsStart == -1) {
          out.wpsStart = static_cast<int16_t>(offset);
          out.wpsEnd   = static_cast<int16_t>(offset + 2 + tagLen);
        }

        // First the model and device name: a home cable modem's block keeps its
        // "Motorola" fields from matching (wpsConsumerModem).
        bool consumerModem = false;
        {
          // model name and model number: a SURFboard can put "SBG6700AC" in either
          char model[MAX_WPS_LEN + 1] = "", number[MAX_WPS_LEN + 1] = "", name[MAX_WPS_LEN + 1] = "";
          size_t o = 4;
          while (o + 4 <= tagLen) {
            const uint16_t t = (static_cast<uint16_t>(tagPayload[o]) << 8) | tagPayload[o + 1];
            const uint16_t l = (static_cast<uint16_t>(tagPayload[o + 2]) << 8) | tagPayload[o + 3];
            if (o + 4 + l > tagLen) break;
            char* dst = (t == 0x1023) ? model : (t == 0x1024) ? number : (t == 0x1011) ? name : nullptr;
            if (dst) {
              const size_t c = (l > MAX_WPS_LEN) ? MAX_WPS_LEN : l;
              memcpy(dst, tagPayload + o + 4, c);
              dst[c] = '\0';
              normalizeStringUpper(dst);
            }
            o += 4 + l;
          }
          consumerModem = wpsConsumerModem(model, name) || wpsConsumerModem(number, nullptr);
        }

        size_t subOffset = 4;
        while (subOffset + 4 <= tagLen) {
          const uint16_t attrType = (static_cast<uint16_t>(tagPayload[subOffset]) << 8) |
                                     tagPayload[subOffset + 1];
          const uint16_t attrLen  = (static_cast<uint16_t>(tagPayload[subOffset + 2]) << 8) |
                                     tagPayload[subOffset + 3];

          if (subOffset + 4 + attrLen > tagLen) break;
          const uint8_t* attrVal = tagPayload + subOffset + 4;

          const bool isRelevantAttr = (attrType == 0x1011 || // Device Name
                                       attrType == 0x1021 || // Manufacturer
                                       attrType == 0x1023 || // Model Name
                                       attrType == 0x1024);  // Model Number

          if (isRelevantAttr && attrLen > 0) {
            char tempAttr[MAX_WPS_LEN + 1];
            const size_t copyLen = (attrLen > MAX_WPS_LEN) ? MAX_WPS_LEN : attrLen;
            memcpy(tempAttr, attrVal, copyLen);
            tempAttr[copyLen] = '\0';
            normalizeStringUpper(tempAttr);

            size_t hitIdx = 0;
            const WPSTarget* match = matchWPS(tempAttr, &hitIdx);
            if (match && consumerModem && strcmp(match->label, "Motorola Device HW") == 0) match = nullptr;
            if (match) {
              if (!out.wpsMatch ||
                  (match->category == CAT_HIGH_CONF && out.wpsMatch->category != CAT_HIGH_CONF)) {
                out.wpsMatch    = match;
                out.wpsMatchIdx = hitIdx;
                for (size_t k = 0; k < copyLen; ++k) {       // for the journal: wps="..."
                  const uint8_t ch = attrVal[k];
                  out.wpsText[k] = (ch >= 0x20 && ch < 0x7F && ch != '"') ? static_cast<char>(ch) : '.';
                }
                out.wpsText[copyLen] = '\0';
              }
            }
          }
          subOffset += 4 + attrLen;
        }
      }

      // Wi-Fi Direct (airwatch_p2p.h): a printer or laptop can name itself here with
      // no WPS element at all. Its name is matched against the WPS table, the same way.
      const uint8_t* p2pName = nullptr;
      size_t p2pLen = 0;
      if (p2pDeviceName(tagPayload, tagLen, p2pName, p2pLen)) {
        char tempAttr[MAX_WPS_LEN + 1];
        const size_t copyLen = (p2pLen > MAX_WPS_LEN) ? MAX_WPS_LEN : p2pLen;
        memcpy(tempAttr, p2pName, copyLen);
        tempAttr[copyLen] = '\0';
        normalizeStringUpper(tempAttr);
        size_t hitIdx = 0;
        const WPSTarget* match = matchWPS(tempAttr, &hitIdx);
        if (match && (!out.wpsMatch ||
                      (match->category == CAT_HIGH_CONF && out.wpsMatch->category != CAT_HIGH_CONF))) {
          out.wpsMatch    = match;
          out.wpsMatchIdx = hitIdx;
          for (size_t k = 0; k < copyLen; ++k) {
            const uint8_t ch = p2pName[k];
            out.wpsText[k] = (ch >= 0x20 && ch < 0x7F && ch != '"') ? static_cast<char>(ch) : '.';
          }
          out.wpsText[copyLen] = '\0';
        }
      }
    }

    offset += 2 + tagLen;
  }

  out.bytesConsumed = offset;
  out.structurallyComplete = (offset == len);
}

static inline void parseRawIEsFlexible(const uint8_t* data, size_t len, bool allowFcsTrim,
                                IeParseResult& out, bool& usedFcsTrim) {
  IeParseResult full{};
  parseRawIEsSingle(data, len, full);
  usedFcsTrim = false;

  // Trimming the 4-byte FCS can only help a frame that did not parse cleanly.
  if (full.structurallyComplete || !allowFcsTrim || len < 4) {
    out = full;
    return;
  }

  IeParseResult trimmed{};
  parseRawIEsSingle(data, len - 4, trimmed);

  bool chooseTrimmed = false;
  if (trimmed.structurallyComplete && !full.structurallyComplete) {
    chooseTrimmed = true;
  } else if (!trimmed.structurallyComplete && !full.structurallyComplete &&
             trimmed.bytesConsumed > full.bytesConsumed) {
    chooseTrimmed = true;
  }

  if (chooseTrimmed) {
    out = trimmed;
    usedFcsTrim = true;
  } else {
    out = full;
  }
}
