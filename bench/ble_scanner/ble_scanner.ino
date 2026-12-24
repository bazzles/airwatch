/*
 * AirWatch bench test: dedicated Bluetooth board (Seeed XIAO ESP32-S3)
 * ====================================================================
 * Not the road firmware. Flash it to the second XIAO ESP32-S3, open the
 * serial monitor at 115200 (USB) and leave it on the desk or in the car.
 *
 * It alternates 30 s of the main board's current Bluetooth listening time
 * (30 ms of every 120 = 25 %) with 30 s of listening all the time (100 %),
 * and after each pair prints how much more the full-time board heard. That
 * is the case for giving Bluetooth its own board.
 *
 * Both halves use the road firmware's own numbers (they are copied below:
 * change them there, change them here). With long range on ('c') that is 45
 * of every 120 ms for the main board and 50 of every 100 per radio mode for
 * the Bluetooth board; this sketch used to keep 30 and 120-of-120 for both,
 * which neither board does. build_opt.h has the Bluetooth board's advert
 * buffers (24) for both halves; the main board has the library's 8, so in a
 * crowded place the "like today" half is, if anything, flattered.
 *
 * Build like the main firmware: esp32 core 3.3.13, NimBLE-Arduino 2.6.0,
 * board "XIAO_ESP32S3". BLE 5 is switched on by build_opt.h in this folder.
 *
 * Serial commands (type a letter, Enter):
 *   a  A/B test on/off (off = 100 % all the time)
 *   c  long range (Coded PHY) on/off - BLE 5 builds only
 *   v  print every new device on/off
 *   h  help
 */

#include <Arduino.h>
#include <NimBLEDevice.h>

#if (defined(MYNEWT_VAL_BLE_EXT_ADV) && MYNEWT_VAL_BLE_EXT_ADV) || \
    (defined(CONFIG_BT_NIMBLE_EXT_ADV) && CONFIG_BT_NIMBLE_EXT_ADV)
  #define BENCH_BLE5 1
#else
  #define BENCH_BLE5 0
#endif

constexpr uint32_t PERIOD_MS          = 30000;   // length of each A/B half
// main board today, radio shared with Wi-Fi (airwatch_v2: BLE_SCAN_INTERVAL_MS, BLE_SCAN_WINDOW_MS, BLE_SCAN_WINDOW_CODED_MS)
constexpr uint16_t SHARED_INTERVAL_MS     = 120;
constexpr uint16_t SHARED_WINDOW_MS       = 30;
constexpr uint16_t SHARED_WINDOW_CODED_MS = 45;  // with long range on
// dedicated board (airwatch_bt: SCAN_INTERVAL_MS, SCAN_WINDOW_MS, SCAN_WINDOW_BOTH_MS)
constexpr uint16_t FULL_INTERVAL_MS       = 100;
constexpr uint16_t FULL_WINDOW_MS         = 100;
constexpr uint16_t FULL_WINDOW_BOTH_MS    = 50;  // with long range on: half each for the two radio modes
constexpr size_t   SEEN_SLOTS         = 4096;    // distinct addresses per period (open addressing)

// ---- per-period counters (written by the NimBLE host task, read after the scan stops) ----
static uint64_t seenKeys[SEEN_SLOTS];
static volatile uint32_t adverts = 0, devices = 0, extAdverts = 0, codedAdverts = 0, setFull = 0;
static volatile bool verbose = false;
static inline void bump(volatile uint32_t& c) { c = c + 1; }

static bool noteDevice(uint64_t key) {             // true if new in this period
  size_t i = static_cast<size_t>((key ^ (key >> 29)) * 0x9E3779B97F4A7C15ULL >> 52) % SEEN_SLOTS;
  for (size_t n = 0; n < SEEN_SLOTS; ++n, i = (i + 1) % SEEN_SLOTS) {
    if (seenKeys[i] == key) return false;
    if (seenKeys[i] == 0) { seenKeys[i] = key; return true; }
  }
  bump(setFull);                                       // table full: counted as not new
  return false;
}

class BenchCallbacks : public NimBLEScanCallbacks {
  void onResult(const NimBLEAdvertisedDevice* d) override {
    bump(adverts);
#if BENCH_BLE5
    if (!d->isLegacyAdvertisement()) bump(extAdverts);
    if (d->getPrimaryPhy() == BLE_HCI_LE_PHY_CODED || d->getSecondaryPhy() == BLE_HCI_LE_PHY_CODED) bump(codedAdverts);
#endif
    const NimBLEAddress& a = d->getAddress();
    const uint8_t* v = a.getVal();                 // little-endian
    uint64_t key = 1;                              // never 0 (0 = empty slot)
    for (int i = 0; i < 6; ++i) key = (key << 8) | v[i];
    key = (key << 1) | (a.getType() ? 1 : 0);
    if (noteDevice(key)) {
      bump(devices);
      if (verbose) {
        Serial.printf("  new %s %s %d dBm, %u bytes%s\n", a.toString().c_str(),
                      a.getType() ? "random" : "public", d->getRSSI(),
                      static_cast<unsigned>(d->getPayload().size()),
#if BENCH_BLE5
                      d->isLegacyAdvertisement() ? "" : " (extended)"
#else
                      ""
#endif
                      );
      }
    }
  }
};
static BenchCallbacks callbacks;

