/*
 * AirWatch bench test: 5 GHz listener (Seeed XIAO ESP32-C5)
 * =========================================================
 * Not the road firmware. Flash it to the XIAO ESP32-C5 with a DUAL-BAND
 * antenna fitted (the one in the box is 2.4 GHz only), open the serial
 * monitor at 115200 (USB). It never transmits.
 *
 * Checks that the C5 can listen on 5 GHz at all, and what it hears there:
 *  - cycles the channels vehicle routers usually use (36-48, 149-165), with
 *    one radar-shared (DFS) channel added after each cycle;
 *  - lists every network (BSSID, name, channel, signal, hidden or not);
 *  - lists devices seen TALKING to a network (data frames): a laptop on a
 *    cruiser's router shows up here;
 *  - marks makers seen in your logs on police gear (Cradlepoint, Sierra
 *    AirLink, Axon, Motorola Solutions) with "<<";
 *  - counts frames whose type the driver reported differently from the
 *    frame itself (a reported ESP32-C5 driver issue; this parses the frame).
 *
 * Board: "XIAO_ESP32C5" (esp32 core 3.3.13).
 *
 * Serial commands (then Enter):
 *   s      summary now          l36   stay on channel 36 (l0 = cycle again)
 *   d      DFS channels on/off   w200  dwell 200 ms per channel
 *   v      print new networks / talkers on/off
 *   r      clear the lists      h     help
 */

#include <Arduino.h>
#include <WiFi.h>
#include "esp_wifi.h"
#include "c5_types.h"

// ---------------- channel plan ----------------
static const uint8_t BASE_CH[] = {36, 40, 44, 48, 149, 153, 157, 161, 165};
static const uint8_t DFS_CH[]  = {52, 56, 60, 64, 100, 104, 108, 112, 116, 120, 124, 128, 132, 136, 140, 144};
constexpr size_t NUM_BASE = sizeof(BASE_CH), NUM_DFS = sizeof(DFS_CH);
static uint32_t dwellMs = 120;          // the road firmware's DWELL_MS (it was 150 here: a slower cycle than on the road)
static bool dfsOn = true;
static uint8_t lockedCh = 0;            // 0 = cycle
static volatile uint8_t curCh = 36;

// ---------------- makers seen on police gear in the logs ----------------
struct Maker { uint8_t oui[3]; const char* name; };
static const Maker MAKERS[] = {
  {{0x00, 0x30, 0x44}, "Cradlepoint"},
  {{0xCC, 0x93, 0x4A}, "Sierra AirLink"},
  {{0x00, 0x25, 0xDF}, "Axon"},
  {{0x4C, 0xCC, 0x34}, "Motorola Solutions"},
};
static const char* makerOf(const uint8_t* mac) {
  for (const Maker& m : MAKERS)
    if (memcmp(mac, m.oui, 3) == 0) return m.name;
  if (mac[0] & 0x02) {                  // a router's extra network: same address, local bit set
    uint8_t g[3] = {static_cast<uint8_t>(mac[0] & ~0x02), mac[1], mac[2]};
    for (const Maker& m : MAKERS)
      if (memcmp(g, m.oui, 3) == 0) return m.name;
  }
  return nullptr;
}

// ---------------- capture (Wi-Fi task) -> queue -> loop ----------------
static QueueHandle_t evq;
static volatile uint32_t frames = 0, mgmtFrames = 0, dataFrames = 0, ctrlFrames = 0, qDrops = 0, typeMismatch = 0;
static volatile uint32_t perCh[166];
static inline void bump(volatile uint32_t& c) { c = c + 1; }

