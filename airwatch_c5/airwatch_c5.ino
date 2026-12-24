/*
 * AirWatch 5 GHz board (Seeed XIAO ESP32-C5)
 * ==========================================
 * The three-board AirWatch (docs/perfboard.md): this board listens to 5 GHz
 * Wi-Fi and passes the frames it hears to the main board, which matches them
 * against the same signatures as its own 2.4 GHz frames (makers, network
 * names, WPS, the Fire/EMS filter, quiet routers), alerts and logs them.
 *
 * It never transmits: listen-only mode on 5 GHz, it never joins a network.
 * Fit a DUAL-BAND antenna (2.4/5 GHz).
 *
 * Channels: the ones vehicle routers use (36-48, 149-165), 120 ms each (a
 * round ~1.1 s), plus one of the radar-shared (DFS) channels after each
 * round; and a target's channel between the others while the main board asks
 * (LinkConfig.focus5g). Driving fast (LINK_CFG_FAST) the radar channels can
 * get less time (DFS_EVERY_FAST; 1 = no change, the setting in use).
 *
 * First install by USB (once; after that the main board updates it at home):
 *   arduino-cli compile --fqbn esp32:esp32:XIAO_ESP32C5 --upload -p PORT airwatch_c5
 *
 * USB serial (115200), for checking it on the bench: a summary every 10 s.
 *   s summary now | l36 stay on channel 36 (l0 = cycle) | d radar channels on/off
 *   c count control frames, a bench test | h help
 *
 * Wires: D6 (TX) -> main board D9, D7 (RX) <- main board D8, 5V, GND.
 */
#include <Arduino.h>
#include <WiFi.h>
#include <esp_wifi.h>

#define HELPER_ROLE  LINK_ROLE_C5
#define HELPER_NAME  "5G"
#define LINK_RX_PIN  D7          // <- main board D8 (GPIO12)
#define LINK_TX_PIN  D6          // -> main board D9 (GPIO11)
#include "airwatch_helper.h"
#include "airwatch_rx.h"

// ---------------- channel plan ----------------
static const uint8_t BASE_CH[] = {36, 40, 44, 48, 149, 153, 157, 161, 165};
static const uint8_t DFS_CH[]  = {52, 56, 60, 64, 100, 104, 108, 112, 116, 120, 124, 128, 132, 136, 140, 144};
constexpr size_t NUM_BASE = sizeof(BASE_CH), NUM_DFS = sizeof(DFS_CH);
constexpr uint32_t DWELL_MS = 120;     // > one beacon interval (102.4 ms) + the channel change; no Bluetooth sharing the radio here
// Radar (DFS) channels: one per DFS_EVERY rounds (1 = after every round). Each
// is revisited only every 16 rounds; a larger DFS_EVERY gives the base
// channels more of the time (moving routers rarely use radar channels).
constexpr uint32_t DFS_EVERY = 1;     // every round, as before (tools/sched_sim.py: no case worse, ch100 0.33 -> 0.39 at 10 s)
// ... and while the main board says the car is driving fast (LINK_CFG_FAST).
// 1 = the same as DFS_EVERY: the owner keeps the radar channels at full rate at
// any speed. 5 would give the base channels more of a pass at speed
// (sched_sim.py, "5GHz fast": ch36 0.86 -> 0.89 at 2 s, 0.62 -> 0.67 at 1 s)
// at the radar channels' cost (ch100 0.39 -> 0.08 at 10 s).
constexpr uint32_t DFS_EVERY_FAST = 1;
static bool driveFast = false;         // the main board's last CONFIG (loop() only)
static bool dfsOn = true;
// Focus (LinkConfig.focus5g): a channel the main board wants revisited between
// the other stops, for a target it is waiting on or alerting on.
static volatile uint8_t  focusCh = 0;  // read by the Wi-Fi callback too
static volatile uint32_t focusAt = 0;  // millis() of the last CONFIG that set it
// On the focus channel the repeat filter lets the same device through this
// often (the main board asked for these visits: its signal, timeline, presence)
constexpr uint32_t FOCUS_REPEAT_MS = 200;
static uint32_t focusStops = 0;
static uint8_t  refusedFocus = 0;      // a focus channel the radio refused: not tried again while asked for
static uint8_t lockedCh = 0;           // 0 = cycle
static volatile uint8_t curCh = 36;
static volatile uint32_t perCh[166];

