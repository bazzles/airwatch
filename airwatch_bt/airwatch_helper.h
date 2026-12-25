// AirWatch helper boards: what the Bluetooth and the 5 GHz board share.
// Identical copies in airwatch_bt/ and airwatch_c5/ (server/test_smoke.py
// checks). Include after defining, in the sketch:
//   HELPER_ROLE, HELPER_NAME, LINK_RX_PIN, LINK_TX_PIN
// and the hooks below (helperListenStart / helperListenStop / helperConfig).
//
// What it does:
//  - the link to the main board: one sender (loop) for everything, fed by a
//    ring buffer that the radio callbacks fill without ever waiting;
//  - HELLO at start-up and every 10 s, STATUS every second;
//  - firmware updates from the main board (it fetches them at home), checked
//    against their MD5 before they are used;
//  - a crash guard: a new build that crashes three times before it has run a
//    minute is undone (the previous build is still in the other slot).
#pragma once
#include <Arduino.h>
#include <Update.h>
#include <Preferences.h>
#include <esp_ota_ops.h>
#include <esp_chip_info.h>
#include <esp_task_wdt.h>
#include <freertos/ringbuf.h>
#include "airwatch_link.h"

#if __has_include("build_id.h")
  #include "build_id.h"        // written by the log server's builder
#endif
#ifndef AIRWATCH_BUILD
  #define AIRWATCH_BUILD "dev"
#endif
static_assert(CHIP_ESP32S3 == 9 && CHIP_ESP32C3 == 5 && CHIP_ESP32C6 == 13 && CHIP_ESP32C5 == 23,
              "linkChipName() in airwatch_link.h uses these numbers");
static_assert(sizeof(AIRWATCH_BUILD) <= 24, "build name must fit LinkHello.build and the guard's comparison");

static void helperListenStart();               // the sketch's radio on
static void helperListenStop();                // ... off (during an update)
static void helperConfig(const LinkConfig& c); // settings from the main board

// ---- counters (radio callbacks bump them; loop reads them) ----
static volatile uint32_t hHeard = 0, hSent = 0, hShed = 0, hDropped = 0;
static volatile uint32_t hCut = 0;             // sent cut short (the sketch counts them)
static uint8_t           hSetup = LINK_SETUP_OK;   // the setup step that failed (the sketch sets it)
static uint32_t          hChFail = 0, hChFailMask = 0;   // 5 GHz: refused channel changes (loop() only)
static volatile bool     hListening = false;
static uint8_t           hChannel = 0;         // the sketch sets it (5 GHz board)
static uint8_t           hFlags = 0;           // LinkStatus.flags bit 0 (long range), set by the sketch
static uint8_t           hRolledBack = 0;
static uint32_t          hConfigAt = 0;        // millis() of the last CONFIG from the main board
static inline void hBump(volatile uint32_t& c) { __atomic_fetch_add(&c, 1U, __ATOMIC_RELAXED); }

// ---- sending: callbacks queue whole frames, loop() writes them ----
static RingbufHandle_t hRing = nullptr;
constexpr size_t HELPER_RING_BYTES = 48 * 1024;

// From the board's one radio task (the NimBLE host task / the Wi-Fi task),
// never from two: the frame buffer is static (1.2 KB is too much for a radio
// task's stack). Never waits: a full ring = the frame is lost (counted).
static bool helperQueue(uint8_t type, const void* a, size_t aLen, const void* b = nullptr, size_t bLen = 0) {
  static uint8_t frame[LINK_MAX_PAYLOAD + LINK_OVERHEAD];
  const size_t n = linkEncode(frame, type, HELPER_ROLE, a, aLen, b, bLen);
  if (!n || !hRing) return false;
  if (xRingbufferSend(hRing, frame, n, 0) != pdTRUE) { hBump(hDropped); return false; }
  return true;
}

// loop() only: straight out (waits for room on the wire, which is the point).
static void helperSendNow(uint8_t type, const void* a, size_t aLen) {
  static uint8_t frame[LINK_MAX_PAYLOAD + LINK_OVERHEAD];
  const size_t n = linkEncode(frame, type, HELPER_ROLE, a, aLen);
  if (n) Serial1.write(frame, n);
}

static void helperDrain() {
  for (int i = 0; i < 64; ++i) {
    size_t size = 0;
    void* item = xRingbufferReceive(hRing, &size, 0);
    if (!item) return;
    Serial1.write(static_cast<const uint8_t*>(item), size);
    vRingbufferReturnItem(hRing, item);
  }
}