static void onFrame(void* buf, wifi_promiscuous_pkt_type_t type) {   // runs in the Wi-Fi task
  const wifi_promiscuous_pkt_t* p = static_cast<const wifi_promiscuous_pkt_t*>(buf);
  int len = p->rx_ctrl.sig_len;
  if (len > 4) len -= 4;                // ESP-IDF counts the FCS in sig_len
  if (len < 24) return;
  const uint8_t* f = p->payload;
  const uint8_t ftype = (f[0] >> 2) & 3, sub = (f[0] >> 4) & 0xF;
  bump(frames);
  const uint8_t ch = curCh;
  if (ch < sizeof(perCh) / sizeof(perCh[0])) bump(perCh[ch]);
  const bool reportedMgmt = (type == WIFI_PKT_MGMT), reportedData = (type == WIFI_PKT_DATA);
  if ((ftype == 0) != reportedMgmt || (ftype == 2) != reportedData) bump(typeMismatch);

  Ev e{};
  e.ch = ch;
  e.rssi = p->rx_ctrl.rssi;
  if (ftype == 0) {
    bump(mgmtFrames);
    size_t ies;
    if (sub == 8)      { e.kind = EV_BEACON;     ies = 36; }
    else if (sub == 5) { e.kind = EV_PROBE_RESP; ies = 36; }
    else if (sub == 4) { e.kind = EV_PROBE_REQ;  ies = 24; }
    else return;
    memcpy(e.a, f + 10, 6);             // transmitter: the network, or the probing device
    e.hidden = (e.kind != EV_PROBE_REQ);
    size_t o = ies;
    bool first = true;
    while (o + 2 <= static_cast<size_t>(len)) {
      const uint8_t id = f[o], l = f[o + 1];
      if (o + 2 + l > static_cast<size_t>(len)) break;
      if (id == 0 && first) {
        bool zero = true;
        for (uint8_t k = 0; k < l && zero; ++k) zero = (f[o + 2 + k] == 0);
        if (!zero) {
          e.hidden = false;
          const uint8_t n = l > 32 ? 32 : l;
          for (uint8_t k = 0; k < n; ++k) {
            const char c = static_cast<char>(f[o + 2 + k]);
            e.ssid[k] = (c >= 0x20 && c < 0x7F) ? c : '.';
          }
        }
      } else if (id == 3 && l >= 1) {
        e.dsCh = f[o + 2];              // the channel it says it is on
      }
      first = false;
      o += 2 + l;
    }
    if (e.kind == EV_PROBE_REQ && !e.ssid[0]) return;   // wildcard probes: too many, no name
  } else if (ftype == 2) {
    bump(dataFrames);
    const bool toDs = f[1] & 0x01, fromDs = f[1] & 0x02;
    if (toDs == fromDs) return;          // ad-hoc / mesh: skip
    e.kind = EV_DATA;
    memcpy(e.a, toDs ? f + 4 : f + 10, 6);      // the network
    memcpy(e.b, toDs ? f + 10 : f + 4, 6);      // the device talking to it
    if (e.b[0] & 0x01) return;                  // to a group address: no device
  } else {
    bump(ctrlFrames);
    return;
  }
  if (xQueueSend(evq, &e, 0) != pdTRUE) bump(qDrops);
}

// ---------------- lists (loop only) ----------------
constexpr size_t MAX_NETS = 256, MAX_PROBES = 64;
static Net nets[MAX_NETS];   static size_t nNets = 0;
static Probe probes[MAX_PROBES]; static size_t nProbes = 0;
static bool printNew = true;

static void macStr(const uint8_t* m, char* out) {
  sprintf(out, "%02X:%02X:%02X:%02X:%02X:%02X", m[0], m[1], m[2], m[3], m[4], m[5]);
}

static Net* findNet(const uint8_t* bssid, bool create) {
  for (size_t i = 0; i < nNets; ++i) if (memcmp(nets[i].bssid, bssid, 6) == 0) return &nets[i];
  if (!create || nNets >= MAX_NETS) return nullptr;
  Net& n = nets[nNets++];
  memset(&n, 0, sizeof(n));
  memcpy(n.bssid, bssid, 6);
  n.best = -127;
  n.hidden = true;
  return &n;
}