// ---------------- what is passed on ----------------
// The main board reads the same parts of a frame as it does from its own
// radio: the whole frame for beacons, probes and joins (their elements:
// names, makers, WPS), the header for everything else. The same frame type
// from the same device within a moment is a repeat and is left out: once a
// second per network is plenty for presence and signal strength.
constexpr size_t WIFI_FULL_MAX = 36 + 1028 + 4;   // the main board reads elements up to 1028 bytes
constexpr size_t HEADER_BYTES  = 32;
constexpr size_t REPEAT_SLOTS  = 2048;
static uint32_t repKey[REPEAT_SLOTS];
static uint32_t repAt[REPEAT_SLOTS];

static uint32_t fnv(const uint8_t* p, size_t n, uint32_t h = 2166136261UL) {
  while (n--) h = (h ^ *p++) * 16777619UL;
  return h;
}

static bool isRepeat(uint32_t key, uint32_t windowMs, uint32_t now) {
  if (key == 0) key = 1;
  const size_t slot = key % REPEAT_SLOTS;
  if (repKey[slot] == key && now - repAt[slot] < windowMs) return true;
  repKey[slot] = key;
  repAt[slot] = now;
  return false;
}

// It did not go out (link busy): the next one is not a repeat.
static void forgetRepeat(uint32_t key) {
  if (key == 0) key = 1;
  if (repKey[key % REPEAT_SLOTS] == key) repKey[key % REPEAT_SLOTS] = 0;
}

// What the driver says about each frame, against the frame itself (Wi-Fi task
// writes, the summary reads).
static FrameCheck frameCheck;
// Bench only (console command c): are RTS / Block Ack frames delivered at all?
// They name their sender, so they could show devices whose data frames cannot
// be read. Counted here, never sent on.
static volatile bool ctrlOn = false;
static volatile uint32_t ctrlRts = 0, ctrlBar = 0, ctrlBa = 0, ctrlOther = 0;

// Wi-Fi task: decide and queue, never wait.
static void onFrame(void* buf, wifi_promiscuous_pkt_type_t type) {
  const wifi_promiscuous_pkt_t* p = static_cast<const wifi_promiscuous_pkt_t*>(buf);
  if (!p || p->rx_ctrl.rx_state != 0) return;
  const size_t sig = p->rx_ctrl.sig_len;          // with the 4-byte FCS
  // Announced without contents (MIMO frames the radio cannot read): the bytes
  // here would be left over from an earlier frame.
  if (!frameCheck.hasContents(type == WIFI_PKT_MISC, p->rx_ctrl.dump_len)) return;
  const uint8_t* f = p->payload;
  if (ctrlOn && sig >= 2 && ((f[0] >> 2) & 3) == 1) {          // RTS and Block Ack requests are shorter than 28 bytes
    switch (f[0] >> 4) {
      case 8:  hBump(ctrlBar); break;
      case 9:  hBump(ctrlBa); break;
      case 11: hBump(ctrlRts); break;
      default: hBump(ctrlOther); break;
    }
    return;
  }
  if (sig < 28) return;
  // The driver kept fewer bytes than the frame had (dump_len, once it is known to
  // be filled in): past them the buffer holds an earlier frame. Only what it kept
  // goes on, and counts as cut.
  const size_t dump = p->rx_ctrl.dump_len;
  const size_t avail = (dump >= 28 && dump < sig) ? dump : sig;
  const uint8_t ftype = (f[0] >> 2) & 3, sub = (f[0] >> 4) & 0xF;   // the frame says; the driver's type is unreliable
  hBump(hHeard);
  const uint8_t ch = curCh;
  frameCheck.compare(type == WIFI_PKT_MGMT ? 0 : type == WIFI_PKT_CTRL ? 1 : type == WIFI_PKT_DATA ? 2 : 3, ftype,
                     sig, p->rx_ctrl.dump_len, p->rx_ctrl.channel, ch);
  if (ch < sizeof(perCh) / sizeof(perCh[0])) perCh[ch] = perCh[ch] + 1;
  if (ftype != 0 && ftype != 2) return;            // control frames: nothing to match

  size_t fwd;
  bool cut = false;                                // elements past the limit do not go over
  uint32_t key, windowMs;
  const uint32_t now = millis();
  if (ftype == 0) {
    const bool elements = (sub == 8 || sub == 5 || sub == 4 || sub == 0 || sub == 2);
    fwd = std::min(avail, elements ? WIFI_FULL_MAX : static_cast<size_t>(64));
    cut = elements && (avail > WIFI_FULL_MAX || avail + 4 < sig);
    key = fnv(f + 10, 6, fnv(&sub, 1));            // the sender
    switch (sub) {
      case 8:  windowMs = 1000; break;             // beacon
      case 5:  windowMs = 1000; key = fnv(f + 4, 6, key); break;   // probe answer, per asker
      case 4: {                                    // probe: per name asked for
        windowMs = 500;
        if (avail >= 26 && f[24] == 0) key = fnv(f + 26, std::min<size_t>(f[25], std::min<size_t>(32, avail - 26)), key);
        break;
      }
      case 0: case 2: windowMs = 200; key = fnv(f + 16, 6, key); break;   // join requests, per router (a roam to another is new)
      default: windowMs = 500; key = fnv(f + 4, 6, key); break;
    }
  } else {
    fwd = std::min(avail, HEADER_BYTES);
    key = fnv(f + 10, 6, fnv(f + 4, 6, 0x5A5A5A5AUL));   // per sender and receiver
    windowMs = 500;
  }
  {
    const uint8_t fc = focusCh;
    if (fc && ch == fc && static_cast<int32_t>(now - focusAt) < static_cast<int32_t>(LINK_FOCUS_TTL_MS) &&
        windowMs > FOCUS_REPEAT_MS)
      windowMs = FOCUS_REPEAT_MS;
  }
  if (isRepeat(key, windowMs, now)) { hBump(hShed); return; }

  LinkWifiHdr h{};
  h.channel = ch;
  h.rssi = p->rx_ctrl.rssi;
  h.pktType = ftype == 0 ? 0 : 2;
  h.sigLen = static_cast<uint16_t>(sig);
  if (helperQueue(LINK_WIFI_FRAME, &h, sizeof(h), f, fwd)) {
    hBump(hSent);
    if (cut) hBump(hCut);
  } else {
    forgetRepeat(key);
  }
}