static void helperHello() {
  LinkHello h{};
  h.proto = LINK_PROTO;
  h.role = HELPER_ROLE;
  strlcpy(h.build, AIRWATCH_BUILD, sizeof(h.build));
  h.uptimeMs = millis();
  h.resetReason = static_cast<uint8_t>(esp_reset_reason());
  h.rolledBack = hRolledBack;
  esp_chip_info_t ci;
  esp_chip_info(&ci);
  h.chip = static_cast<uint8_t>(ci.model);
  helperSendNow(LINK_HELLO, &h, sizeof(h));
}

static void helperStatus() {
  LinkStatus s{};
  s.uptimeMs = millis();
  s.heard = hHeard; s.sent = hSent; s.shed = hShed; s.dropped = hDropped;
  s.freeHeapKb = static_cast<uint16_t>(ESP.getFreeHeap() / 1024);
  s.channel = hChannel;
  s.flags = hFlags | (hListening ? 2 : 0);
  s.setup = hSetup;
  s.cut = hCut;
  s.chFail = hChFail;
  s.chFailMask = hChFailMask;
  helperSendNow(LINK_STATUS, &s, sizeof(s));
}

// ---- crash guard ----
// "pending" = a build installed by an update that has not yet run a minute.
static void helperGuardBoot() {
  Preferences p;
  if (!p.begin("guard", false)) return;
  hRolledBack = p.getUChar("rolled", 0);
  const String pending = p.getString("pending", "");
  if (pending == AIRWATCH_BUILD) {
    const esp_reset_reason_t r = esp_reset_reason();
    const bool crash = r == ESP_RST_PANIC || r == ESP_RST_INT_WDT || r == ESP_RST_TASK_WDT || r == ESP_RST_WDT;
    if (crash) {
      const uint8_t tries = p.getUChar("tries", 0) + 1;
      p.putUChar("tries", tries);
      if (tries >= 3) {
        const esp_partition_t* other = esp_ota_get_next_update_partition(nullptr);
        if (other && esp_ota_set_boot_partition(other) == ESP_OK) {
          p.putString("pending", "");
          p.putUChar("tries", 0);
          p.putUChar("rolled", 1);
          p.end();
          Serial.printf("[%s] build %s crashed 3 times: back to the previous one\n", HELPER_NAME, AIRWATCH_BUILD);
          delay(100);
          esp_restart();
        }
      }
    }
  }
  p.end();
}

// A build installed over the link is kept once it has run a minute AND heard
// the main board. One that runs but never hears it (a broken link would leave
// the board reachable only by USB) goes back to the previous build after 3 min.
static void helperGuardTick(uint32_t now) {
  static bool done = false;
  static uint32_t lastCheck = 0;
  if (done || now < 60000 || now - lastCheck < 5000) return;
  lastCheck = now;
  Preferences p;
  if (!p.begin("guard", false)) return;
  if (p.getString("pending", "") != AIRWATCH_BUILD) {
    // Not a fresh update. An old "undid an update" note has been reported by
    // now (it is in every HELLO for a minute): clear it once the main board
    // has heard this build, so it is not repeated for ever.
    if (hRolledBack && hConfigAt) {
      p.putUChar("rolled", 0);
      hRolledBack = 0;
      done = true;
    } else if (!hRolledBack) {
      done = true;
    }
  } else if (hConfigAt) {
    p.putString("pending", "");
    p.putUChar("tries", 0);
    p.putUChar("rolled", 0);
    hRolledBack = 0;
    done = true;
    Serial.printf("[%s] build %s ran a minute and talks to the main board: kept\n", HELPER_NAME, AIRWATCH_BUILD);
  } else if (now >= 180000) {
    const esp_partition_t* other = esp_ota_get_next_update_partition(nullptr);
    if (other && esp_ota_set_boot_partition(other) == ESP_OK) {
      p.putString("pending", "");
      p.putUChar("tries", 0);
      p.putUChar("rolled", 1);
      p.end();
      Serial.printf("[%s] build %s never heard the main board in 3 min: back to the previous one\n",
                    HELPER_NAME, AIRWATCH_BUILD);
      delay(100);
      esp_restart();
    }
    done = true;
  }
  p.end();
}