static void handle(const Ev& e) {
  char a[18], b[18];
  macStr(e.a, a);
  if (e.kind == EV_BEACON || e.kind == EV_PROBE_RESP) {
    const bool isNew = (findNet(e.a, false) == nullptr);
    Net* n = findNet(e.a, true);
    if (!n) return;
    if (e.rssi > n->best) { n->best = e.rssi; n->ch = e.ch; }
    if (e.dsCh) n->dsCh = e.dsCh;
    if (e.kind == EV_BEACON) ++n->beacons;
    if (e.ssid[0]) { strncpy(n->ssid, e.ssid, 32); n->hidden = n->hidden && e.kind == EV_PROBE_RESP; }
    if (e.kind == EV_BEACON) n->hidden = !e.ssid[0];
    if (isNew && printNew) {
      const char* mk = makerOf(e.a);
      Serial.printf("[NEW] ch %3u%s %4d dBm %s \"%s\"%s%s%s\n", e.dsCh ? e.dsCh : e.ch,
                    (e.dsCh && e.dsCh != e.ch) ? "*" : " ", e.rssi, a, e.ssid,
                    e.ssid[0] ? "" : "(hidden)", mk ? "  << " : "", mk ? mk : "");
    }
  } else if (e.kind == EV_PROBE_REQ) {
    for (size_t i = 0; i < nProbes; ++i)
      if (memcmp(probes[i].mac, e.a, 6) == 0 && strcmp(probes[i].ssid, e.ssid) == 0) {
        if (e.rssi > probes[i].best) probes[i].best = e.rssi;
        return;
      }
    if (nProbes < MAX_PROBES) {
      Probe& p = probes[nProbes++];
      memcpy(p.mac, e.a, 6); strncpy(p.ssid, e.ssid, 32); p.ssid[32] = 0; p.best = e.rssi; p.ch = e.ch;
    }
    if (printNew) Serial.printf("[PROBE] ch %3u %4d dBm %s looking for \"%s\"\n", e.ch, e.rssi, a, e.ssid);
  } else if (e.kind == EV_DATA) {
    Net* n = findNet(e.a, true);
    if (!n) return;
    ++n->data;
    if (e.rssi > n->best && n->beacons == 0) { n->best = e.rssi; n->ch = e.ch; }
    for (uint8_t i = 0; i < n->nTalk; ++i) if (memcmp(n->talk[i], e.b, 6) == 0) return;
    if (n->nTalk < 4) {
      memcpy(n->talk[n->nTalk++], e.b, 6);
      if (printNew) {
        macStr(e.b, b);
        const char* mk = makerOf(e.b);
        const char* mkNet = makerOf(e.a);
        Serial.printf("[TALK] ch %3u %4d dBm %s -> network %s \"%s\"%s%s\n", e.ch, e.rssi, b, a, n->ssid,
                      (mk || mkNet) ? "  << " : "", mk ? mk : mkNet ? mkNet : "");
      }
    }
  }
}

static void summary() {
  uint32_t mm = mgmtFrames, dd = dataFrames, cc = ctrlFrames;
  Serial.printf("\n[SUM] %lu frames (%lu management, %lu data, %lu control), %u networks, %u probes, "
                "queue drops %lu, driver type mismatches %lu\n",
                static_cast<unsigned long>(frames), static_cast<unsigned long>(mm), static_cast<unsigned long>(dd),
                static_cast<unsigned long>(cc), static_cast<unsigned>(nNets), static_cast<unsigned>(nProbes),
                static_cast<unsigned long>(qDrops), static_cast<unsigned long>(typeMismatch));
  Serial.print(F("[SUM] frames per channel:"));
  for (size_t c = 0; c < sizeof(perCh) / sizeof(perCh[0]); ++c)
    if (perCh[c]) Serial.printf(" %u:%lu", static_cast<unsigned>(c), static_cast<unsigned long>(perCh[c]));
  Serial.println();
  // strongest 20 networks
  bool shown[MAX_NETS] = {};
  for (int k = 0; k < 20; ++k) {
    int best = -1;
    for (size_t i = 0; i < nNets; ++i)
      if (!shown[i] && (best < 0 || nets[i].best > nets[best].best)) best = static_cast<int>(i);
    if (best < 0) break;
    shown[best] = true;
    const Net& n = nets[best];
    char a[18]; macStr(n.bssid, a);
    const char* mk = makerOf(n.bssid);
    Serial.printf("  ch %3u %4d dBm %s %-24s beacons %lu, data %lu, talkers %u%s%s\n", n.dsCh ? n.dsCh : n.ch,
                  n.best, a, n.ssid[0] ? n.ssid : (n.beacons ? "(hidden)" : "(data only)"),
                  static_cast<unsigned long>(n.beacons), static_cast<unsigned long>(n.data),
                  static_cast<unsigned>(n.nTalk), mk ? "  << " : "", mk ? mk : "");
  }
  Serial.println();
}

static void help() {
  Serial.println(F("[5G] s summary | l<ch> stay on a channel, l0 cycle | d DFS on/off | w<ms> dwell | v new lines on/off | r clear | h help"));
}