// The channel frames are tagged with changes only once the radio has really
// moved: a refused channel leaves it (and the tag) where it was.
static bool setChannel(uint8_t ch) {
  const esp_err_t err = esp_wifi_set_channel(ch, WIFI_SECOND_CHAN_NONE);
  if (err != ESP_OK) {
    static uint8_t warned = 0;
    if (warned < 5) { ++warned; Serial.printf("[5G] channel %u refused: %s\n", ch, esp_err_to_name(err)); }
    return false;
  }
  curCh = ch;
  hChannel = ch;
  return true;
}

// Setup problems: the first step that failed is reported (STATUS.setup); the
// country and band steps happen once at start-up, the rest on every start.
static uint8_t setupStatic = LINK_SETUP_OK;      // country / band / filter (setup())

static bool setupStep(esp_err_t err, uint8_t step, const char* what) {
  if (err == ESP_OK) return true;
  Serial.printf("[5G] SETUP FAILED: %s: %s\n", what, esp_err_to_name(err));
  if (hSetup == LINK_SETUP_OK) hSetup = step;
  return false;
}

// "Listening" only when the whole path is up: the callback, listening mode
// and the channel all took (a radio in listening mode with no callback, or on
// no channel, hears nothing).
static void helperListenStart() {
  hSetup = setupStatic;
  bool ok = setupStep(esp_wifi_set_promiscuous_rx_cb(&onFrame), LINK_SETUP_5G_CALLBACK, "frame callback");
  ok = setupStep(esp_wifi_set_promiscuous(true), LINK_SETUP_5G_PROMISC, "listening mode") && ok;
  if (ok && !setChannel(curCh ? curCh : 36)) {
    if (hSetup == LINK_SETUP_OK) hSetup = LINK_SETUP_5G_CHANNEL;
    ok = false;
  }
  hListening = ok && setupStatic != LINK_SETUP_5G_FILTER;
}

static void helperListenStop() {
  esp_wifi_set_promiscuous(false);
  hListening = false;
}

static void helperConfig(const LinkConfig& c) {
  const uint8_t ch = (c.focus5g >= 32 && link5gIndex(c.focus5g) >= 0) ? c.focus5g : 0;
  if (ch != focusCh) refusedFocus = 0;
  focusCh = ch;
  focusAt = millis();
  driveFast = (c.flags & LINK_CFG_FAST) != 0;
}

// Rounds per radar channel now. The main board repeats its setting every 5 s;
// not heard for a while = the normal plan.
static uint32_t dfsEvery(uint32_t now) {
  const bool fast = driveFast && hConfigAt && static_cast<int32_t>(now - hConfigAt) < 12000;
  return fast ? DFS_EVERY_FAST : DFS_EVERY;
}