// ---- loop() watchdog: 5 s normally, 30 s while an update comes in ----
// Writing the update erases flash a block at a time (well under a second
// each), so 5 s is plenty in theory; the margin keeps a slow flash or a busy
// moment from turning an update into a "crash" (which counts towards undoing it).
constexpr uint32_t HELPER_WDT_MS        = 5000;
constexpr uint32_t HELPER_WDT_UPDATE_MS = 30000;
static void helperWdt(uint32_t ms) {
  esp_task_wdt_config_t cfg = {};
  cfg.timeout_ms = ms;
  cfg.idle_core_mask = 0;
#ifdef CONFIG_ESP_TASK_WDT_CHECK_IDLE_TASK_CPU0
  cfg.idle_core_mask |= 1U << 0;
#endif
#ifdef CONFIG_ESP_TASK_WDT_CHECK_IDLE_TASK_CPU1
  cfg.idle_core_mask |= 1U << 1;
#endif
  cfg.trigger_panic = true;
  if (esp_task_wdt_reconfigure(&cfg) != ESP_OK) esp_task_wdt_init(&cfg);   // as the main firmware
}

// ---- updates from the main board ----
static bool     hUpdating = false;
static uint32_t hUpdSize = 0, hUpdGot = 0, hUpdLastAt = 0;
static char     hUpdBuild[24] = "";

static void helperUpdReply(uint8_t code, uint32_t offset) {
  LinkUpdReply r{code, offset};
  helperSendNow(LINK_UPD_REPLY, &r, sizeof(r));
}

static void helperUpdStop(const char* why) {
  if (!hUpdating) return;
  Update.abort();
  hUpdating = false;
  helperWdt(HELPER_WDT_MS);
  Serial.printf("[%s] update stopped: %s\n", HELPER_NAME, why);
  helperListenStart();
}

static void helperHandle(const LinkParser& p) {
  if (p.role() != HELPER_ROLE && p.role() != LINK_ROLE_ALL) return;   // for the other helper
  const uint8_t* d = p.payload();
  const size_t n = p.len();
  switch (p.type()) {
    case LINK_CONFIG:
      if (n >= sizeof(LinkConfig)) {
        LinkConfig c;
        memcpy(&c, d, sizeof(c));
        hConfigAt = millis();
        helperConfig(c);
      }
      break;
    case LINK_UPD_BEGIN: {
      if (n < sizeof(LinkUpdBegin)) break;
      LinkUpdBegin b;
      memcpy(&b, d, sizeof(b));
      b.md5[32] = '\0';
      b.build[sizeof(b.build) - 1] = '\0';
      if (hUpdating) Update.abort();
      helperWdt(HELPER_WDT_UPDATE_MS);
      esp_task_wdt_reset();                              // the whole 30 s from here
      helperListenStop();
      {                                                  // drop what the radio queued: not needed now
        size_t sz = 0;
        void* it;
        while ((it = xRingbufferReceive(hRing, &sz, 0)) != nullptr) vRingbufferReturnItem(hRing, it);
      }
      if (!Update.begin(b.size, U_FLASH)) {
        Serial.printf("[%s] update refused: %s\n", HELPER_NAME, Update.errorString());
        helperUpdReply(LINK_UPD_ERR, 0);
        helperWdt(HELPER_WDT_MS);
        helperListenStart();
        break;
      }
      if (!Update.setMD5(b.md5)) {                        // never flash a build it cannot check
        Update.abort();
        Serial.printf("[%s] update refused: bad checksum string\n", HELPER_NAME);
        helperUpdReply(LINK_UPD_ERR, 0);
        helperWdt(HELPER_WDT_MS);
        helperListenStart();
        break;
      }
      hUpdating = true;
      hUpdSize = b.size;
      hUpdGot = 0;
      hUpdLastAt = millis();
      strlcpy(hUpdBuild, b.build, sizeof(hUpdBuild));
      Serial.printf("[%s] update to %s: %lu bytes coming\n", HELPER_NAME, hUpdBuild, static_cast<unsigned long>(b.size));
      helperUpdReply(LINK_UPD_OK, 0);
      break;
    }
    case LINK_UPD_DATA: {
      if (!hUpdating || n < sizeof(LinkUpdData)) { helperUpdReply(LINK_UPD_ERR, hUpdGot); break; }
      LinkUpdData h;
      memcpy(&h, d, sizeof(h));
      const size_t len = n - sizeof(h);
      hUpdLastAt = millis();
      if (h.offset == hUpdGot && len > 0 && len <= hUpdSize - hUpdGot) {
        esp_task_wdt_reset();
        if (Update.write(const_cast<uint8_t*>(d + sizeof(h)), len) != len) {
          helperUpdReply(LINK_UPD_ERR, hUpdGot);
          helperUpdStop(Update.errorString());
          break;
        }
        hUpdGot += len;
      }
      helperUpdReply(LINK_UPD_OK, hUpdGot);   // where it has got to: the main board sends from there
      break;
    }
    case LINK_UPD_END: {
      if (!hUpdating) { helperUpdReply(LINK_UPD_ERR, 0); break; }
      const bool complete = (hUpdGot == hUpdSize);
      esp_task_wdt_reset();
      // The crash guard's note goes in BEFORE the step that makes the new build
      // the one to start (Update.end()). It was written after: power going
      // between the two left a new build running with no guard, and one that
      // crashed at every start could then only be rescued over USB. The note
      // names the new build, so if the install fails or the power goes first,
      // this build (another name) does not take it for its own; it is cleared
      // below all the same.
      if (complete) {
        Preferences g;
        if (g.begin("guard", false)) {
          g.putString("pending", hUpdBuild);
          g.putUChar("tries", 0);
          g.putUChar("rolled", 0);
          g.end();
        }
      }
      if (complete && Update.end()) {
        hUpdating = false;
        helperUpdReply(LINK_UPD_DONE, hUpdGot);
        Serial.printf("[%s] update %s checked and installed: restarting\n", HELPER_NAME, hUpdBuild);
        Serial1.flush();
        delay(200);
        ESP.restart();
      }
      if (complete) {                          // not installed after all: no build is on trial
        Preferences g;
        if (g.begin("guard", false)) {
          g.putString("pending", "");
          g.putUChar("rolled", hRolledBack);   // as it was (still being reported, or not)
          g.end();
        }
      }
      const bool md5Bad = complete && Update.getError() == UPDATE_ERROR_MD5;
      helperUpdReply(md5Bad ? LINK_UPD_BADMD5 : LINK_UPD_ERR, hUpdGot);
      helperUpdStop(md5Bad ? "checksum wrong" : "incomplete");
      break;
    }
    case LINK_UPD_ABORT:
      helperUpdStop("the main board stopped it");
      break;
    default:
      break;
  }
}