static bool setChannel(uint8_t ch) {
  curCh = ch;
  const esp_err_t err = esp_wifi_set_channel(ch, WIFI_SECOND_CHAN_NONE);
  if (err != ESP_OK) {
    static uint8_t warned = 0;
    if (warned++ < 5) Serial.printf("[5G] channel %u refused: %s\n", ch, esp_err_to_name(err));
    return false;
  }
  return true;
}

static String line;
static void command(const String& s) {
  if (s == "s") summary();
  else if (s == "d") { dfsOn = !dfsOn; Serial.printf("[5G] DFS channels %s\n", dfsOn ? "on" : "off"); }
  else if (s == "v") { printNew = !printNew; Serial.printf("[5G] new lines %s\n", printNew ? "on" : "off"); }
  else if (s == "r") {
    nNets = 0; nProbes = 0;
    frames = 0; mgmtFrames = 0; dataFrames = 0; ctrlFrames = 0; qDrops = 0; typeMismatch = 0;
    for (auto& c : perCh) c = 0;
    Serial.println(F("[5G] cleared"));
  }
  else if (s.startsWith("l")) { lockedCh = static_cast<uint8_t>(s.substring(1).toInt());
                                Serial.printf("[5G] %s\n", lockedCh ? ("staying on " + String(lockedCh)).c_str() : "cycling");
                                if (lockedCh) setChannel(lockedCh); }
  else if (s.startsWith("w")) { const long w = s.substring(1).toInt(); if (w >= 50 && w <= 5000) dwellMs = w;
                                Serial.printf("[5G] dwell %lu ms\n", static_cast<unsigned long>(dwellMs)); }
  else help();
}

void setup() {
  Serial.begin(115200);
  const uint32_t t0 = millis();
  while (!Serial && millis() - t0 < 3000) delay(10);
  Serial.println(F("\n[5G] AirWatch bench test: 5 GHz listener (never transmits)"));
  evq = xQueueCreate(128, sizeof(Ev));

  WiFi.mode(WIFI_STA);                   // starts the driver; we never connect
  WiFi.disconnect();
  // As the road firmware (airwatch_c5): US channels, so the radar channels are
  // the ones it cycles (this sketch used to leave the country as it came).
  esp_err_t err = esp_wifi_set_country_code("US", false);
  Serial.printf("[5G] country US: %s\n", esp_err_to_name(err));
  err = esp_wifi_set_band_mode(WIFI_BAND_MODE_5G_ONLY);
  Serial.printf("[5G] 5 GHz only: %s\n", esp_err_to_name(err));
  wifi_promiscuous_filter_t filt = {};
  // The frame itself decides (driver type is unreliable), so every type; but
  // not frames with a bad checksum, as on the road: they were counted and
  // listed here (networks with garbled names and addresses that do not exist).
  filt.filter_mask = WIFI_PROMIS_FILTER_MASK_ALL & ~static_cast<uint32_t>(WIFI_PROMIS_FILTER_MASK_FCSFAIL);
  esp_wifi_set_promiscuous_filter(&filt);
  esp_wifi_set_promiscuous_rx_cb(&onFrame);
  err = esp_wifi_set_promiscuous(true);
  Serial.printf("[5G] listening: %s\n", esp_err_to_name(err));
  if (setChannel(36)) Serial.println(F("[5G] channel 36 accepted"));
  help();
}

void loop() {
  static uint32_t lastHop = 0, lastSum = 0;
  static size_t baseIdx = 0, dfsIdx = 0;
  const uint32_t now = millis();

  Ev e;
  while (xQueueReceive(evq, &e, 0) == pdTRUE) handle(e);

  if (!lockedCh && now - lastHop >= dwellMs) {
    lastHop = now;
    uint8_t ch;
    if (baseIdx < NUM_BASE) ch = BASE_CH[baseIdx++];
    else { ch = DFS_CH[dfsIdx]; dfsIdx = (dfsIdx + 1) % NUM_DFS; baseIdx = 0; }
    if (baseIdx >= NUM_BASE && !dfsOn) baseIdx = 0;
    setChannel(ch);
  }
  if (now - lastSum >= 10000) { lastSum = now; summary(); }

  while (Serial.available()) {
    const char c = static_cast<char>(Serial.read());
    if (c == '\n' || c == '\r') { if (line.length()) { command(line); line = ""; } }
    else if (line.length() < 16) line += c;
  }
  delay(2);
}