static void hop(uint32_t now) {
  static uint32_t lastHop = 0;
  static size_t baseIdx = 0, dfsIdx = 0, rounds = 0;
  static bool onFocus = false;         // this stop was a focus visit
  if (lockedCh || hUpdating || now - lastHop < DWELL_MS) return;
  lastHop = now;
  // signed: focusAt can be a moment after `now` (set by a CONFIG handled since)
  const uint8_t focus = (focusCh && static_cast<int32_t>(now - focusAt) < static_cast<int32_t>(LINK_FOCUS_TTL_MS) &&
                         focusCh != refusedFocus) ? focusCh : 0;
  const uint32_t every = dfsEvery(now);
  // After a cycle stop, the focus channel first, unless the radio is on it
  // already or the cycle goes there next.
  // (At the end of a round the next stop is base 36 or a radar channel: both counted.)
  const uint8_t nextCycle = baseIdx < NUM_BASE ? BASE_CH[baseIdx]
                          : (dfsOn && ((rounds + 1) % every) == 0) ? DFS_CH[dfsIdx] : BASE_CH[0];
  if (focus && !onFocus && focus != curCh && focus != nextCycle) {
    onFocus = true;
    if (setChannel(focus)) { ++focusStops; return; }
    refusedFocus = focus;              // carry on with the cycle at once
    ++hChFail;                         // counted like a refused cycle stop
    const int fi = link5gIndex(focus);
    if (fi >= 0) hChFailMask |= 1UL << fi;
  }
  onFocus = false;
  uint8_t ch;
  if (baseIdx < NUM_BASE) {
    ch = BASE_CH[baseIdx++];
  } else if (dfsOn && (++rounds % every) == 0) {   // the end of a round: now and then a radar channel
    ch = DFS_CH[dfsIdx]; dfsIdx = (dfsIdx + 1) % NUM_DFS; baseIdx = 0;
  } else {
    baseIdx = 0;
    ch = BASE_CH[baseIdx++];
  }
  if (!setChannel(ch)) {               // stayed on the last one: that channel was not covered this time
    ++hChFail;
    const int i = link5gIndex(ch);
    if (i >= 0) hChFailMask |= 1UL << i;
  }
}

// Promiscuous mode on but nothing at all for this long: switch it off and on.
static void watchdog(uint32_t now) {
  static uint32_t lastCheck = 0, lastHeard = 0, lastProgress = 0;
  if (hUpdating || now - lastCheck < 2000) return;
  lastCheck = now;
  const uint32_t heard = hHeard;
  if (heard != lastHeard) { lastHeard = heard; lastProgress = now; return; }
  if (now - lastProgress < 60000) return;
  Serial.println(F("[5G] nothing heard for 60 s: restarting listening"));
  helperListenStop();
  helperListenStart();
  setChannel(curCh);
  lastProgress = now;
}

static void summary(uint32_t now) {
  static uint32_t lastHeard = 0, lastSent = 0, lastAt = 0;
  const float secs = (now - lastAt) / 1000.0f;
  const uint32_t heard = hHeard, sent = hSent;
  Serial.printf("[5G] %.0f frames/s heard, %.0f/s sent, repeats left out %lu, lost %lu, cut short %lu, setup %s, "
                "channel changes refused %lu, %s on %u, focus %u (visits %lu), main board %s, build %s, free %u KB\n",
                lastAt ? (heard - lastHeard) / secs : 0.0f, lastAt ? (sent - lastSent) / secs : 0.0f,
                static_cast<unsigned long>(hShed), static_cast<unsigned long>(hDropped),
                static_cast<unsigned long>(hCut), linkSetupName(hSetup), static_cast<unsigned long>(hChFail),
                hListening ? (lockedCh ? "staying" : "cycling") : "NOT listening", static_cast<unsigned>(curCh),
                static_cast<unsigned>(focusCh && static_cast<int32_t>(now - focusAt) < static_cast<int32_t>(LINK_FOCUS_TTL_MS) ? focusCh : 0),
                static_cast<unsigned long>(focusStops),
                hConfigAt && static_cast<int32_t>(now - hConfigAt) < 12000 ? "connected" : "not heard",
                AIRWATCH_BUILD, static_cast<unsigned>(ESP.getFreeHeap() / 1024));
  Serial.printf("[5G] driver check: without contents %lu (left out %lu), shorter than announced %lu, "
                "other channel than tuned %lu, other type than the frame %lu | radar channel every %lu round(s)%s\n",
                static_cast<unsigned long>(frameCheck.empty), static_cast<unsigned long>(frameCheck.leftOut),
                static_cast<unsigned long>(frameCheck.shorter), static_cast<unsigned long>(frameCheck.otherChannel),
                static_cast<unsigned long>(frameCheck.otherType), static_cast<unsigned long>(dfsEvery(now)),
                dfsOn ? "" : " (off)");
  if (ctrlOn)
    Serial.printf("[5G] control frames (bench): RTS %lu, Block Ack %lu, Block Ack request %lu, other %lu\n",
                  static_cast<unsigned long>(ctrlRts), static_cast<unsigned long>(ctrlBa),
                  static_cast<unsigned long>(ctrlBar), static_cast<unsigned long>(ctrlOther));
  Serial.print(F("[5G] frames per channel:"));
  for (size_t c = 0; c < sizeof(perCh) / sizeof(perCh[0]); ++c)
    if (perCh[c]) Serial.printf(" %u:%lu", static_cast<unsigned>(c), static_cast<unsigned long>(perCh[c]));
  Serial.println();
  lastHeard = heard; lastSent = sent; lastAt = now;
}