static LinkParser hParser;

// Call at the end of setup(): a loop() that stops (a radio driver hang, a
// stuck write) then restarts the board within the watchdog time, as a crash,
// and a bad update is undone.
static void helperWatchdogOn() { helperWdt(HELPER_WDT_MS); enableLoopWDT(); }

// setup() itself is watched too, from its first lines, with a longer time: a
// new build whose radio start-up never returns used to sit there for good,
// never counted as a crash, so the update was never undone and the board
// could only be rescued over USB.
constexpr uint32_t HELPER_SETUP_WDT_MS = 30000;

static void helperBegin() {
  helperGuardBoot();
  helperWdt(HELPER_SETUP_WDT_MS);
  enableLoopWDT();
  hRing = xRingbufferCreate(HELPER_RING_BYTES, RINGBUF_TYPE_NOSPLIT);
  Serial1.setRxBufferSize(8192);
  Serial1.setTxBufferSize(8192);
  Serial1.begin(LINK_BAUD, SERIAL_8N1, LINK_RX_PIN, LINK_TX_PIN);
  helperHello();
}

// loop(): the link, the update timeout, the guard, HELLO / STATUS.
static void helperTick(uint32_t now) {
  int avail = Serial1.available();
  // A frame from the main board cut off on the wire (it restarted in the middle
  // of one): given up after a pause, so the settings frames after it are not
  // held back for minutes (LinkParser::idle in airwatch_link.h).
  static uint32_t rxAt = 0;
  if (avail > 0) {
    rxAt = millis();
  } else if (hParser.midFrame() && millis() - rxAt >= LINK_IDLE_MS) {
    hParser.idle([](const LinkParser& f) { helperHandle(f); });
  }
  while (avail-- > 0) {
    hParser.feed(static_cast<uint8_t>(Serial1.read()), [](const LinkParser& f) { helperHandle(f); });
  }
  // A fresh clock, and signed: a frame handled just above (the update's BEGIN
  // or a piece) stamps hUpdLastAt with a later millis() than `now`, and
  // now - hUpdLastAt would wrap round to ~49 days and stop the update at once.
  // (Until Dec 2026 it did: every update over the link stopped on its first
  // pieces, at 0 bytes on the Bluetooth board, at 1,024 on the 5 GHz board.)
  if (hUpdating && static_cast<int32_t>(millis() - hUpdLastAt) > 15000)
    helperUpdStop("nothing from the main board for 15 s");
  if (!hUpdating) helperDrain();
  helperGuardTick(now);
  static uint32_t lastStatus = 0, lastHello = 0;
  if (now - lastStatus >= 1000) { lastStatus = now; helperStatus(); }
  if (now - lastHello >= 10000) { lastHello = now; helperHello(); }
}