static bool abTest = true;
static bool coded = false;
static bool fullNow = true;                        // current half: 100 % or 25 %
static uint32_t periodStart = 0;
static uint32_t lastFullDevices = 0, lastFullAdverts = 0;
static bool haveFullResult = false;

static uint16_t intervalOf(bool full) { return full ? FULL_INTERVAL_MS : SHARED_INTERVAL_MS; }
static uint16_t windowOf(bool full) {
  return full ? (coded ? FULL_WINDOW_BOTH_MS : FULL_WINDOW_MS) : (coded ? SHARED_WINDOW_CODED_MS : SHARED_WINDOW_MS);
}

static void startPeriod(bool full) {
  NimBLEScan* scan = NimBLEDevice::getScan();
  scan->stop();
  memset(seenKeys, 0, sizeof(seenKeys));
  adverts = 0; devices = 0; extAdverts = 0; codedAdverts = 0; setFull = 0;
  scan->setInterval(intervalOf(full));
#if BENCH_BLE5
  scan->setPhy(coded ? NimBLEScan::SCAN_ALL : NimBLEScan::SCAN_1M);
#endif
  scan->setWindow(windowOf(full));
  fullNow = full;
  periodStart = millis();
  scan->start(0, false, true);
  Serial.printf("[BLE] listening %s (%u of every %u ms)%s for %lu s\n", full ? "full time" : "like today",
                static_cast<unsigned>(windowOf(full)), static_cast<unsigned>(intervalOf(full)),
                coded ? " for each of regular + long range" : "", static_cast<unsigned long>(PERIOD_MS / 1000));
}

static void endPeriod() {
  NimBLEDevice::getScan()->stop();
  const float secs = (millis() - periodStart) / 1000.0f;
  Serial.printf("[BLE] %s: %lu adverts (%.0f/s), %lu devices, %lu extended, %lu long range%s\n",
                fullNow ? "FULL TIME " : "LIKE TODAY", static_cast<unsigned long>(adverts), adverts / secs,
                static_cast<unsigned long>(devices), static_cast<unsigned long>(extAdverts),
                static_cast<unsigned long>(codedAdverts), setFull ? " (device table full)" : "");
  if (fullNow) {
    lastFullDevices = devices; lastFullAdverts = adverts; haveFullResult = true;
  } else if (haveFullResult && devices > 0 && adverts > 0) {
    Serial.printf("[BLE] full time heard %.1fx the devices and %.1fx the adverts "
                  "(nearby devices change between halves, so take a few pairs)\n",
                  static_cast<float>(lastFullDevices) / devices, static_cast<float>(lastFullAdverts) / adverts);
  }
}

static void help() {
  Serial.println(F("[BLE] a = A/B test on/off | c = long range on/off | v = print new devices on/off | h = help"));
}

void setup() {
  Serial.begin(115200);
  const uint32_t t0 = millis();
  while (!Serial && millis() - t0 < 3000) delay(10);
  Serial.println(F("\n[BLE] AirWatch bench test: dedicated Bluetooth board"));
#if !BENCH_BLE5
  Serial.println(F("[BLE] built WITHOUT BLE 5 flags: no extended / long-range adverts (see the top of this file)"));
#endif
  if (!NimBLEDevice::init("")) { Serial.println(F("[BLE] NimBLE init failed")); return; }
  NimBLEScan* scan = NimBLEDevice::getScan();
  scan->setScanCallbacks(&callbacks, /*wantDuplicates=*/true);
  scan->setActiveScan(false);                      // passive: never transmits
  scan->setDuplicateFilter(0);
  scan->setMaxResults(0);
  help();
  startPeriod(true);
}

void loop() {
  if (Serial.available()) {
    const char c = static_cast<char>(Serial.read());
    if (c == 'a') {
      abTest = !abTest;
      Serial.printf("[BLE] A/B test %s\n", abTest ? "on" : "off (full time only)");
      endPeriod(); startPeriod(true);
    } else if (c == 'c') {
#if BENCH_BLE5
      coded = !coded;
      Serial.printf("[BLE] long range %s\n", coded ? "on" : "off");
      endPeriod(); startPeriod(fullNow);
#else
      Serial.println(F("[BLE] long range needs the BLE 5 build flags"));
#endif
    } else if (c == 'v') {
      verbose = !verbose;
      Serial.printf("[BLE] new devices %s\n", verbose ? "printed" : "not printed");
    } else if (c == 'h') {
      help();
    }
  }
  if (millis() - periodStart >= PERIOD_MS) {
    endPeriod();
    startPeriod(abTest ? !fullNow : true);
  }
  delay(20);
}