static void help() {
  Serial.println(F("[5G] s summary | l<ch> stay on a channel, l0 cycle | d radar channels on/off | c count control frames (bench) | h help"));
}

void setup() {
  Serial.begin(115200);
  const uint32_t t0 = millis();
  while (!Serial && millis() - t0 < 1500) delay(10);
#if ARDUINO_USB_CDC_ON_BOOT
  Serial.setTxTimeoutMs(0);
#endif
  Serial.printf("\n[5G] AirWatch 5 GHz board, build %s (listens only, never transmits)\n", AIRWATCH_BUILD);
  helperBegin();

  WiFi.persistent(false);               // nothing to save: no flash write at start-up
  WiFi.mode(WIFI_STA);                  // starts the driver; it never connects
  WiFi.disconnect();
  // US channels (36-165, radar channels included: listening there is allowed;
  // the board never transmits).
  // every step checked; the first one that failed goes to the main board
  hSetup = LINK_SETUP_OK;
  setupStep(esp_wifi_set_country_code("US", false), LINK_SETUP_5G_COUNTRY, "country US");
  setupStep(esp_wifi_set_band_mode(WIFI_BAND_MODE_5G_ONLY), LINK_SETUP_5G_BAND, "5 GHz only");
  wifi_promiscuous_filter_t filt = {};
  // The frame itself decides (the driver's type is unreliable), so every type;
  // but not frames with a bad checksum: onFrame would only drop them.
  filt.filter_mask = WIFI_PROMIS_FILTER_MASK_ALL & ~static_cast<uint32_t>(WIFI_PROMIS_FILTER_MASK_FCSFAIL);
  setupStep(esp_wifi_set_promiscuous_filter(&filt), LINK_SETUP_5G_FILTER, "frame filter");
  setupStatic = hSetup;
  helperListenStart();                  // callback, listening mode, channel 36
  Serial.printf("[5G] setup %s, listening: %s (channel %u)\n", linkSetupName(hSetup), hListening ? "ok" : "FAILED",
                static_cast<unsigned>(curCh));
  help();
  helperWatchdogOn();
}

void loop() {
  const uint32_t now = millis();
  helperTick(now);
  hop(now);
  watchdog(now);
  static uint32_t lastSum = 0;
  if (now - lastSum >= 10000) { lastSum = now; summary(now); }

  static String line;
  while (Serial.available()) {
    const char c = static_cast<char>(Serial.read());
    if (c == '\n' || c == '\r') {
      if (line == "s") summary(now);
      else if (line == "d") { dfsOn = !dfsOn; Serial.printf("[5G] radar channels %s\n", dfsOn ? "on" : "off"); }
      else if (line == "c") {
        wifi_promiscuous_filter_t cf = {};
        cf.filter_mask = ctrlOn ? 0 : (WIFI_PROMIS_CTRL_FILTER_MASK_RTS | WIFI_PROMIS_CTRL_FILTER_MASK_BA |
                                       WIFI_PROMIS_CTRL_FILTER_MASK_BAR);
        const esp_err_t err = esp_wifi_set_promiscuous_ctrl_filter(&cf);
        if (err == ESP_OK) ctrlOn = !ctrlOn;
        Serial.printf("[5G] counting control frames %s (%s)\n", ctrlOn ? "on" : "off", esp_err_to_name(err));
      }
      else if (line.startsWith("l")) {
        const long ch = line.substring(1).toInt();
        if (ch == 0) {
          lockedCh = 0;
          Serial.println(F("[5G] cycling"));
        } else if (ch > 0 && ch < 200 && setChannel(static_cast<uint8_t>(ch))) {
          lockedCh = static_cast<uint8_t>(ch);
          Serial.printf("[5G] staying on channel %ld\n", ch);
        } else {
          Serial.printf("[5G] channel %ld refused: still %s\n", ch, lockedCh ? "staying" : "cycling");
        }
      } else if (line.length()) help();
      line = "";
    } else if (line.length() < 16) {
      line += c;
    }
  }
  delay(1);
}
