/*
 * AIRWATCH v2 - passive 2.4 GHz Wi-Fi + Bluetooth LE monitor
 * ==========================================================
 * Listens only. Never transmits, associates, or sends BLE scan requests.
 *
 * BOARDS
 *   Seeed XIAO ESP32-S3 with PSRAM (buzzer D2, NeoPixel D3, OLED SDA D4 /
 *   SCL D5, button D1, GPS D7). It has no antenna switch: the U.FL connector
 *   is the only antenna, so nothing needs enabling here. The three-board
 *   build adds a Bluetooth board (XIAO S3, C3 or C6) and a 5 GHz board
 *   (XIAO C5): airwatch_bt/, airwatch_c5/, docs/perfboard.md.
 *
 * LIBRARIES (Arduino Library Manager)
 *   Adafruit NeoPixel, Adafruit GFX Library, Adafruit SSD1306,
 *   NimBLE-Arduino 2.x (by h2zero)
 *
 * ARDUINO IDE SETTINGS
 *   Board:  XIAO_ESP32S3, PSRAM: OPI PSRAM (arduino-cli: XIAO_ESP32S3:PSRAM=opi)
 *   Built against esp32 core 3.3.13 + NimBLE-Arduino 2.6.0 (2.5.x also works).
 *   Storage layout: partitions.csv next to this file (3.9 MB for marks,
 *     two 2 MB firmware slots) is used automatically. Keep it on every
 *     flash: a different layout wipes the mark log.
 *
 * WHAT YOU HEAR  (works with an active buzzer; BUZZER_IS_PASSIVE adds pitch)
 *   short-short        once at power-on: buzzer works, monitor is running
 *   short-short-LONG   new HIGH target  (police-specific signature, direct)
 *   short-short        new LOW target   (broad vendor / in-vehicle router /
 *                                        traffic addressed to a HIGH prefix)
 *   single tick        new ECHO / MINOR target (traffic addressed to a LOW
 *                      prefix, or a drone: Remote ID broadcast or Skydio)
 *   tick-tick ...      heartbeat while a HIGH target is in range
 *                      (LOW targets only beep once when they appear, unless
 *                      LOW gear of 2+ roles is in range together - a cruiser
 *                      cluster, where the radios of one router count as one
 *                      thing; HEARTBEAT_MIN_TIER = TIER_LOW ticks for all)
 *                      heartbeat rate = proximity: ~2 s apart when weak,
 *                      ~4 per second when strong
 *   (silence)          nothing in range; it only beeps for a target
 *
 *   one LONG beep      mark saved: "I see police"      (tap the button)
 *   two LONG beeps     mark saved: "nothing is there"  (hold ~1 second)
 *   falling 3 beeps    alert sounds muted     (three quick taps)
 *   rising 3 beeps     alert sounds back on   (three quick taps again)
 *
 * GPS (optional)  ATGM336H, NEO-6M, NEO-M8N, GT-U7: anything sending NMEA at
 *   9600 baud. Wire GPS TX -> D7, VCC -> 3V3, GND -> GND (GPS RX stays
 *   unconnected). With a fix, marks and the alert journal get the real date
 *   and time (UTC; the web page shows local time) and where you were; each
 *   alerted device remembers where its signal was strongest. No GPS wired =
 *   everything works as before.
 *
 * ALERT JOURNAL
 *   Every alert (anything that beeped or ticked) is saved as one line when
 *   it ends: when, what, strongest signal, how long, where. (One that is
 *   heard again and ends again gets its line again, a minute or more after
 *   the last one; the log server keeps the latest.) It also carries
 *   tl= (its strongest signal in each second, up to 3 min) and from=/to=
 *   (where it was first and last heard), which the log server charts. No button
 *   needed. It is capped at 256 KB (about 1,400 alerts); the oldest half is
 *   dropped when full, so it never crowds out marks. 'j' prints it; the web
 *   page shows it under Marks -> Alert journal. ERASE wipes it with the marks.
 *
 * MARK BUTTON  (the web page's "?" has the same list)
 *   tap                  mark "police are there"   (saved ~0.4 s after release)
 *   hold ~1 s            mark "nothing is there"
 *   3 quick taps         mute / unmute alert sounds until the power is cut
 *                        (marks still beep; screen shows a crossed speaker)
 *   hold 3 s in the first 15 s after power-up: road access (see below)
 *   Wire a push button between D1 and GND, or use the board's own BOOT
 *   button. Each press saves everything heard in the last 30 seconds -
 *   matched or not, Wi-Fi and BLE - plus whatever was alerting, to the
 *   board's flash. Anything that alerted in the last 90 seconds is listed
 *   too (EARLIER lines), so a late press still records what the beep was.
 *   Marks survive power loss.
 *   Each line carries what is needed to build a new signature later: full
 *   network name, WPS maker / model, the vendor codes in the beacon (vie=),
 *   who the device was talking to (peer=), how long it was in range
 *   (first=), and for Bluetooth the complete raw advert (adv=).
 *   Wi-Fi lines also list up to 6 network names the device searched for
 *   (probes="a|b") or asked to join (joined="a|b"): a cruiser's laptop or
 *   radio looking for its agency's networks is a strong clue even when its
 *   router is off.
 *   BACKGROUND SAMPLES: every 3 min while driving, a silent snapshot (same
 *   lines, header #SAMPLE) goes to /samples.log for the log server's
 *   signature finder to compare police sightings against.
 *   Marks keep everything heard, phone-type Bluetooth included; only the
 *   background samples leave out phone-type adverts (random-address Apple /
 *   Microsoft / Samsung / Google-Android ones that match no signature).
 *     tap          = "I see police"      (saw=POLICE in the log)
 *     hold ~1 s    = "nothing is there"  (saw=NOTHING in the log)
 *   The mark also records by itself whether the detector was alerting
 *   (type=DURING_ALERT, with what it was alerting on) or silent
 *   (type=NO_ALERT). Together: POLICE + NO_ALERT = missed, NOTHING +
 *   DURING_ALERT = false alarm, POLICE + DURING_ALERT = confirmed hit.
 *   Pressing again within 10 seconds saves a follow-up: a complete mark
 *   again (everything heard, not only what is new), tagged followup_of=
 *   with the previous mark's number. (So a fumbled tap can be
 *   corrected by holding straight after: both are kept, the later one counts.)
 *   To read marks back: plug into a computer, open the serial monitor,
 *   type l and press Enter.
 *
 * NOT ALERTED ON
 *   Fire / EMS / transit / school fleets. A router whose network name
 *   matches ignoredSsidTargets is silenced, along with its sibling radios
 *   and the devices talking to it. A police-specific (HIGH) signature
 *   always wins over the ignore list.
 *
 * QUIET TARGETS
 *   A Cradlepoint still using its factory network name for an E-series
 *   branch router or an IBR200 kiosk gateway ("E110-dbf": model, dash,
 *   three hex digits; the models are listed in quietSsidTargets) is silent:
 *   no sound, LED or screen alert. It is still saved in marks (tier=QUIET)
 *   and in the alert journal, for review. Its sibling radios are treated
 *   the same. Any police-specific (HIGH) signature on the same
 *   device lifts the cap. Vehicle models such as IBR900 are not affected.
 *
 * HOME WI-FI MAINTENANCE MODE  (needs secrets.h - copy secrets.example.h)
 *   When the board has heard your home network for HOME_SETTLE_MS (3 s)
 *   it stops Wi-Fi listening, joins your network and serves a web page at
 *   http://airwatch.local (or the IP shown on screen): status, the mark
 *   log (view, filter, download, erase), matched devices, and wireless
 *   firmware updates. Bluetooth detection and the mark button keep working.
 *   It reboots back into passive listening when the home network is out of
 *   reach or very weak for about 5 s (you drove off; a link that drops and
 *   comes back counts as leaving unless it stays up 10 s), as soon as the
 *   GPS shows you driving (10+ mph for 3 s), when a join has not worked
 *   within 20 s, after MAINT_IDLE_MS (15 min) without a page request, or when
 *   you press Exit on the page. With the GPS showing you driving it does not
 *   enter home mode at all.
 *   After Exit, an idle timeout or a crash it will not open the page again
 *   by itself until it has not heard your home network for HOME_RELEASE_MS
 *   (30 s), i.e. you drove away and came back. After driving away it also
 *   re-arms when home is strong (-75 dBm) for 10 s, when the GPS shows you
 *   stopped for 20 s with home in view, or (no GPS fix) home heard for 30 s.
 *   HOME AREA (GPS): once the board knows where home is (learned the first
 *   time it is parked 8 s next to your Wi-Fi, joined or not, with the GPS
 *   position holding still; or HOME_LAT / HOME_LON in secrets.h)
 *   and has a GPS fix, position decides instead: it joins only within 75 m
 *   of home, a weak or dropped link there is never "leaving", and it goes
 *   back to listening beyond 150 m - re-armed for the next arrival at once,
 *   no waiting. Exit / idle hold it out until you leave the home area.
 *   The rest of this paragraph is for when there is no GPS fix.
 *   With the GPS showing you stopped, a weak or lost link is not "leaving":
 *   it keeps reconnecting, then backs off and retries. It starts joining
 *   only at -78 dBm or better, once stopped, or after 30 s (not from the
 *   street). A join that failed is retried while
 *   parked: 20 s, 40 s, 80 s ... up to every 5 min. A power cycle re-arms it.
 *   It joins the strongest home access point it just heard directly (no
 *   all-channel scan); if that has not worked in 6 s it scans every channel.
 *   A MAYBE alert never holds it back; a POLICE one does only while moving
 *   (at most 2 min).
 *   With UPLOAD_URL / UPLOAD_TOKEN in secrets.h it first sends the mark log
 *   and alert journal to the receiver in server/ and clears them once the
 *   receiver confirms an identical copy (README: Sending logs home).
 *   HOME_WIFI_BSSID may list several access points (a mesh), separated by
 *   commas; it joins whichever of them is strongest.
 *   The phone must be able to reach the board: on a UniFi "IoT" network
 *   with client isolation, or a phone on a different VLAN, the page will
 *   not open. The console logs every page request ("[WEB] ..."), so no
 *   lines at all means the requests never reached the board.
 *   This is the only time the board transmits, and it does so at reduced
 *   power (WEB_TX_POWER_*): full power can brown out a weak USB supply.
 *
 * RESTARTS AND CRASHES
 *   Every boot reports why the board last restarted (console, Status page,
 *   'r' for the history). After a crash it also shows where in the code it
 *   happened (pc= / bt= addresses: send those plus the build's .elf file
 *   for decoding). "power dipped (brownout)" means the supply sagged: add a
 *   470 uF capacitor across 5V and GND at the XIAO, or use a better cable /
 *   charger.
 *   On the page you can also add a note to any mark, or correct a fumbled
 *   tap / hold ("police were there" / "nothing was there"). These are saved
 *   as #NOTE lines in the mark log, so the serial 'l' dump shows them too.
 *
 * ROAD ACCESS (needs WEB_USER / WEB_PASSWORD in secrets.h)
 *   Within 15 s of power-up, press and hold the mark button for 3 s (until
 *   it beeps three times; the screen shows HOLD=WEB during that window).
 *   The board makes its own Wi-Fi network "airwatch" (password: ROAD_AP_
 *   PASSWORD, or WEB_PASSWORD if that is 8+ characters). Join it from the
 *   phone: Android shows "Sign in to network" - tap it and the page opens
 *   (or open http://192.168.4.1 in Chrome; if that hangs, Android is sending
 *   it over mobile data: tap "Stay connected" on the no-internet prompt or
 *   turn mobile data off for a moment). No web login on the road: the Wi-Fi
 *   password already keeps others out. Same page as at home. It goes back to listening on
 *   Exit or after 15 min idle. Use the D1 button or press BOOT only AFTER
 *   power is on: BOOT held while power is applied starts the chip's own
 *   USB flashing mode instead.
 *
 *   Wireless upload from the computer instead of USB:
 *     arduino-cli upload -p <IP on screen> --protocol network \
 *       --fqbn esp32:esp32:XIAO_ESP32S3:PSRAM=opi ~/airwatch_v2
 *   (asks for WEB_PASSWORD; add --upload-field password=... to skip that)
 *
 * SERIAL COMMANDS (115200, type the command then press Enter)
 *   l           print the saved mark log
 *   j           print the alert journal
 *   r           restart / crash history
 *   ERASE       erase the mark log (all caps)
 *   s           per-signature hit counters      d   dump tracked devices
 *   t           turn the 2-second performance telemetry on / off (off at boot)
 *   0/1/2/3     channel dwell 150 (experimental) / 250 / 500 / 1000 ms
 *   w / x       enter / leave home maintenance mode now (for testing)
 *   a           start road access (own Wi-Fi network) now
 *   m           mute / unmute alert sounds
 *   led         LED test: red, green, blue, white, then the alert colours
 *   h           help
 *
 * SCREEN (large text, two rows)
 *   Idle, top row:     W = Wi-Fi devices and B = Bluetooth devices heard in
 *                      the last 30 seconds. Updates every second; if either
 *                      sits at 0 that radio (or the antenna) has a problem.
 *                      "DROP n" replaces it for 30 s after frames were
 *                      lost to a full queue (e.g. during a flash write).
 *   Idle, bottom row:  the most recent alert and how long ago it ended
 *                      ("MAYBE 3m"), for 15 minutes. Otherwise M = marks
 *                      saved this drive, L = how full the mark storage is;
 *                      offload and ERASE before 100%.
 *   Alert, top row:    POLICE / MAYBE / MINOR, then signal strength in dBm
 *                      (closer to 0 = nearer; "echo" = heard only indirectly)
 *   Alert, small rows: what matched, then W<channel> or BLE and x<targets>
 */

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <esp_system.h>
#include <esp_random.h>   // esp_random(): the number made up for each update check
#include <esp_err.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include <Adafruit_NeoPixel.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <string.h>
#include <ctype.h>
#include <algorithm>
#include <esp_core_dump.h>
#include <esp_ota_ops.h>
#include <esp_task_wdt.h>
#include <Preferences.h>
#include <driver/gpio.h>
#include <esp_rom_gpio.h>
#include <soc/gpio_sig_map.h>
#include <MD5Builder.h>
#include "airwatch_link.h"   // the three-board link (Bluetooth and 5 GHz helper boards)
#include "airwatch_netcfg.h" // a network's width and security, for the logs (also tested on a PC)
#include "airwatch_p2p.h"    // a Wi-Fi Direct device's name (also tested on a PC)
#include "airwatch_match.h"  // pattern matcher and the fleet rules (also tested on a PC)
#include "airwatch_room.h"   // room on the log partition (also tested on a PC)
#include "airwatch_checkpoint.h"  // what is still in range is saved before the power can go (also tested on a PC)
#include "airwatch_guard.h"  // is a firmware file ours, is it signed, did it start; example passwords (also tested on a PC)

// Home Wi-Fi details live in secrets.h, next to this file, so they are never
// part of this sketch when it is shared. No secrets.h = no maintenance mode.
#if __has_include("secrets.h")
  #include "secrets.h"
#endif
// Build name: the log server's builder writes build_id.h (the git commit it
// built); a build from the Arduino IDE is "dev".
#if __has_include("build_id.h")
  #include "build_id.h"
#endif
#ifndef AIRWATCH_BUILD
  #define AIRWATCH_BUILD "dev"
#endif
#if defined(WEB_USER) && defined(WEB_PASSWORD)
  #define WEB_UI 1          // web page: road access always, home mode if below
#else
  #define WEB_UI 0
#endif
#if WEB_UI && defined(HOME_WIFI_SSID) && defined(HOME_WIFI_PASSWORD)
  #define HOME_SYNC 1
#else
  #define HOME_SYNC 0
#endif
#ifndef ROAD_AP_SSID
  #define ROAD_AP_SSID "airwatch"
#endif
#if WEB_UI && !defined(ROAD_AP_PASSWORD)
  #define ROAD_AP_PASSWORD WEB_PASSWORD
#endif
#if WEB_UI
  #include <WebServer.h>
  #include <DNSServer.h>
  #include <ESPmDNS.h>
  #include <ArduinoOTA.h>
  #include <Update.h>
#endif

// ============================================================
// BUILD OPTIONS
// ============================================================

// BLE 5 (extended adverts; long range as a switch), always: build_opt.h next to
// this file passes NimBLE-Arduino's switch (MYNEWT_VAL_BLE_EXT_ADV=1 from 2.6.0
// on, CONFIG_BT_NIMBLE_EXT_ADV=1 before) to every file of the build, the
// library included, from the Arduino IDE as well as arduino-cli. Without it
// BLE 5 adverts would go unheard, so a build without it stops here.
#if (defined(MYNEWT_VAL_BLE_EXT_ADV) && MYNEWT_VAL_BLE_EXT_ADV) || \
    (defined(CONFIG_BT_NIMBLE_EXT_ADV) && CONFIG_BT_NIMBLE_EXT_ADV)
  #define AIRWATCH_BLE5 1
#else
  #error "BLE 5 is off: build_opt.h (next to this file) is missing - it switches BLE 5 on"
#endif

// 1 = also scan Bluetooth LE advertisements (Axon body cams, TASERs, holster
//     sensors, etc.). Needs the NimBLE-Arduino 2.x library.
#define ENABLE_BLE_SCAN        1

// Set to 0 to isolate GPIO load / brownout transients from buzzer coil
#define ENABLE_BUZZER_HARDWARE 1

// 0 = active buzzer (beeps when the pin is HIGH; what v1 assumed)
// 1 = passive piezo (driven with a tone; adds a different pitch per tier)
#define BUZZER_IS_PASSIVE      0

// 1 = mark button + persistent log in the board's flash (LittleFS)
#define ENABLE_MARK_LOG        1

// 1 = read a GPS module on D7 (harmless when none is wired)
#define ENABLE_GPS             1

#if ENABLE_BLE_SCAN
  #include <NimBLEDevice.h>
#endif
#if ENABLE_MARK_LOG
  #include <FS.h>
  #include <LittleFS.h>
#endif
// Upload on arrival: with UPLOAD_URL in secrets.h, the board sends its mark
// log and alert journal to the receiver in server/ each time it joins the
// home Wi-Fi, and deletes them once the receiver confirms a matching copy.
#if HOME_SYNC && ENABLE_MARK_LOG && defined(UPLOAD_URL)
  #define AUTO_UPLOAD 1
  #include <HTTPClient.h>
  #include <miniz.h>            // the chip's ROM deflate (tdefl): compresses uploads, no code space
  #ifndef UPLOAD_TOKEN
    #define UPLOAD_TOKEN ""
  #endif
  // The receiver signs each update (airwatch_guard.h). UPDATE_KEY in secrets.h
  // (the receiver's AIRWATCH_UPDATE_KEY): an update without the right
  // signature under that key (X-Sig-Key) is refused. Without it the key is the
  // upload token (X-Sig), and an update with no signature at all (an older
  // receiver) is still taken.
  #ifdef UPDATE_KEY
    #define UPDATE_SIG_REQUIRED 1
    #define UPDATE_SIG_HEADER   "X-Sig-Key"
  #else
    #define UPDATE_KEY UPLOAD_TOKEN
    #define UPDATE_SIG_REQUIRED 0
    #define UPDATE_SIG_HEADER   "X-Sig"
  #endif
#else
  #define AUTO_UPLOAD 0
#endif
#if ENABLE_MARK_LOG
  #include <miniz.h>            // ROM deflate / inflate: logs are kept compressed (airwatch_zlog.h)
  #include <unistd.h>           // truncate(): undo an append that ran out of room
  #include "airwatch_zlog.h"
#endif
// Automatic updates: after uploading, ask the same server for its newest
// build and install it if it differs from this one. AUTO_UPDATE 0 in
// secrets.h turns it off (e.g. while testing your own builds).
#ifndef AUTO_UPDATE
  #define AUTO_UPDATE 1
#endif
#if !AUTO_UPLOAD
  #undef AUTO_UPDATE
  #define AUTO_UPDATE 0
#endif

// ============================================================
// HARDWARE PIN DEFINITIONS
// ============================================================
#if !CONFIG_IDF_TARGET_ESP32S3
  #error "The main board is a XIAO ESP32-S3 (board XIAO_ESP32S3, PSRAM=opi)"
#endif
#if defined(AIRWATCH_CUSTOM_PINS)
  // define BUZZER_PIN / LED_PIN / I2C_SDA / I2C_SCL yourself before this point
#else                                // XIAO ESP32-S3: D2=3 D3=4 D4=5 D5=6
  #define BUZZER_PIN  3
  #define LED_PIN     4
  #define I2C_SDA     5
  #define I2C_SCL     6
  #define MARK_BUTTON_PIN 2          // D1, button to GND
  #define BOOT_BUTTON_PIN 0          // on-board BOOT button
  #define GPS_RX_PIN  44             // D7 <- GPS TX
  #define GPS_TX_PIN  43             // D6 (not needed; leave GPS RX unconnected)
#endif

// Three-board build: the Bluetooth board (XIAO ESP32-S3, -C3 or -C6) and the 5 GHz board
// (XIAO ESP32-C5) send what they hear over two wires each (docs/perfboard.md).
// Harmless without them: nothing arrives, and this board keeps its own
// Bluetooth scan. The chip has three serial ports: one is the GPS, one the
// 5 GHz link (both ways), and the third (the chip's start-up text port)
// receives the Bluetooth board; its own output goes to D6, which is not
// wired. The 5 GHz link's output drives D0 as well, so one port talks to both
// helpers (every frame names the board it is for).
#ifndef ENABLE_LINK
  #define ENABLE_LINK 1
#endif
// Which alerts make a sound (the screen, LED and every log are the same either way):
//   0 = all of them (default)
//   1 = POLICE alerts only
//   2 = known police units only: exact devices you confirmed before, that the
//       receiver sends each board at home - for a car that collects data and
//       only speaks up for a sure thing. Press beeps and mode sounds stay.
#ifndef ALERT_SOUND
  #define ALERT_SOUND 0
#endif
// Which car this board is in, when one receiver serves several: set by the
// builder from the car's file (cars/<name>.h: CAR_NAME is that name). Empty =
// the first car. The receiver numbers each car's drives apart and hands each
// board only its own car's build.
#ifndef CAR_NAME
  #define CAR_NAME ""
#endif
#if ENABLE_LINK
  #define LINK_TX_PIN     7          // D8 -> 5 GHz board D7
  #define LINK_TX2_PIN    1          // D0 -> Bluetooth board D7 (same signal)
  #define LINK_RX_C5_PIN  8          // D9 <- 5 GHz board D6
  #define LINK_RX_BT_PIN  9          // D10 <- Bluetooth board D6
#endif

#define NUM_LEDS          1
// Screen: OLED_TALL 0 = the 0.91" 128x32 module, 1 = the 0.96" 128x64 module (the
// three-board case). OLED_FLIP turns the picture round for a screen mounted upside down
// (the three-board case does that, so it follows OLED_TALL unless set). Both can be set
// in secrets.h or as build flags.
#ifndef OLED_TALL
#define OLED_TALL         0
#endif
#ifndef OLED_FLIP
#define OLED_FLIP         OLED_TALL
#endif
#define SCREEN_WIDTH      128
#define SCREEN_HEIGHT     (OLED_TALL ? 64 : 32)
#define OLED_RESET        -1
#define SCREEN_ADDRESS    0x3C

// ============================================================
// TUNING & MEMORY CONSTANTS (STATIC ALLOCATION)
// ============================================================

// --- Presence / alert timing ---
// A target counts as "in range" until it has been silent this long.
constexpr uint32_t PRESENCE_TIMEOUT_MS        = 8000;
// "Moving with you" on the screen for a MAYBE (AlertView.moving): heard while we
// drove this far, for this long, and we are moving this fast.
constexpr uint32_t PACING_MIN_M   = 400;
constexpr uint32_t PACING_MIN_MS  = 15000;
constexpr float    PACING_MIN_MPH = 15.0f;
// Silent for this long = a new encounter next time (announced again).
constexpr uint32_t ENCOUNTER_GAP_MS           = 30000;
// Minimum spacing between "new target" jingles of the same tier.
constexpr uint32_t ALERT_RETRIGGER_MS         = 1500;
// Heartbeat rate follows signal strength between these two bounds.
constexpr int      HEARTBEAT_RSSI_FAR_DBM     = -90;
constexpr int      HEARTBEAT_RSSI_NEAR_DBM    = -45;
constexpr uint32_t HEARTBEAT_PERIOD_FAR_MS    = 2000;
constexpr uint32_t HEARTBEAT_PERIOD_NEAR_MS   = 250;
// A target that has been continuously present this long is probably parked
// next to you (or riding with you). LOW targets stop heart-beating; HIGH
// targets drop to one reminder every LINGER_REMINDER_MS. 0 = never quieten.
constexpr uint32_t LINGER_MS                  = 120000;
constexpr uint32_t LINGER_REMINDER_MS         = 10000;
// A new LOW/ECHO Wi-Fi target that was first heard through a data or probe
// frame waits this long before it may alert, so its access point's beacon
// has a chance to reveal a Fire/EMS/transit network name first. Beacons,
// BLE and every HIGH signature alert immediately.
constexpr uint32_t FLEET_CHECK_GRACE_MS       = 1000;
// The same for a target heard by the 5 GHz board: it comes back to a channel
// only about every 1.1-1.5 s, so 1 s would almost never see the beacon.
constexpr uint32_t FLEET_CHECK_GRACE_5G_MS    = 1600;
// Re-print a serial detection line for the same device at most this often.
constexpr uint32_t DETECTION_RELOG_MS         = 30000;

constexpr uint32_t DISPLAY_ALERT_REFRESH_MS   = 200;
constexpr uint32_t DISPLAY_IDLE_REFRESH_MS    = 1000;
constexpr uint32_t OLED_I2C_HZ                = 400000;
constexpr uint32_t STATS_INTERVAL_MS          = 2000;
constexpr uint32_t CHANNEL_HOP_RETRY_MS       = 50;
constexpr uint32_t DWELL_EXTEND_MS            = 150;   // once per channel stop, for a new target's name
// Tracking: while a 2.4 GHz target leads an alert, or waits in its fleet-check
// grace for a beacon name, every other stop is a TRACK_DWELL_MS visit to its
// channel (more sightings: the heartbeat, the name, presence), so the sweep
// keeps about five eighths of the time. At most TRACK_MAX_MS per device, and
// only while it is heard (TRACK_QUIET_MS): both, and why, in airwatch_lead.h.
constexpr uint32_t TRACK_DWELL_MS             = 150;   // > one beacon interval (102.4 ms), with this board's own
                                                       // Bluetooth scan taking 30-45 ms of every 120

// Callback-side early RSSI filter (-100 = effectively off)
constexpr bool    ENABLE_CAPTURE_RSSI_FLOOR   = true;
constexpr int8_t  CAPTURE_RSSI_MIN            = -100;

// Channel plan. 1/6/11 carry most traffic and get 6/7 of the time; 3 and 9
// sit between them so access points on 2-5 and 7-10 are still heard.
// Was 3/4: in the logs to Dec 2026, stops on 3 and 9 (1/4 of the time)
// gave 4% of the Wi-Fi alerts and 3% at 45+ mph.
constexpr uint8_t SCAN_CHANNELS[] = {1, 6, 11, 1, 6, 11, 3, 1, 6, 11, 1, 6, 11, 9};
constexpr size_t NUM_SCAN_CHANNELS = sizeof(SCAN_CHANNELS) / sizeof(SCAN_CHANNELS[0]);

// BLE passive scan duty: listen WINDOW out of every INTERVAL. The rest of
// the airtime stays with the Wi-Fi sniffer (one shared 2.4 GHz radio).
constexpr uint16_t BLE_SCAN_INTERVAL_MS       = 120;
constexpr uint16_t BLE_SCAN_WINDOW_MS         = 30;
// BLE 5 (always on, see build_opt.h): extended adverts are heard on the regular 1M radio mode
// at the same timing. Long range (Coded PHY) is a switch ("ble coded on"):
// scanning both modes splits the window between them, so it widens to
// BLE_SCAN_WINDOW_CODED_MS - less time for regular Bluetooth and Wi-Fi.
constexpr uint16_t BLE_SCAN_WINDOW_CODED_MS   = 45;
constexpr uint32_t BLE_WATCHDOG_MS            = 5000;
// Self-healing: if a radio delivers nothing at all for this long, re-arm it.
// Total silence is normal on an empty road, and re-arming is harmless there.
constexpr uint32_t WIFI_STALL_REARM_MS        = 60000;
constexpr uint32_t BLE_STALL_RESTART_MS       = 120000;

// Static Allocation Limits
// Only frames that already matched a signature are queued (~1.1 KB each).
// With PSRAM the management queue gets MGMT_IE_QUEUE_SIZE_PSRAM slots, enough
// to ride out a loop() stall in a busy area; without it, 10 in internal RAM.
constexpr size_t MGMT_IE_QUEUE_SIZE           = 10;
constexpr size_t MGMT_IE_QUEUE_SIZE_PSRAM     = 48;
// Per-device coalescing in the capture callback, before the queues: the first
// frame of an address always goes through; after that header / data frames
// (no new name evidence) at most once per HDR_COALESCE_MS for the same
// transmitter and receiver, which still feeds the heartbeat 5x a second.
// Fire/EMS/transit-named beacons that match nothing else: once per
// FLEET_COALESCE_MS per BSSID, far inside the 30 s encounter gap that keeps
// them (and their sibling radios) silenced.
constexpr uint32_t HDR_COALESCE_MS            = 200;
constexpr uint32_t FLEET_COALESCE_MS          = 1000;
// Matched Bluetooth adverts: the same address with the same evidence at most
// once per this, but only while the Bluetooth queue is half full or more.
constexpr uint32_t BLE_COALESCE_MS            = 200;
// Watch list: addresses the capture filter lets through although no static
// signature matches them - the server's known police units (with their
// sibling radios) and devices alerting right now (on a name or WPS match).
constexpr size_t   WATCH_MAX                  = 32;
constexpr uint32_t WATCH_REFRESH_MS           = 250;
constexpr size_t HEADER_QUEUE_SIZE            = 64;
constexpr size_t BLE_QUEUE_SIZE               = 24;
// 1536 (was 1024, before that 512): 53 of 64 presses still had longer frames cut
// (ie_over, up to 21 a press), and WPS - where a laptop's maker and model are -
// often sits at the end. ~0.5 KB more per waiting frame (the queue is in PSRAM).
// The 5 GHz board's frames stay at its link limit (LINK_MAX_PAYLOAD).
constexpr size_t RAW_IE_MAX                   = 1536;
// Preserve up to four trailer bytes so application-side parsing can decide
// whether the ESP-IDF delivery included an FCS instead of discarding it early.
constexpr size_t RAW_IE_CAPTURE_MAX           = RAW_IE_MAX + 4;
constexpr size_t DEVICE_CACHE_SIZE            = 64;
constexpr size_t MAX_EVENTS_PER_LOOP          = 32;
// AIRWATCH_MAX_SSID_LEN and MAX_WPS_LEN (32 each) are in airwatch_ies.h, with the parser that fills them.
constexpr size_t MAX_BLE_NAME_LEN             = 31;

// --- Mark log ---
constexpr uint32_t MARK_WINDOW_MS             = 30000;   // how far back a mark reaches
// A mark also lists alerts that ended shortly before the press (EARLIER
// lines), for a press that comes a little late. Kept short: at driving speed
// anything older is far behind you.
constexpr uint32_t MARK_EARLIER_MS            = 90000;
// The screen's "last alert" line and the web page's device list look back
// further: that is for review, not for marks.
constexpr uint32_t MARK_HISTORY_MS            = 15UL * 60UL * 1000UL;
// Distinct transmitters remembered. With PSRAM (XIAO ESP32-S3: add
// :PSRAM=opi to the board name) the table lives there and is four times
// larger; without it, 512 x ~150 bytes = ~75 KB comes from the normal heap.
// If "Heap" in the t telemetry ever gets low (under ~20000) on a board
// without PSRAM, drop RECENT_TABLE_SIZE_RAM to 384.
constexpr size_t   RECENT_TABLE_SIZE_RAM      = 512;
constexpr size_t   RECENT_WAYS                = 16;     // slots per set (both sizes divide by it)
// 4096 x 16-way: with three boards a press hears 500-900 devices, and the old
// 2048 x 8 pushed out devices still inside the mark window (290 and 518 on
// drives 271 / 272, "Table full" in capture health) when one set of 8 got a
// ninth. A 16-way set of a 4096 table overflows about once in a thousand
// windows at 1200 devices. ~1.7 MB of the 8 MB PSRAM; its index and sort
// scratch live there too (the table already did), so internal RAM goes down.
constexpr size_t   RECENT_TABLE_SIZE_PSRAM    = 4096;
static_assert(RECENT_TABLE_SIZE_RAM % RECENT_WAYS == 0 && RECENT_TABLE_SIZE_PSRAM % RECENT_WAYS == 0,
              "the recent table is split into sets of RECENT_WAYS");
static_assert(RECENT_TABLE_SIZE_PSRAM <= 65535, "recentOrder holds slot numbers in 16 bits");
constexpr size_t   OBS_QUEUE_SIZE             = 64;      // without PSRAM (internal memory)
// With PSRAM: 4x the room. The queue fills while loop() is busy writing the log
// (flash), and the three-board build sends more (Bluetooth full time, 5 GHz).
constexpr size_t   OBS_QUEUE_SIZE_PSRAM       = 256;
constexpr uint32_t OBS_THROTTLE_MS            = 1000;    // aim: one report per transmitter per second
constexpr size_t   OBS_THROTTLE_SLOTS         = 256;     // in internal memory (no PSRAM)
// With PSRAM: 8x. A crowd larger than the table makes addresses share slots and
// push each other out, and then nothing is held back: every advert / frame of
// theirs reaches loop() (which walks the whole recent table for each one).
constexpr size_t   OBS_THROTTLE_SLOTS_PSRAM   = 2048;
constexpr size_t   OBS_TEXT_LEN               = 32;      // SSID / BLE name characters kept (the full length)
#if AIRWATCH_BLE5
constexpr size_t   OBS_DETAIL_LEN             = 128;     // BLE 5 extended adverts are longer. Wi-Fi: WPS
#else
constexpr size_t   OBS_DETAIL_LEN             = 64;      // BLE: raw advert (31). Wi-Fi: WPS maker/model/name
#endif
constexpr size_t   OBS_MAX_VENDOR_OUIS        = 4;       // distinct vendor-IE codes kept per Wi-Fi device
constexpr size_t   RECENT_PROBES              = 6;       // network names a device searched for / joined (PSRAM only)
static_assert(RECENT_PROBES <= 8, "probedMask / joinedMask are 8 bits");
// Background samples: every SAMPLE_INTERVAL_MS while driving, a silent
// snapshot like a mark (no sound, no button) goes to its own file. They are
// the "normal traffic" baseline the log server's signature finder compares
// police sightings against.
constexpr uint32_t SAMPLE_INTERVAL_MS         = 3UL * 60UL * 1000UL;   // more baseline for the finder
constexpr float    SAMPLE_MIN_MPH             = 10.0f;   // with a GPS fix: only while moving
constexpr size_t   SAMPLES_FILE_MAX           = 2048UL * 1024UL;   // stop adding past this until uploaded
constexpr uint32_t MARK_DEBOUNCE_MS           = 40;
constexpr uint32_t MARK_LONG_PRESS_MS         = 800;     // held this long = "nothing is there"
constexpr uint32_t MARK_LOCKOUT_MS            = 1000;
// Taps closer together than this belong to one gesture: 1-2 taps = a
// "police" mark, 3+ taps = mute / unmute.
constexpr uint32_t MULTI_TAP_GAP_MS           = 400;    // ignore repeat presses this long
// A press this soon after the previous mark is a follow-up: a complete mark
// again, tagged followup_of= with the previous mark's number.
constexpr uint32_t MARK_FOLLOWUP_MS           = 10000;
// A press counts as "during an alert" if one was showing this recently.
constexpr uint32_t MARK_ALERT_RECENT_MS       = 15000;
constexpr uint32_t MARK_NOTICE_MS             = 3000;    // how long the OLED confirms a mark
// Marks are refused once the flash file system has less than this free, so a
// mark is never cut off half-written. The usable size follows the partition
// scheme automatically (about 2 MB with "No OTA", about 1.4 MB by default).
constexpr size_t   MARK_LOG_RESERVE_BYTES     = 256 * 1024;   // a crowded mark (2048 devices, long adverts) can pass 200 KB; presses so far hear under 900
#define MARK_LOG_PATH   "/marks.log"
#define JOURNAL_PATH    "/alerts.log"
#define JOURNAL_OLD_PATH "/alerts.1.log"
// Alert journal: two files of at most this size; when the newer one fills,
// the older one is deleted. So at most 2x this, oldest alerts dropped first.
constexpr size_t   JOURNAL_FILE_MAX           = 128 * 1024;
#define BOOT_COUNT_PATH "/boot.txt"
#define SAMPLES_PATH    "/samples.log"
// Marks, notes and background samples are kept compressed (airwatch_zlog.h):
// about a third of the room, so about three times as many drives' worth fit
// between uploads. The plain .log files above are still read and uploaded
// (logs from before this, or a board without PSRAM, which writes plain).
#define MARKS_Z_PATH    "/marks.z"
#define SAMPLES_Z_PATH  "/samples.z"
#define LFS_ROOT        "/littlefs"       // LittleFS.begin()'s mount point, for truncate()
constexpr int      ZLOG_PROBES                = 64;     // compression effort (as the uploads used)
constexpr size_t   ZLOG_SPARE_BYTES           = 16 * 1024;   // left free after appending a block
constexpr uint32_t LINK_UPD_MAX_MS            = 120000;   // a helper update (1 MB: ~13 s) gives up after this
constexpr size_t   LOG_WRITE_CHUNK            = 4096;   // a block goes to flash this much at a time
// The full record (SEEN LOG): one line per device per stay in range.
#define SEEN_PATH       "/seen.log"       // plain: never written (the record needs PSRAM), read if present
#define SEEN_Z_PATH     "/seen.z"
#define SEEN_Z_PENDING_PATH "/seen.z.pending"
constexpr uint32_t SEEN_SWEEP_MS              = 2000;    // how often ended stays are looked for
constexpr uint32_t SEEN_FLUSH_MS              = 60000;   // a block a minute (or sooner, see below)
constexpr size_t   SEEN_FLUSH_BYTES           = 96 * 1024;    // ... or once this much text is waiting
constexpr size_t   SEEN_PENDING_MAX           = 512 * 1024;   // waiting text past this is counted, not kept
constexpr uint32_t SEEN_ONGOING_MS            = 5UL * 60UL * 1000UL;   // a long stay: a progress line this often
constexpr size_t   SEEN_COMPRESS_CHUNK        = 8 * 1024;    // a block is compressed this much at a time
// What stops first when storage runs low, and with how much left: airwatch_room.h
constexpr size_t   JOURNAL_FLOOR_BYTES        = 32 * 1024;   // the alert journal (a few KB a drive) goes on until here
constexpr uint8_t  LOG_WARN_PERCENT           = 80;     // screen and console say so: get home to upload
// Copies set aside while uploading on arrival (see uploadOnArrival)
#define MARKS_PENDING_PATH      "/marks.pending"
#define ALERTS_PENDING_OLD_PATH "/alerts.pending.1"
#define ALERTS_PENDING_PATH     "/alerts.pending"
#define SAMPLES_PENDING_PATH    "/samples.pending"
#define MARKS_Z_PENDING_PATH    "/marks.z.pending"
#define SAMPLES_Z_PENDING_PATH  "/samples.z.pending"
#define RESETS_PENDING_PATH     "/resets.pending"
#define HOME_LOG_PENDING_PATH   "/home.pending"

// --- Home Wi-Fi maintenance mode (see header) ---
constexpr uint32_t HOME_SETTLE_MS             = 3000;    // home heard this long before joining
// ... except right after power-on: the car can't have driven past the end of
// the street yet, so home heard at HOME_JOIN_RSSI or better is joined at once.
constexpr uint32_t HOME_BOOT_JOIN_MS          = 60000;
constexpr uint32_t HOME_GAP_MS                = 15000;   // silent this long = no longer "at home"
constexpr int8_t   HOME_MIN_RSSI              = -85;     // ignore it when this faint
constexpr uint32_t HOME_RELEASE_MS            = 30000;   // no GPS fix: not heard this long re-arms it
constexpr uint32_t MAINT_JOIN_TIMEOUT_MS      = 20000;   // could not join in this long: give up
constexpr uint32_t MAINT_FAST_JOIN_MS         = 6000;    // direct join to the strongest AP; then scan all channels
constexpr uint32_t MAINT_RETRY_FIRST_MS       = 20000;   // after a failed join, try again this soon ...
constexpr uint32_t MAINT_RETRY_MAX_MS         = 5UL * 60UL * 1000UL;  // ... doubling up to this
constexpr uint32_t MAINT_RECOVER_MS           = 10000;   // link must be back this long to cancel leaving
constexpr float    HOME_DRIVING_MPH           = 10.0f;   // GPS: at least this fast ...
constexpr uint32_t HOME_DRIVING_MS            = 3000;    // ... for this long = driving: not at home
constexpr uint32_t MAINT_LOST_MS              = 5000;    // home network gone / very weak this long: leave
constexpr int      HOME_LEAVE_RSSI            = -88;     // this weak counts as gone (driving away)
constexpr int8_t   HOME_PARKED_RSSI           = -75;     // a drive-away lock clears when home is this strong ...
constexpr uint32_t HOME_PARKED_MS             = 10000;   // ... for this long, not driving (parked after all)
constexpr uint32_t HOME_STEADY_MS             = 120000;  // home heard this long without a break: parked, whatever
                                                         // the strength (clears a drive-away lock, ends an alert hold)
constexpr float    HOME_STOPPED_MPH           = 3.0f;    // GPS: slower than this = stopped (alerts do not delay home mode)
constexpr uint32_t HOME_PARKED_REARM_MS       = 20000;   // GPS stopped this long + home heard: parked, re-arm
constexpr uint32_t HOME_REARM_STEADY_MS       = 30000;   // no GPS fix: home heard this long re-arms a drive-away lock
constexpr float    HOME_AREA_IN_M             = 75.0f;   // home area (GPS): join the Wi-Fi only within this of home ...
constexpr float    HOME_AREA_OUT_M            = 150.0f;  // ... and back to listening only beyond this
constexpr uint32_t HOME_LEARN_MS              = 8000;    // stopped this long next to your Wi-Fi (GPS fix): this is home
constexpr int8_t   HOME_LEARN_RSSI            = -72;     // ...with your Wi-Fi this strong (the driveway, not down the street)
constexpr uint32_t HOME_MOVE_MS               = 300000;  // ... this long somewhere else entirely: you moved
constexpr int8_t   HOME_JOIN_RSSI             = -78;     // start joining at this or better (not from the street) ...
constexpr uint32_t HOME_JOIN_ANYWAY_MS        = 30000;   // ... or once stopped, or after hearing it this long
constexpr uint32_t HOME_NEAR_STOPPED_MS       = 10000;   // 75-150 m from the home spot: join once stopped this long
constexpr uint32_t MAINT_PARKED_RETRY_MS      = 10000;   // parked with no link: try to reconnect this often
constexpr uint32_t MAINT_PARKED_GIVEUP_MS     = 60000;   // ... for this long, then back off and retry later
constexpr uint32_t ROAD_WINDOW_MS             = 15000;   // road access: hold the button within this of power-up
constexpr uint32_t ROAD_HOLD_MS               = 3000;    // ...for this long
constexpr uint32_t MAINT_IDLE_MS              = 15UL * 60UL * 1000UL; // no page request this long: leave
constexpr char     DEVICE_HOSTNAME[]          = "airwatch";
// Transmit power while the web page is up. The sniffer never transmits;
// joining Wi-Fi does, in bursts of 300+ mA at full power, which can make a
// car USB supply sag far enough to reset the board (brownout). Home: enough
// to reach the house from the driveway. Road: the phone is next to it.
#define WEB_TX_POWER_HOME  WIFI_POWER_13dBm
#define WEB_TX_POWER_HOME_WEAK WIFI_POWER_17dBm   // only when home is weaker than HOME_WEAK_RSSI
constexpr int HOME_WEAK_RSSI = -67;
#define WEB_TX_POWER_ROAD  WIFI_POWER_7dBm
#define RESET_LOG_PATH     "/resets.log"
#define HOME_LOG_PATH      "/home.log"      // why it joined / waited / left at home (uploaded as kind=homelog)
constexpr size_t   HOME_LOG_MAX               = 8 * 1024;
constexpr size_t   RESET_LOG_MAX              = 8 * 1024;

constexpr int RSSI_LED_MIN                    = -95;
constexpr int RSSI_LED_MAX                    = -35;

// ============================================================
// TARGET SIGNATURE DATABASE
// ============================================================



// Alert tier of a tracked device. Higher = stronger evidence.
enum AlertTier : uint8_t {
  TIER_NONE = 0,
  TIER_ECHO = 1,   // only seen as the *receiver* of frames, LOW-category prefix
  TIER_LOW  = 2,   // transmitted a LOW signature, or receiver with HIGH prefix
  TIER_HIGH = 3    // transmitted a HIGH signature
};

// Heartbeat applies to this tier and above. POLICE only: MAYBE and MINOR
// get their announce beeps and then stay silent (the LED still shows them).
constexpr uint8_t HEARTBEAT_MIN_TIER = TIER_HIGH;

enum LabelRank : uint8_t {
  LABEL_RANK_NONE      = 0,
  LABEL_RANK_ECHO      = 1, // secondary match (address seen as receiver)
  LABEL_RANK_LOW       = 2, // any low-confidence signature
  LABEL_RANK_LOW_NAME  = 3, // low-confidence network / WPS name: more specific than a vendor
  LABEL_RANK_HIGH_PRF  = 4, // high-confidence MAC prefix (hardware OUI)
  LABEL_RANK_HIGH_WPS  = 5, // high-confidence WPS descriptor
  LABEL_RANK_HIGH_BLE  = 6, // high-confidence BLE company ID / service / name
  LABEL_RANK_HIGH_SSID = 7, // high-confidence SSID (explicit network name)
  LABEL_RANK_KNOWN     = 8  // this exact device was confirmed police before (server list)
};

enum ReasonCode : uint16_t {
  REASON_NONE           = 0x0000,
  REASON_PREFIX_HIGH    = 0x0001,
  REASON_PREFIX_LOW     = 0x0002,
  REASON_SSID_HIGH      = 0x0004,
  REASON_SSID_LOW       = 0x0008,
  REASON_WPS_HIGH       = 0x0010,
  REASON_WPS_LOW        = 0x0020,
  REASON_DIRECTED_PROBE = 0x0040,
  REASON_WILDCARD_PROBE = 0x0080,
  REASON_ECHO           = 0x0100,
  REASON_DATA_FRAME     = 0x0200,
  REASON_BLE_ADDR       = 0x0400,
  REASON_BLE_COMPANY    = 0x0800,
  REASON_BLE_SERVICE    = 0x1000,
  REASON_BLE_NAME       = 0x2000,
  REASON_FLEET_SSID     = 0x4000,  // broadcast a Fire/EMS/transit network name
  REASON_DRONE          = 0x8000   // drone: Remote ID broadcast or drone-maker address
};

enum SourceRadio : uint8_t {
  SRC_WIFI = 0,
  SRC_BLE  = 1
};

#include "airwatch_sigs.h"   // address / WPS / Bluetooth signatures and their matchers (also tested on a PC)
#include "airwatch_ies.h"    // the element parser: name, channel, WPS, Wi-Fi Direct, Remote ID (also tested on a PC)
#include "airwatch_hush.h"   // no repeat MAYBE beeps while stopped (also tested on a PC)
#include "airwatch_track.h"  // the device tracker's small rules (also tested on a PC)
#include "airwatch_button.h" // the mark button: what a press means (also tested on a PC)
#include "airwatch_entry.h"  // going into home / road mode, and restarts on the way (also tested on a PC)
#include "airwatch_drive.h"  // the drive number: carries on after the receiver's last drive (also tested on a PC)
#include "airwatch_lead.h"  // following a lead, the cruiser cluster, a deaf Wi-Fi radio (also tested on a PC)
#include "airwatch_homespot.h"  // learning where home is from the GPS (also tested on a PC)



// Factory network names that cap a LOW match at QUIET (silent: logged and
// journaled only). Upper case. The whole name must be this prefix followed by
// exactly three hex digits - Cradlepoint's default "<model>-<last 3 of MAC>".
// These are the E-series branch / office models; vehicle models (IBR900,
// IBR1700, R1900 ...) are deliberately not listed. To alert normally on one
// of these again, delete its line.
// Fixed routers you have reviewed: QUIET_ROUTERS in secrets.h (kept out of
// this public file because the places say where you drive and park). Each is
// silent, but still logged, along with its sibling radios - only while the
// GPS puts you within QUIET_RADIUS_M of where it was logged. Anywhere else,
// or without a GPS fix, it alerts as usual, so a router that turns out to be
// in a vehicle is not silenced on the road (one first heard at its spot that
// then comes along alerts once it is 1.5 radii away: quietMacLeftSpot). A police-specific (HIGH)
// signature on one always alerts. Format (normally use the review page
// instead: Routers > Fixed routers > Quiet; entries here are extra):
//   #define QUIET_ROUTERS "00:30:44:12:34:56@37.12345,-77.12345; D4:13:F8:..@.."
#ifndef QUIET_ROUTERS
  #define QUIET_ROUTERS ""
#endif
// The review page's Quiet list arrives from the receiver on each arrival
// home and is kept in QUIET_FILE_PATH. Both lists are used.
constexpr size_t QUIET_ROUTERS_MAX = 176;   // by hand 64 + automatic 48 + LE sites 16 + known units 16 + police spots 16
constexpr float  QUIET_RADIUS_M    = 300.0f;
struct QuietRouter { uint8_t mac[6]; float lat; float lon; bool site; bool unit; bool spot; };
// Known police spots (the server's "=spot" entries): where the owner saw
// police on 3+ different days. Passing one shows "POLICE SPOT" and flashes the
// LED yellow (no sound); while there, a MAYBE alert gets the POLICE sound.
constexpr float    SPOT_NEAR_M    = 400.0f;   // ~1,300 ft: about 12 s of notice at 75 mph
constexpr float    SPOT_LEAVE_M   = 600.0f;   // ...and re-armed past ~2,000 ft
constexpr uint8_t  SPOT_FLASHES   = 3;
constexpr uint32_t SPOT_FLASH_MS  = 250;
bool     atPoliceSpot   = false;
bool     spotFlashing   = false;
uint32_t spotFlashStart = 0;
QuietRouter quietRouters[QUIET_ROUTERS_MAX];
size_t      numQuietRouters = 0;

// Emptied at the owner's request (Dec 2026): IBR200-, MBR1200B- and the
// E100/E102/E110/E300/E3000 factory names now alert and log as normal until
// the drives prove one stationary (then quiet it by place: Fixed routers tab).
// To cap a factory name at QUIET again, list its prefix here.
const char* const quietSsidTargets[] = {
  ""
};
constexpr size_t NUM_QUIET_SSID_TARGETS = 0;   // empty: see above
// A quieted device keeps its own label (what it matched); why it is quiet
// goes in the journal as quiet=router / quiet=site / quiet=fire. (Until Dec 2026 every
// quieted device was labelled "Cradlepoint E-series", a leftover from when
// only those factory names were quiet; the review server repairs old rows.)

// Bluetooth company IDs of phone / laptop / watch makers. Adverts from a
// random address carrying one of these, and matching no signature, are
// flagged as phone-type: kept in marks, left out of background samples.
const uint16_t blePhoneCompanyIds[] = {
  0x004C,   // Apple
  0x0006,   // Microsoft
  0x0075    // Samsung
};
constexpr size_t NUM_BLE_PHONE_COMPANY_IDS = sizeof(blePhoneCompanyIds) / sizeof(blePhoneCompanyIds[0]);

// Google / Android service UUIDs (Fast Pair, Nearby, Find My Device network).
// Random-address adverts whose first service is one of these, and that match
// no signature, are phones, earbuds and trackers: flagged as phone-type (kept
// in marks, left out of background samples).
const uint16_t blePhoneServiceIds[] = {
  0xFCF1, 0xFEF3, 0xFE9F, 0xFE2C, 0xFEAA
};
constexpr size_t NUM_BLE_PHONE_SERVICE_IDS = sizeof(blePhoneServiceIds) / sizeof(blePhoneServiceIds[0]);

// Drone Remote ID (ASTM F3411, required on most US drones): over Bluetooth,
// service data for UUID 0xFFFA with app code 0x0D; over Wi-Fi, a beacon
// vendor element with OUI FA:0B:BC, type 0x0D. Logged and given one tick
// (MINOR), never more: hobby drones send it too.
constexpr uint16_t BLE_REMOTE_ID_SERVICE = 0xFFFA;
// REMOTE_ID_APP_CODE and WIFI_REMOTE_ID_OUI are in airwatch_ies.h, with the parser that reads them.
const char* const  DRONE_LABEL           = "Drone (Remote ID)";

// Axon body camera: puts the text BWCDEVICE in its own Bluetooth advert
// (seen reversed, inside a little-endian 128-bit UUID). Address-independent,
// so it still works when the camera changes its address. From SquachWatch-CYD.
const char* const  AXON_BWC_TAG          = "BWCDEVICE";
const char* const  AXON_BWC_LABEL        = "Axon Body Cam";


// ============================================================
// DATA STRUCTURES
// ============================================================

struct HeaderEvent {
  uint8_t  addr1[6];
  uint8_t  addr2[6];
  uint8_t  addr3[6];
  uint8_t  addr4[6];       // Valid only for ToDS=1 + FromDS=1 data frames
  int8_t   rssi;           // RSSI always belongs to addr2 (the RF transmitter)
  uint8_t  channel;
  uint8_t  frameType;      // WIFI_PKT_MGMT or WIFI_PKT_DATA
  uint8_t  subtype;
  uint8_t  dsFlags;        // bit0 = ToDS, bit1 = FromDS
  bool     hasAddr4;
  uint8_t  heardOn;        // loop() only: the tuned channel when channel was corrected from the DS element (0 = same)
};
static_assert(sizeof(HeaderEvent) <= 40, "HeaderEvent unexpectedly large");

struct MgmtIeEvent {
  HeaderEvent header;
  uint16_t    ieAvailableLen;
  uint16_t    ieLen;
  uint8_t     ieData[RAW_IE_CAPTURE_MAX];
};
// Copied into the queue (mgmtIeQueueCap slots: 48 x ~1.6 KB in PSRAM, or 10 in
// internal RAM) from a static buffer in the Wi-Fi callback - never the stack.
static_assert(sizeof(MgmtIeEvent) <= 1650, "MgmtIeEvent exceeds safe boundary limit");

struct BleEvent {
  uint8_t     mac[6];      // most-significant byte first, like a Wi-Fi MAC
  int8_t      rssi;
  uint8_t     category;    // TargetCategory of the best match
  uint8_t     labelRank;
  uint16_t    reasons;
  uint8_t     prefixIdx;   // 0xFF if none (counted safely in loop())
  uint8_t     companyMask; // bitmask of matched bleCompanyTargets
  uint8_t     serviceMask; // bitmask of matched bleServiceTargets
  uint8_t     nameMask;    // bitmask of matched bleNameTargets
  bool        soloCompany; // HIGH only because of a company ID: confirm with a 2nd advert
  const char* label;
};

// --- Mark log: a compact note that "this transmitter was just heard" ---
enum ObsKind : uint8_t {
  OBS_BEACON     = 0x01,
  OBS_PROBE_REQ  = 0x02,
  OBS_PROBE_RESP = 0x04,
  OBS_DATA       = 0x08,
  OBS_MGMT_OTHER = 0x10,
  OBS_BLE        = 0x20,   // BLE advert, random address
  OBS_BLE_PUBLIC = 0x40,   // BLE advert, public (vendor-assigned) address
  OBS_HAS_CID    = 0x80    // bleCompany is valid
};
constexpr uint8_t OBS_RADIO_BLE = OBS_BLE | OBS_BLE_PUBLIC;   // set = heard on Bluetooth

struct Observation {
  uint8_t  mac[6];
  uint8_t  kind;           // ObsKind bits
  int8_t   rssi;
  uint8_t  channel;        // 0 for BLE
  uint16_t bleCompany;
  uint16_t bleService;     // first 16-bit service UUID seen, 0 if none
  char     text[OBS_TEXT_LEN + 1];   // SSID (Wi-Fi) or advertised name (BLE)
  uint8_t  detailLen;      // BLE: bytes of raw advert in detail[]. Wi-Fi: unused
  uint8_t  ouiCount;       // Wi-Fi: vendor-IE codes in ouis[]
  bool     hasPeer;        // Wi-Fi: peer[] is valid
  uint8_t  peer[6];        // Wi-Fi: the unicast address it was sending to
  uint8_t  ouis[OBS_MAX_VENDOR_OUIS * 3];
  uint8_t  detail[OBS_DETAIL_LEN];   // BLE: raw advert. Wi-Fi: WPS text, NUL-terminated
  uint32_t fp;             // Wi-Fi: layout fingerprint of its beacon / probe (0 = none)
  NetCfg   net;            // Wi-Fi: channel width and security (beacon / probe answer)
  bool     phone;          // BLE: phone/earbud/tracker-type advert (in marks, not in samples)
  bool     hidden;         // Wi-Fi: beacon / probe answer of a hidden network
  uint8_t  apChannel;      // Wi-Fi: channel it says it is on (DS element), 0 = not given
  bool     joined;         // Wi-Fi: text is the network it asked to join (assoc / reassoc request)
};

struct RecentEntry {
  bool     valid;
  uint8_t  mac[6];
  uint8_t  kinds;
  int8_t   bestRssi;
  uint8_t  channel;
  uint16_t reports;        // distinct clock seconds in which it was heard
  uint32_t lastSeen;
  uint32_t lastCountedSec; // the clock second most recently counted in reports
  uint32_t firstSeen;      // start of the current stay in range
  uint16_t bleCompany;
  uint16_t bleService;
  char     text[OBS_TEXT_LEN + 1];
  uint8_t  detailLen;      // BLE: bytes of raw advert in detail[]. Wi-Fi: unused
  uint8_t  ouiCount;       // Wi-Fi: vendor-IE codes in ouis[]
  bool     hasPeer;        // Wi-Fi: peer[] is valid
  uint8_t  peer[6];        // Wi-Fi: the unicast address it was sending to
  uint8_t  ouis[OBS_MAX_VENDOR_OUIS * 3];
  uint8_t  detail[OBS_DETAIL_LEN];   // BLE: raw advert. Wi-Fi: WPS text, NUL-terminated
  uint8_t  probeCount;     // names in recentProbes[slot]
  uint8_t  probedMask;     // bit i: it searched for recentProbes[slot][i] (probe request)
  uint8_t  joinedMask;     // bit i: it asked to join recentProbes[slot][i] (assoc / reassoc)
  uint32_t fp;             // Wi-Fi: layout fingerprint (see obsExtractIeDetail), 0 = none
  NetCfg   net;            // Wi-Fi: channel width and security, 0 = not known
  bool     phone;          // BLE: phone-type advert: written in marks, left out of samples
  bool     hidden;         // Wi-Fi: a hidden network's beacon / probe answer
  uint8_t  apChannel;      // Wi-Fi: its own channel (DS element) - vs ch= the board was tuned to
  // The full record (see "SEEN LOG"): where this stay began and where its
  // signal was strongest, and when it was last written.
  float    fromLat, fromLon;    // position when the stay began (hasFrom)
  float    bestLat, bestLon;    // position at bestRssi (hasBestPos)
  uint32_t bestAt;              // millis() of bestRssi
  uint32_t seenWrittenAt;       // millis() of its last SEEN line (0 = none yet this stay)
  uint8_t  bestMph;
  bool     hasFrom, hasBestPos;
  bool     seenDone;            // this stay's final SEEN line is written
};

// Small always-in-RAM companion of recentTable[], one per slot, holding
// everything the per-frame search and the 1 Hz screen count need. The big
// entries (which may live in slower PSRAM) are only touched on a match.
struct RecentIndex {
  uint32_t key;            // 0 = slot free; else address hash, bit 0 = Bluetooth
  uint32_t lastSeen;
  int8_t   bestRssi;
};

// Per-task "did I already report this address in the last second" memory.
// Starts on its own small arrays; setup() moves it to bigger ones in PSRAM
// before any radio starts (obsThrottlesToPsram).
struct ObsThrottle {               // all zero at start (no stored image)
  uint32_t  smallKey[OBS_THROTTLE_SLOTS];
  uint32_t  smallAt[OBS_THROTTLE_SLOTS];
  uint32_t* key;                   // nullptr = the small arrays
  uint32_t* at;
  uint32_t  slots;                 // 0 = OBS_THROTTLE_SLOTS
};

// One observation of a target, from either radio.
struct Sighting {
  uint8_t     mac[6];
  uint8_t     src;         // SourceRadio
  uint8_t     tier;        // AlertTier this observation supports
  bool        viaEcho;     // target was the receiver, not the transmitter
  bool        hasRssi;     // rssi describes the target itself
  bool        ssidSeen;    // came from a beacon / probe response (network name was checked)
  bool        quiet;       // that network name is on the quiet list
  bool        needsSecond; // HIGH evidence that counts as LOW until heard twice
  bool        site;        // an LE site's own network at its spot (silent; journal quiet=site)
  bool        fire;        // it searches for a fire department's network (silent; journal quiet=fire)
  const char* ssid;        // network name it broadcast (printable), or nullptr
  const char* asked;       // network name it searched for (probe request), or nullptr
  const char* wps;         // WPS field that matched, or nullptr
  int8_t      rssi;
  uint8_t     channel;     // Wi-Fi channel, 0 for BLE
  uint8_t     heardOn;     // the channel the radio was tuned to, if not channel (0 = same)
  uint16_t    reasons;
  const char* label;
  uint8_t     labelRank;
};

struct TrackedDevice {
  bool        valid;
  bool        suppressed;      // true if identified as Fire/EMS/non-police
  uint8_t     tiedBy;          // ... how (FleetTie, airwatch_sigs.h): 0 = by its own fleet name or surely; as a serial-number
                               // neighbour of a fleet router (let go when it gives its own name); as a derived address near one
  bool        quietCap;        // quiet-list router: LOW evidence counts as one tick only
  bool        quietSite;       // ... and it is quiet as an LE site (an agency network at its spot)
  bool        quietFire;       // ... or because it searches for a fire department's network (this device alone)
  bool        hushed;          // its new-alert beep was held back: stopped, it beeped here already (journal hushed=stopped)
  bool        soundOff;        // no sound by ALERT_SOUND (journal sound=off)
  bool        sounded;         // it really was heard this encounter: jingle or heartbeat (mark log beeped=)
  uint8_t     mac[6];
  uint8_t     src;             // radio of the most recent direct sighting
  uint8_t     tier;            // best tier this encounter
  uint8_t     announcedTier;   // best tier already announced this encounter
  bool        soundPending;    // its new-alert jingle was refused by a louder sound: retry
  bool        hushRetry;       // its held-back beep was due and refused by the rate limit: ask again (heldBackAsk)
  bool        soundedBack;     // POLICE, went out of range and came back: its new-alert sound has played again (once)
  bool        echoOnly;        // never heard transmitting this encounter
  bool        hasRssi;
  int16_t     smoothedRssiFp8;
  uint8_t     channel;
  uint32_t    firstSeen;       // start of this encounter
  uint32_t    lastSeen;
  uint32_t    lastDirectSeen;
  uint32_t    lastLogAt;
  uint32_t    holdUntil;       // may not alert before this (fleet-check grace)
  bool        rider;           // silenced, and not as a fleet's router: it was seen using one (airwatch_sigs.h)
  uint32_t    riderTiedAt;     // ... last seen using it then
  uint8_t     riderOf[6];      // ... and this is that router
  uint32_t    guessTiedAt;     // silenced on a guess (tiedBy): a device silenced surely last stood behind it then (airwatch_track.h)
  uint16_t    sightings;
  uint16_t    reasonMask;
  const char* label;
  uint8_t     labelRank;
  char        ssid[AIRWATCH_MAX_SSID_LEN + 1];  // network name it broadcast, if heard
  char        asked[AIRWATCH_MAX_SSID_LEN + 1]; // network name it searched for (journal: asked=)
  char        wps[MAX_WPS_LEN + 1];             // WPS field that matched (journal: wps=)
  int8_t      bestRssi;        // strongest direct signal this encounter (-127 = none)
  bool        journaled;       // this encounter's alert is already in the journal
  uint32_t    journalCheckAt;  // millis() of its last "still in range" journal line (0 = none): airwatch_checkpoint.h
  uint32_t    journalAt;       // millis() of its last finished line this encounter (0 = none): comebackLineDue()
  uint8_t     journalTier;     // its tier in that line (a stronger one is written at once)
  bool        hasPos;          // posLat/posLon valid: where its signal was strongest
  float       posLat;
  float       posLon;
  uint8_t     posMph;          // our speed there (stationary router vs. something pacing you)
  bool        hasTrail;        // fromLat/Lon and toLat/Lon valid
  float       fromLat;         // where its signal was first heard (with a GPS fix) ...
  float       fromLon;
  float       toLat;           // ... and last heard
  float       toLon;
  float       stepLat;         // last point counted into movedM
  float       stepLon;
  uint32_t    movedM;          // how far WE drove while hearing it (stationary router: short)
  bool        cluster;         // was part of a cruiser cluster this encounter (journal)
  uint8_t     role;            // GEAR_* of its label (cruiser cluster)
  uint32_t    trackStart;      // when channel tracking for it began this encounter (0 = not yet)
  uint8_t     bestChannel;     // channel of its strongest direct signal (its own channel, not a
                               // neighbour it leaked onto): what tracking revisits
};

// Signal timeline: for each tracked device, its strongest signal in each
// second of the encounter (index 0 = first heard), up to TIMELINE_SECONDS.
// 0 = not heard that second. Written to the journal and marks as tl=, so the
// review page can chart how the signal rose and fell.
constexpr size_t TIMELINE_SECONDS = 180;
int8_t* deviceTimeline = nullptr;       // DEVICE_CACHE_SIZE x TIMELINE_SECONDS (PSRAM when present)

struct Note {
  uint16_t freqHz;   // used only when BUZZER_IS_PASSIVE
  uint16_t onMs;
  uint16_t gapMs;
};

constexpr size_t AUDIO_MAX_NOTES = 4;

struct AudioState {
  Note     notes[AUDIO_MAX_NOTES];
  uint8_t  count;
  uint8_t  index;
  uint8_t  priority;
  bool     active;
  bool     sounding;
  uint32_t phaseEnd;
};

// What the OLED / LED should show right now.
// Home mode by GPS position (see "Home area" near homeDriving).
enum HomeArea : uint8_t { AREA_UNKNOWN = 0, AREA_INSIDE, AREA_NEAR, AREA_OUTSIDE };

struct AlertView {
  bool     active;
  uint8_t  tier;
  bool     echoOnly;
  bool     hasRssi;
  int8_t   rssi;
  uint8_t  channel;
  uint8_t  src;
  uint8_t  count;      // targets currently in range
  bool     quiet;      // lead target is a quiet-list router
  bool     moving;     // a MAYBE that has come along with us (see PACING_*): MOVING on the screen
  char     label[24];
};

struct DisplaySnapshot {
  bool    inAlert;
  bool    moving;
  bool    muted;
  uint8_t tier;
  bool    echoOnly;
  bool    hasRssi;
  uint8_t channel;
  uint8_t src;
  uint8_t count;
  int8_t  rssi;
  char    label[24];

  bool equals(const DisplaySnapshot& other) const {
    if (inAlert != other.inAlert || muted != other.muted) return false;
    if (inAlert) {
      return (tier == other.tier) &&
             (echoOnly == other.echoOnly) &&
             (hasRssi == other.hasRssi) &&
             (channel == other.channel) &&
             (src == other.src) &&
             (count == other.count) &&
             (rssi == other.rssi) && (moving == other.moving) &&
             (strncmp(label, other.label, sizeof(label)) == 0);
    }
    return (channel == other.channel);
  }
};

// ============================================================
// ALERT SOUNDS
// ============================================================
// Rhythm carries the meaning so an active buzzer works; pitch is a bonus.

const Note JINGLE_NEW_HIGH[]  = {{2200, 70, 45}, {2800, 70, 45}, {3400, 200, 0}};
const Note JINGLE_NEW_LOW[]   = {{1600, 80, 60}, {2000, 80, 0}};
const Note JINGLE_NEW_ECHO[]  = {{1000, 35, 0}};
const Note JINGLE_BEAT_HIGH[] = {{2800, 30, 70}, {2800, 30, 0}};
const Note JINGLE_BEAT_LOW[]  = {{1600, 30, 0}};
const Note JINGLE_MARK[]      = {{1200, 300, 0}};                  // one long beep: mark saved
const Note JINGLE_MUTE[]      = {{3000, 60, 50}, {2400, 60, 50}, {1800, 140, 0}}; // falling: muted
const Note JINGLE_UNMUTE[]    = {{1800, 60, 50}, {2400, 60, 50}, {3000, 140, 0}}; // rising: sound on
const Note JINGLE_ROAD[]      = {{1800, 60, 60}, {2400, 60, 60}, {3000, 60, 0}}; // three rising: road access starting
const Note JINGLE_MARK_NOTHING[] = {{1200, 300, 150}, {1200, 300, 0}}; // two long beeps: "nothing is there"

constexpr uint8_t AUDIO_PRIO_BEAT = 1;
constexpr uint8_t AUDIO_PRIO_ECHO = 2;
constexpr uint8_t AUDIO_PRIO_LOW  = 3;
constexpr uint8_t AUDIO_PRIO_HIGH = 4;
constexpr uint8_t AUDIO_PRIO_BOOT = 5;

// ============================================================
// STATIC BUFFERS & GLOBAL STATE
// ============================================================

Adafruit_NeoPixel strip(NUM_LEDS, LED_PIN, NEO_GRB + NEO_KHZ800);

Adafruit_SSD1306 display(
    SCREEN_WIDTH,
    SCREEN_HEIGHT,
    &Wire,
    OLED_RESET,
    OLED_I2C_HZ,
    OLED_I2C_HZ
);

QueueHandle_t mgmtIeQueue = nullptr;
QueueHandle_t headerQueue = nullptr;
QueueHandle_t bleQueue    = nullptr;
StaticQueue_t mgmtIeQueueControl;
StaticQueue_t headerQueueControl;
StaticQueue_t bleQueueControl;
uint8_t*     mgmtIeQueueStorage = nullptr;   // PSRAM when there is some (tasks only touch it)
size_t       mgmtIeQueueCap     = MGMT_IE_QUEUE_SIZE;
alignas(4) uint8_t headerQueueStorage[HEADER_QUEUE_SIZE * sizeof(HeaderEvent)];
alignas(4) uint8_t bleQueueStorage[BLE_QUEUE_SIZE * sizeof(BleEvent)];

TrackedDevice deviceCache[DEVICE_CACHE_SIZE];

// Mark log state
QueueHandle_t obsQueue = nullptr;
StaticQueue_t obsQueueControl;
size_t        obsQueueCap = OBS_QUEUE_SIZE;   // slots actually made (more with PSRAM)
RecentEntry* recentTable = nullptr;     // recentCap entries, allocated in setup()
RecentIndex* recentIndex = nullptr;
uint16_t*    recentOrder = nullptr;     // scratch for sorting a mark
// Network names each recent device searched for (probe requests), up to
// RECENT_PROBES per device. PSRAM only; without it, just one (text).
typedef char ProbeNames[RECENT_PROBES][OBS_TEXT_LEN + 1];
ProbeNames*  recentProbes = nullptr;
size_t       recentCap   = 0;
bool         recentInPsram = false;
bool         dumpInProgress = false;    // mark log is printing: hold other serial output
ObsThrottle wifiObsThrottle;     // touched only by the Wi-Fi task
ObsThrottle wifiCapThrottle;     // Wi-Fi task: per-device coalescing before the queues
volatile uint32_t capCoalesced = 0;   // frames not queued because the same device was queued just before

// Watch list (see WATCH_MAX): loop() rebuilds the inactive copy, then flips
// watchActive; the capture callbacks only read the active one, never lock.
struct WatchList {
  uint8_t n;
  uint8_t mac[WATCH_MAX][6];
  bool    unit[WATCH_MAX];       // a known police unit: its sibling radios count too
};
WatchList        watchLists[2];
volatile uint8_t watchActive = 0;
volatile uint32_t watchHits  = 0;   // frames let through by the watch list alone
ObsThrottle bleObsThrottle;      // touched only by the BLE host task

#if ENABLE_LINK
// One helper board as this board sees it. The link task writes the frames'
// contents (under linkMux); loop() decides up / down and prints.
struct LinkPeer {
  const char* name;
  uint8_t     role;
  volatile uint32_t lastAt  = 0;     // millis() of its last good frame (0 = never)
  volatile uint32_t frames  = 0;
  volatile bool     helloNew = false;
  volatile uint32_t helloSeq = 0;    // HELLOs received: a fresh one can be told from the last one
  LinkHello   hello{};
  LinkStatus  status{};
  volatile uint32_t statusAt = 0;    // millis() of its last STATUS (0 = none yet)
  bool        up = false;            // loop()'s view: a frame within LINK_DOWN_MS
  bool        covering = false;      // Bluetooth board, loop()'s view: up AND its last STATUS says it is listening
  char        bad[24] = "";          // a build that failed to install on it (skipped until a newer one)
  char        trial[24] = "";        // a build sent to it and not yet seen to stay (linkTrialSays); loop() only
  bool        tell = false;          // the trial ended: the receiver is told at home (maintTick)
  // Its capture over this drive (since this board started), loop() only, for
  // every mark and sample header: its own counters restart when it does, so
  // these add up the changes between its STATUS messages.
  struct { uint32_t heard, sent, lost, cut, chFail; } tot{};
  uint32_t    chFailMask = 0;        // 5 GHz: channels refused this drive (bit i = LINK_5G_CHANNELS[i])
  LinkStatus  prev{};
  bool        havePrev = false;
  bool        everUp = false;        // heard at least once this drive: from then on, gaps count
  uint32_t    downMs = 0;            // ... time since then it was gone or not listening
  uint16_t    gone = 0;              // ... times it went away
  uint8_t     setupFail = 0;         // the first setup failure it reported this drive (LINK_SETUP_...)
  uint32_t    lastTickAt = 0;
  LinkPeer(const char* n, uint8_t r) : name(n), role(r) {}
};
LinkPeer linkBt("Bluetooth", LINK_ROLE_BT), linkC5("5 GHz", LINK_ROLE_C5);
// The Bluetooth board's long range (Coded PHY): off unless "bt coded on". No
// signature is known to use it, and with it on the regular mode, where every
// known police signature is heard, gets only half the time (50 of every 100 ms).
bool         btCodedOn = false;
portMUX_TYPE linkMux = portMUX_INITIALIZER_UNLOCKED;
LinkParser   linkParseBt, linkParseC5;          // 1.2 KB each: static, never on a stack
static void linkHealthPrint(Print& f, const LinkPeer& p, const char* tag, uint32_t badFrames);
ObsThrottle  linkWifiObsThrottle;             // touched only by the link task
ObsThrottle  linkWifiCapThrottle;             // link task: per-device coalescing before the queues
ObsThrottle  linkBleObsThrottle;
volatile uint32_t linkWifiFrames = 0, linkBleAdverts = 0;
volatile bool     linkUpdating   = false;       // a helper is being updated: its data is ignored
LinkUpdReply      linkReply{};                  // the last update reply (under linkMux)
volatile uint8_t  linkReplyFrom  = 0;
volatile uint32_t linkReplySeq   = 0;
constexpr float    LINK_FAST_ON_MPH  = 45.0f;    // from here the 5 GHz board is told the car drives fast ...
constexpr float    LINK_FAST_OFF_MPH = 38.0f;    // ... until below this
constexpr uint32_t LINK_DOWN_MS  = 3000;        // no frame this long: that helper is gone
#endif
volatile uint32_t obsDrops         = 0;
volatile uint32_t phoneShed        = 0;     // phone-type adverts not queued while the queue was over half full
bool     markLogReady              = false;
uint8_t  markLogPercent            = 0;     // how full the mark storage is
bool     telemetryOn               = false; // 2-second serial stats ('t' toggles)
volatile uint32_t wifiFramesSeen   = 0;     // every frame the sniffer delivers
uint32_t wifiRearms                = 0;
uint32_t wifiRearmFails            = 0;     // re-arms where a step failed (this drive)
const char* wifiRearmFailStep      = nullptr;   // the first step that failed (this drive)
uint32_t bleRestarts               = 0;
uint32_t bootCount                 = 0;
uint16_t markCount                 = 0;     // marks saved since power-on
uint32_t noticeUntil               = 0;
bool     noticeActive              = false;
bool     noticeDirty               = false;   // text changed: redraw now
char     noticeLine1[22]           = "";
char     noticeLine2[22]           = "";
DisplaySnapshot lastRenderedState{};
AlertView alertView{};
// The most recent alert, kept after it ends so a mark can still name it.
AlertView lastAlert{};
bool      lastAlertValid = false;
uint32_t  lastAlertAt    = 0;      // last moment it was still showing
AudioState audio{};
// Alert sounds muted (3 taps). Kept across the board's own reboots (leaving
// the web page), cleared when the power is cut.
bool     audioMuted = false;
RTC_NOINIT_ATTR uint32_t muteMagic;
constexpr uint32_t MUTE_MAGIC = 0x5EE0FF00UL;


// Signature counters (modified exclusively on the loop() task for thread safety)
uint32_t prefixTargetHits[NUM_PREFIX_TARGETS]          = {0};
uint32_t ssidTargetHits[NUM_SSID_TARGETS]              = {0};
uint32_t wpsTargetHits[NUM_WPS_TARGETS]                = {0};
uint32_t bleCompanyTargetHits[NUM_BLE_COMPANY_TARGETS] = {0};
uint32_t bleServiceTargetHits[NUM_BLE_SERVICE_TARGETS] = {0};
uint32_t bleNameTargetHits[NUM_BLE_NAME_TARGETS]       = {0};
uint32_t suppressedDevicesTotal                        = 0;

uint32_t channelHopMs              = 250;
// While the Bluetooth board covers Bluetooth, this board's own scan is off and
// its Wi-Fi has the radio all the time: a shorter stop sweeps 2.4 GHz faster.
// 1, 6 and 11 are still heard on every 2 s pass (tools/sched_sim.py, the
// "2.4GHz BT board" cases); 3 and 9 go from ~0.75 to ~0.87. Back to
// channelHopMs when it stops covering. A dwell set by hand (0-3) stays.
constexpr uint32_t DWELL_BT_BOARD_MS = 150;
uint32_t dwellSharedMs             = 250;   // the dwell with this board's own Bluetooth scanning
bool     dwellByHand               = false;

// Counters written from the Wi-Fi / BLE tasks, read from loop(). They are
// statistics only, so a torn read is harmless.
volatile uint32_t mgmtFramesSeen        = 0;  // probe req / probe resp / beacon inspected
volatile uint32_t mgmtFramesFiltered    = 0;  // ...and dropped as uninteresting
volatile uint32_t selectedFrames        = 0;
volatile uint32_t totalDrops            = 0;
volatile uint32_t selectedMgmtIeFrames  = 0;
volatile uint32_t selectedHeaderFrames  = 0;
volatile uint32_t mgmtIeDrops           = 0;
volatile uint32_t headerDrops           = 0;
volatile uint32_t ieFramesOverCaptureLimit = 0;
volatile uint32_t bleAdvertsSeen        = 0;
volatile uint32_t bleExtAdvertsSeen     = 0;     // BLE 5 extended (non-legacy) adverts
volatile uint32_t bleCodedAdvertsSeen   = 0;     // BLE 5 long range (Coded PHY) adverts
bool              bleCodedOn            = false; // "ble coded on": also scan long range (NVS)
volatile uint32_t bleMatches            = 0;
volatile uint32_t bleAxonBwcHits        = 0;     // Axon body-cam tag adverts
volatile uint32_t bleRemoteIdHits       = 0;     // drone Remote ID adverts (Bluetooth)
volatile uint32_t bleDrops              = 0;

volatile uint32_t ieDistribution[3][6]  = {{0}};
volatile uint16_t maxIeObserved[3]      = {0};
volatile uint32_t wpsHitsCaptured       = 0;
volatile uint16_t maxWpsStartObserved   = 0;
volatile uint16_t maxWpsEndObserved     = 0;
volatile uint32_t ssidIeSeenFrames      = 0;
volatile uint32_t wildcardSsidFrames    = 0;
volatile uint32_t wildcardProbeFrames   = 0;

uint16_t mgmtQueueWatermarkBoot         = 0;
uint16_t mgmtQueueWatermarkInterval     = 0;
uint16_t headerQueueWatermarkBoot       = 0;
uint16_t headerQueueWatermarkInterval   = 0;
uint16_t bleQueueWatermarkBoot          = 0;

uint32_t cacheEvictions            = 0;     // tracked (alert) devices pushed out of deviceCache
uint32_t recentEvictions           = 0;     // heard devices pushed out of the recent table while still recent
uint32_t sightingCount             = 0;
uint32_t encounterCount[4]         = {0};   // new encounters by AlertTier
uint32_t heartbeatCount            = 0;
uint32_t prefixHitsTotal           = 0;
uint32_t ssidHitsTotal             = 0;
uint32_t wpsHitsTotal              = 0;
uint32_t channelErrors             = 0;
uint32_t fcsTrimmedIeFrames        = 0;
uint32_t dsChannelCorrected        = 0;   // queued beacons / probe responses heard from a neighbouring channel (loop() only)
uint32_t malformedIeFrames         = 0;
bool     displayReady              = false;
bool     bleReady                  = false;

// Home Wi-Fi maintenance mode
volatile uint32_t homeBeaconCount  = 0;     // written by the Wi-Fi task
volatile int8_t   homeBeaconRssi   = 0;
// Strongest home access point heard lately (Wi-Fi task writes, loop reads):
// joining it directly skips the all-channel scan.
volatile uint8_t  homeBestBssid[6] = {};
volatile uint8_t  homeBestChannel  = 0;
volatile int8_t   homeBestRssi     = -127;
volatile uint32_t homeBestAt       = 0;
portMUX_TYPE      homeBestMux      = portMUX_INITIALIZER_UNLOCKED;   // the four above change together
bool     maintFastJoin             = false; // this join went straight to homeBestBssid
// Arrival timing (sent to the receiver as kind=arrival): where the time goes.
uint32_t arrivalHeardAt            = 0;     // home Wi-Fi first heard in this streak
uint32_t arrivalStartAt            = 0;     // joining started
uint32_t arrivalJoinMs             = 0;     // joining took
uint32_t arrivalAssocMs            = 0;     // ...of which: until associated with the access point
volatile uint32_t maintAssocAt     = 0;     // millis() when the access point accepted us (0 = not yet)
bool     arrivalWasFast            = false; // joined via the direct (fast) path
uint32_t uploadBytesSent           = 0;
RTC_NOINIT_ATTR uint32_t lastUpdateMagic;   // the previous arrival's update download (it reboots)
RTC_NOINIT_ATTR uint32_t lastUpdateMs;
RTC_NOINIT_ATTR uint32_t lastUpdateBytes;
constexpr uint32_t LAST_UPDATE_MAGIC = 0x0DA7E5EDUL;
bool     maintActive               = false; // web mode: home Wi-Fi joined/joining, or road network up
bool     maintRoad                 = false; // web mode is the road network (own access point)
bool     maintConnected            = false;
uint32_t maintStartedAt            = 0;
uint32_t maintLastRequestAt        = 0;
bool     homeLocked                = false; // stay out until away from home a while
bool     homeLockLeave             = false; // ...a drive-away lock: strong steady home Wi-Fi also clears it
// Survives a software reboot (not a power cut): set when we reboot out of
// maintenance on purpose, so it does not re-enter while still parked at home.
RTC_NOINIT_ATTR uint32_t maintLockMagic;
constexpr uint32_t MAINT_LOCK_MAGIC = 0xA17E5EEDUL;
constexpr uint32_t MAINT_LEAVE_MAGIC = 0xA17E1EA5UL;
// A join that failed is not "you left": retry while parked, backing off.
RTC_NOINIT_ATTR uint32_t maintRetryMagic;
RTC_NOINIT_ATTR uint32_t maintRetryCount;
constexpr uint32_t MAINT_RETRY_MAGIC = 0x5E77A1A1UL;
// Failed tries in a row, for walking the HOME_WIFI_BSSID list (valid with
// maintRetryMagic). Not capped like maintRetryCount (that one sets the back-off
// and stops at 16), so the walk never stalls on one access point.
RTC_NOINIT_ATTR uint32_t homeJoinTurn;
uint32_t homeRetryAt               = 0;     // after a failed join: not before this (millis)
// Set while the web page is up, so a crash there is recognised on reboot.
// (WEB_SAVING_MAGIC: closing the full record on the way in, see airwatch_entry.h.)
RTC_NOINIT_ATTR uint32_t webActiveMagic;
RTC_NOINIT_ATTR uint32_t saveSkipMagic;          // that save crashed: this arrival goes in without it
char     lastResetText[200]        = "";
bool     lastResetBad              = false;   // crash, freeze or brownout
bool     crashedInWeb              = false;   // ...while the web page was up, or on the way in
bool     crashedInSave             = false;   // ...closing the full record on the way in
bool     skipEntrySave             = false;   // go in without that save (it crashed at this arrival)
bool     homeNoTxBoost             = false;   // browned out while joining: no extra transmit power this time
char     arrivalArea[8]            = "";      // where the board was when it started joining (GPS)
int      arrivalHomeM              = -1;      // ...metres from the home spot, -1 = unknown
uint32_t homeHeardAt               = 0;       // home Wi-Fi last heard while listening (0 = not yet)
constexpr size_t HOME_BSSID_MAX     = 8;
uint8_t  homeBssidList[HOME_BSSID_MAX][6];      // HOME_WIFI_BSSID, parsed once in setup()
uint8_t  homeBssidCount            = 0;
bool     homeBssidFilter           = false;     // a list was given: only those access points count
// Web diagnostics. Wi-Fi events arrive on another task: it only sets these,
// loop() prints them.
volatile uint32_t webEvtFlags      = 0;       // bit 0 phone joined, 1 got IP, 2 left, 3 home link lost
volatile uint8_t  webEvtMac[6]     = {0};
volatile uint32_t webEvtIp         = 0;
volatile uint16_t webEvtReason     = 0;
uint32_t webRequests               = 0;
uint32_t webAuthFails              = 0;

// Alert scheduling
bool     trackingActive            = false;
uint32_t nextHeartbeatAt           = 0;
uint32_t lastAnnounceAt[4]         = {0};
bool     announcedOnce[4]          = {false};
bool     announcedLate[4]          = {false};   // that last one was a held-back beep sounding late

volatile uint8_t currentChannel    = 0;
bool     dwellExtendWanted         = false; // stay longer on this channel once (see noteSighting)
size_t   channelIndex              = 0;
uint8_t  trackChannel              = 0;     // loop() only: channel to revisit between sweep stops (0 = none)
uint32_t trackStops                = 0;     // tracking visits made (telemetry)
uint8_t  focus5gChannel            = 0;     // the same for the 5 GHz board (sent in LINK_CONFIG; 0 = none)

// ============================================================
// CONSOLE: everything printed goes to USB serial AND a ring buffer the web
// page's Console tab reads, so the console works without a computer.
// ============================================================
constexpr size_t CONSOLE_RING_PSRAM = 64 * 1024;   // ~600 lines of history
constexpr size_t CONSOLE_RING_RAM   = 8 * 1024;
char*    consoleRing      = nullptr;
size_t   consoleRingSize  = 0;
uint32_t consoleWritten   = 0;    // total bytes ever written (ring position = this % size)

class ConsoleTee : public Print {
 public:
  size_t write(uint8_t c) override { return write(&c, 1); }
  size_t write(const uint8_t* buf, size_t len) override {
    if (consoleRing) {
      for (size_t i = 0; i < len; ++i) consoleRing[(consoleWritten + i) % consoleRingSize] = static_cast<char>(buf[i]);
      consoleWritten += len;
    }
    Serial.write(buf, len);
    return len;
  }
  void flush() override { Serial.flush(); }
};
ConsoleTee Console;

static void consoleBegin() {
  if (psramFound()) consoleRing = static_cast<char*>(ps_malloc(CONSOLE_RING_PSRAM));
  if (consoleRing) {
    consoleRingSize = CONSOLE_RING_PSRAM;
  } else {
    consoleRing = static_cast<char*>(malloc(CONSOLE_RING_RAM));
    consoleRingSize = consoleRing ? CONSOLE_RING_RAM : 0;
  }
}

// ============================================================
// GPS: NMEA reader (RMC for time / position / speed, GGA for satellites)
// ============================================================
constexpr uint32_t GPS_BAUD          = 9600;
constexpr uint32_t GPS_FIX_FRESH_MS  = 5000;    // a position older than this is not used
constexpr float    GPS_MAX_HDOP      = 8.0f;    // worse = cold-start / parking-deck guess, not used

struct GpsState {
  bool     fix;            // last RMC said "valid"
  double   lat;
  double   lon;
  float    speedMph;
  uint8_t  sats;
  float    hdop;           // from GGA; 0 = field empty
  uint32_t ggaAt;          // millis() of the last GGA
  uint32_t fixAt;          // millis() of the last valid position
  uint32_t sentenceAt;     // millis() of the last good sentence (module alive)
  uint32_t sentences;
  uint32_t badChecksums;
  bool     clockSet;       // system clock set from GPS since boot
};
GpsState gps{};

static inline bool gpsSeen(uint32_t now)      { return gps.sentences && static_cast<int32_t>(now - gps.sentenceAt) < 3000; }
// Ages are signed so a `now` taken just before a sentence arrived reads as 0.
static inline bool gpsHdopOk(uint32_t now) {
  if (!gps.ggaAt || static_cast<int32_t>(now - gps.ggaAt) >= 3000) return true;   // module sends no GGA
  return gps.hdop > 0.0f && gps.hdop < GPS_MAX_HDOP;
}
static inline bool gpsFixFresh(uint32_t now) {
  return gps.fix && gps.fixAt && static_cast<int32_t>(now - gps.fixAt) < static_cast<int32_t>(GPS_FIX_FRESH_MS) &&
         gpsHdopOk(now);
}
// The clock survives the board's own reboots; after a power cut it is
// wrong (1970) until the GPS sets it.
static inline bool clockValid()               { return time(nullptr) > 1735689600; }   // after 2025-01-01

static void isoTime(char* out, size_t cap, time_t t) {
  struct tm tmv;
  gmtime_r(&t, &tmv);
  strftime(out, cap, "%Y-%m-%dT%H:%M:%SZ", &tmv);
}

// " time=... lat=... lon=... mph=..." with whatever is known. agoMs moves
// the time back (e.g. to when an alert started). pos = add the position.
static void gpsTag(char* out, size_t cap, uint32_t now, uint32_t agoMs, bool pos) {
  size_t n = 0;
  out[0] = '\0';
  if (clockValid()) {
    char t[24];
    isoTime(t, sizeof(t), time(nullptr) - static_cast<time_t>(agoMs / 1000UL));
    n += snprintf(out + n, cap - n, " time=%s", t);
  }
  if (!pos || n >= cap) return;
  if (gpsFixFresh(now)) {
    snprintf(out + n, cap - n, " lat=%.5f lon=%.5f mph=%.0f", gps.lat, gps.lon, gps.speedMph);
  } else if (ENABLE_GPS) {
    snprintf(out + n, cap - n, " gps=%s", gpsSeen(now) ? "nofix" : "none");
  }
}

// Where (and how fast) we were for a tracked device. Only called with a fresh fix.
static inline int8_t* timelineOf(const TrackedDevice& d);

// First and last position it was heard from directly (with a fresh fix).
// movedM adds up the road covered while it was heard, in steps of 25 m or
// more so GPS jitter while stopped does not add up. Logged as moved=, to
// tell a roadside router (a few hundred m) from something moving with you.
static inline void noteDeviceTrail(TrackedDevice& d) {
  if (!d.hasTrail) {
    d.hasTrail = true;
    d.fromLat = d.stepLat = gps.lat;
    d.fromLon = d.stepLon = gps.lon;
  }
  d.toLat = gps.lat;
  d.toLon = gps.lon;
  const float dy = (static_cast<float>(gps.lat) - d.stepLat) * 111320.0f;
  const float dx = (static_cast<float>(gps.lon) - d.stepLon) * 111320.0f * cosf(d.stepLat * 0.01745329f);
  const float step = sqrtf(dx * dx + dy * dy);
  if (step >= 25.0f) {
    d.movedM += static_cast<uint32_t>(step);
    d.stepLat = gps.lat;
    d.stepLon = gps.lon;
  }
}

static inline void setDevicePos(TrackedDevice& d) {
  d.hasPos = true;
  d.posLat = gps.lat;
  d.posLon = gps.lon;
  d.posMph = static_cast<uint8_t>(constrain(lroundf(gps.speedMph), 0L, 255L));
}

#if ENABLE_GPS
static int nmeaHex(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  return -1;
}

static double nmeaCoord(const char* v, const char* hemi) {
  const double x = atof(v);
  const int deg = static_cast<int>(x / 100.0);
  double d = deg + (x - deg * 100.0) / 60.0;
  if (hemi[0] == 'S' || hemi[0] == 'W') d = -d;
  return d;
}

// Days from 1970-01-01 to a calendar date (no time zone involved).
static int64_t daysFromCivil(int y, int m, int d) {
  y -= m <= 2;
  const int64_t era = (y >= 0 ? y : y - 399) / 400;
  const int64_t yoe = y - era * 400;
  const int64_t doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + doe - 719468;
}

static void gpsSetClock(const char* hhmmss, const char* ddmmyy) {
  if (strlen(hhmmss) < 6 || strlen(ddmmyy) != 6) return;
  for (int i = 0; i < 6; ++i)
    if (!isdigit(static_cast<unsigned char>(hhmmss[i])) || !isdigit(static_cast<unsigned char>(ddmmyy[i]))) return;
  auto two = [](const char* p) { return (p[0] - '0') * 10 + (p[1] - '0'); };
  const int hh = two(hhmmss), mi = two(hhmmss + 2), ss = two(hhmmss + 4);
  const int dd = two(ddmmyy), mo = two(ddmmyy + 2), yy = two(ddmmyy + 4);
  if (mo < 1 || mo > 12 || dd < 1 || dd > 31 || hh > 23 || mi > 59 || ss > 60 || yy < 25) return;
  const time_t t = static_cast<time_t>(daysFromCivil(2000 + yy, mo, dd) * 86400LL + hh * 3600 + mi * 60 + ss);
  const long long drift = static_cast<long long>(time(nullptr)) - static_cast<long long>(t);
  if (!gps.clockSet || drift > 2 || drift < -2) {
    struct timeval tv = {t, 0};
    settimeofday(&tv, nullptr);
    if (!gps.clockSet) {
      char iso[24];
      isoTime(iso, sizeof(iso), t);
      Console.printf("[GPS] clock set from GPS: %s\n", iso);
    }
    gps.clockSet = true;
  }
}

static void gpsHandleSentence(char* line) {
  // Checksum: XOR of everything between '$' and '*'.
  char* star = strchr(line, '*');
  if (!star || strlen(star) < 3) { ++gps.badChecksums; return; }
  uint8_t sum = 0;
  for (const char* q = line + 1; q < star; ++q) sum ^= static_cast<uint8_t>(*q);
  const int hi = nmeaHex(star[1]), lo = nmeaHex(star[2]);
  if (hi < 0 || lo < 0 || sum != ((hi << 4) | lo)) { ++gps.badChecksums; return; }
  *star = '\0';

  char* f[20];
  size_t nf = 0;
  f[nf++] = line;
  for (char* q = line; *q && nf < 20; ++q) {
    if (*q == ',') { *q = '\0'; f[nf++] = q + 1; }
  }
  if (strlen(f[0]) != 6) return;
  const char* type = f[0] + 3;       // "$GNRMC" -> "RMC", any talker (GP, GN, BD, GL)
  gps.sentenceAt = millis();
  ++gps.sentences;

  if (strcmp(type, "RMC") == 0 && nf >= 10) {
    // "A" alone is not a measured position: with no sky (a garage, a tunnel)
    // many modules keep saying A and carry the last course and speed forward,
    // marked E (estimated) in the mode field NMEA 2.3 added. That guess put
    // marks, the home check and the quiet list's spots where the car was not.
    // E, M (typed in), S (simulator) and N are not used; a module without the
    // field is taken at its word.
    const char mode = (nf >= 13) ? f[12][0] : '\0';
    const bool measured = (mode == '\0' || mode == 'A' || mode == 'D' || mode == 'F' || mode == 'R' || mode == 'P');
    gps.fix = (f[2][0] == 'A') && measured;
    if (gps.fix && f[3][0] && f[5][0]) {
      const double lat = nmeaCoord(f[3], f[4]), lon = nmeaCoord(f[5], f[6]);
      if (lat == 0.0 && lon == 0.0) {      // an empty module's 0,0 with "A": not a place
        gps.fix = false;
      } else {
        gps.lat      = lat;
        gps.lon      = lon;
        gps.speedMph = static_cast<float>(atof(f[7]) * 1.15078);   // knots -> mph
        gps.fixAt    = millis();
      }
      gpsSetClock(f[1], f[9]);             // the time is good either way
    }
  } else if (strcmp(type, "GGA") == 0 && nf >= 9) {
    gps.sats = static_cast<uint8_t>(atoi(f[7]));
    gps.hdop  = static_cast<float>(atof(f[8]));
    gps.ggaAt = millis();
  }
}
#endif  // ENABLE_GPS

// Called every loop() pass: read whatever the GPS has sent.
static void gpsPoll() {
#if ENABLE_GPS
  static char   line[100];
  static size_t len = 0;
  while (Serial1.available() > 0) {
    const char c = static_cast<char>(Serial1.read());
    if (c == '$') len = 0;
    if (c == '\r' || c == '\n') {
      if (len > 6 && line[0] == '$') { line[len] = '\0'; gpsHandleSentence(line); }
      len = 0;
    } else if (len < sizeof(line) - 1) {
      line[len++] = c;
    } else {
      len = 0;                     // overlong: not NMEA, start over
    }
  }
#endif
}

// ============================================================
// INLINE UTILITIES & MAC CLASSIFICATION
// ============================================================

static inline bool timeReached(uint32_t now, uint32_t deadline) {
  return static_cast<int32_t>(now - deadline) >= 0;
}

// Atomic: some counters are bumped from both the Wi-Fi and the Bluetooth
// task, which can run on different cores.
static inline void bump(volatile uint32_t& counter) {
  __atomic_fetch_add(&counter, 1U, __ATOMIC_RELAXED);
}


static inline bool macMatches(const uint8_t a[6], const uint8_t b[6]) {
  return memcmp(a, b, 6) == 0;
}


static inline int16_t rssiToFp8(int8_t rssi) {
  return static_cast<int16_t>(static_cast<int32_t>(rssi) * 256);
}

static inline int8_t fp8ToRssi(int16_t fp8) {
  return static_cast<int8_t>(fp8 / 256);
}

static inline bool serialReady() {
  // On the native USB port this is true only while a monitor is attached,
  // so periodic prints never stall the loop when running from a charger.
  return static_cast<bool>(Serial);
}

// For the [DET] lines: always (they are kept for the web console), except
// while the mark log is being printed, so they cannot land in the middle of it.
static inline bool detLogReady() {
  extern bool dumpInProgress;
  return !dumpInProgress;
}

// Temporarily enables blocking USB CDC writes when executing interactive serial
// commands (like 'l', 's', 'd') so large dumps never drop bytes or splice lines.
static inline void setSerialBlockingMode(bool blocking) {
#if ARDUINO_USB_CDC_ON_BOOT
  // Only block while a computer is actually listening; otherwise a command
  // sent from the web console would stall on a full, unread USB buffer.
  if (blocking) {
    if (serialReady()) Serial.setTxTimeoutMs(200);
  } else {
    Serial.flush();
    Serial.setTxTimeoutMs(0);
  }
#else
  (void)blocking;
#endif
}

static const char* tierName(uint8_t tier) {
  switch (tier) {
    case TIER_HIGH: return "HIGH";
    case TIER_LOW:  return "LOW";
    case TIER_ECHO: return "ECHO";
    default:        return "NONE";
  }
}

// ============================================================
// SIGNATURE DATABASE VALIDATOR & MATCHERS
// ============================================================


static bool validateSignatureDatabases() {
  bool valid = true;
  buildPrefixFirstOctetMap();     // the same code the PC test runs (tools/sig_test.cpp)

  for (size_t i = 0; i < NUM_PREFIX_TARGETS; ++i) {
    const MacPrefixTarget& t = prefixTargets[i];
    const bool validBits = (t.prefixBits == 24 || t.prefixBits == 28 || t.prefixBits == 36);
    if (!validBits) {
      Console.printf("[ERR] Prefix target %u (%s): invalid bit length %u\n",
                    static_cast<unsigned>(i), t.label ? t.label : "<null>", t.prefixBits);
      valid = false;
      continue;
    }

    const uint64_t maxPrefixVal = (1ULL << t.prefixBits) - 1ULL;
    if (t.prefix > maxPrefixVal) {
      Console.printf("[ERR] Prefix target %u (%s): prefix 0x%llX overflows %u bits\n",
                    static_cast<unsigned>(i), t.label ? t.label : "<null>",
                    static_cast<unsigned long long>(t.prefix), t.prefixBits);
      valid = false;
    }

    if (!t.label || !*t.label) {
      Console.printf("[ERR] Prefix target %u: empty label\n", static_cast<unsigned>(i));
      valid = false;
    }

    const uint8_t first = prefixFirstOctet(t);
    if (first & 0x01) {
      Console.printf("[ERR] Prefix target %u (%s): group-address prefix\n",
                    static_cast<unsigned>(i), t.label ? t.label : "<null>");
      valid = false;
    }
  }

  for (size_t i = 0; i < NUM_SSID_TARGETS; ++i) {
    const SSIDTarget& t = ssidTargets[i];
    if (!t.pattern || !*t.pattern || !t.label || !*t.label) {
      valid = false;
    }
  }

  for (size_t i = 0; i < NUM_IGNORED_SSID_TARGETS; ++i) {
    const IgnoredSSIDTarget& t = ignoredSsidTargets[i];
    if (!t.pattern || !*t.pattern) {
      valid = false;
    }
  }

  for (size_t i = 0; i < NUM_WPS_TARGETS; ++i) {
    const WPSTarget& t = wpsTargets[i];
    if (!t.pattern || !*t.pattern || !t.label || !*t.label) {
      valid = false;
    }
  }

  for (size_t i = 0; i < NUM_BLE_NAME_TARGETS; ++i) {
    const BleNameTarget& t = bleNameTargets[i];
    if (!t.pattern || !*t.pattern || !t.label || !*t.label) {
      valid = false;
    }
  }

  return valid;
}






// True for an (upper-cased) factory network name on the quiet list.
static bool matchQuietSSID(const char* ssid) {
  if (!ssid || !*ssid) return false;
  for (size_t i = 0; i < NUM_QUIET_SSID_TARGETS; ++i) {
    const size_t n = strlen(quietSsidTargets[i]);
    if (strncmp(ssid, quietSsidTargets[i], n) != 0) continue;
    const char* tail = ssid + n;
    if (strlen(tail) == 3 && isxdigit(static_cast<unsigned char>(tail[0])) &&
        isxdigit(static_cast<unsigned char>(tail[1])) &&
        isxdigit(static_cast<unsigned char>(tail[2]))) return true;
  }
  return false;
}



// The element parser (parseRawIEsSingle, parseRawIEsFlexible) is in airwatch_ies.h.

// ============================================================
// BUZZER + NON-BLOCKING NOTE SEQUENCER
// ============================================================

static void buzzerOn(uint16_t freqHz) {
#if ENABLE_BUZZER_HARDWARE
  #if BUZZER_IS_PASSIVE
    tone(BUZZER_PIN, freqHz);
  #else
    (void)freqHz;
    digitalWrite(BUZZER_PIN, HIGH);
  #endif
#else
  (void)freqHz;
#endif
}

static void buzzerOff() {
#if ENABLE_BUZZER_HARDWARE
  #if BUZZER_IS_PASSIVE
    noTone(BUZZER_PIN);
  #else
    digitalWrite(BUZZER_PIN, LOW);
  #endif
#endif
}

// Long blocking jobs (saving a mark, log downloads, uploads) keep audioTick()
// from running, so an active buzzer caught mid-note would stay on: stop first.
static void audioStop() {
  buzzerOff();
  audio.active = false;
}

// One start-up tick. Timed here, not by audioTick(): loop()'s first passes are slow
// enough to stretch a tick into a beep.
constexpr uint32_t BOOT_TICK_MS     = 12;
constexpr uint32_t BOOT_TICK_GAP_MS = 500;
static void bootTick() {
  buzzerOn(2600);
  delay(BOOT_TICK_MS);
  buzzerOff();
}

static uint32_t jingleDurationMs(const Note* notes, uint8_t count) {
  uint32_t total = 0;
  for (uint8_t i = 0; i < count; ++i) total += notes[i].onMs + notes[i].gapMs;
  return total;
}

// Starts a jingle unless something more important is already playing.
static bool audioPlay(const Note* notes, uint8_t count, uint8_t priority, uint32_t now) {
  if (!notes || count == 0) return false;
  // Muted: alert jingles and heartbeats stay silent. Boot, mark and mode
  // sounds (AUDIO_PRIO_BOOT) still play, so button presses are confirmed.
  if (audioMuted && priority < AUDIO_PRIO_BOOT) return false;
  if (audio.active && priority < audio.priority) return false;

  if (audio.active && audio.sounding) buzzerOff();

  const uint8_t n = (count > AUDIO_MAX_NOTES) ? AUDIO_MAX_NOTES : count;
  for (uint8_t i = 0; i < n; ++i) audio.notes[i] = notes[i];
  audio.count    = n;
  audio.index    = 0;
  audio.priority = priority;
  audio.active   = true;
  audio.sounding = true;
  audio.phaseEnd = now + audio.notes[0].onMs;
  buzzerOn(audio.notes[0].freqHz);
  return true;
}

// Serviced from loop() only.
static void audioTick(uint32_t now) {
  if (!audio.active || !timeReached(now, audio.phaseEnd)) return;

  if (audio.sounding) {
    buzzerOff();
    audio.sounding = false;
    audio.phaseEnd = now + audio.notes[audio.index].gapMs;
    if (audio.notes[audio.index].gapMs != 0) return;
  }

  ++audio.index;
  if (audio.index >= audio.count) {
    audio.active = false;
    return;
  }

  audio.sounding = true;
  audio.phaseEnd = now + audio.notes[audio.index].onMs;
  buzzerOn(audio.notes[audio.index].freqHz);
}

// ============================================================
// DIAGNOSTIC PRINT HELPERS
// ============================================================

static void formatReasonCodes(uint16_t mask, char* out, size_t cap) {
  if (!out || cap == 0) return;
  out[0] = '\0';
  strlcat(out, "[", cap);
  if (mask & REASON_PREFIX_HIGH)    strlcat(out, "PRF_HI|", cap);
  if (mask & REASON_PREFIX_LOW)     strlcat(out, "PRF_LO|", cap);
  if (mask & REASON_SSID_HIGH)      strlcat(out, "SSID_HI|", cap);
  if (mask & REASON_SSID_LOW)       strlcat(out, "SSID_LO|", cap);
  if (mask & REASON_WPS_HIGH)       strlcat(out, "WPS_HI|", cap);
  if (mask & REASON_WPS_LOW)        strlcat(out, "WPS_LO|", cap);
  if (mask & REASON_DIRECTED_PROBE) strlcat(out, "PROBE|", cap);
  if (mask & REASON_WILDCARD_PROBE) strlcat(out, "WILD_PRB|", cap);
  if (mask & REASON_BLE_ADDR)       strlcat(out, "BLE_ADDR|", cap);
  if (mask & REASON_BLE_COMPANY)    strlcat(out, "BLE_CID|", cap);
  if (mask & REASON_BLE_SERVICE)    strlcat(out, "BLE_SVC|", cap);
  if (mask & REASON_BLE_NAME)       strlcat(out, "BLE_NAME|", cap);
  if (mask & REASON_FLEET_SSID)     strlcat(out, "FLEET_SSID|", cap);
  if (mask & REASON_DRONE)          strlcat(out, "DRONE|", cap);
  if (mask & REASON_ECHO)           strlcat(out, "ECHO|", cap);
  if (mask & REASON_DATA_FRAME)     strlcat(out, "DATA", cap);
  strlcat(out, "]", cap);
}

static void printReasonCodes(uint16_t mask) {
  char text[112];
  formatReasonCodes(mask, text, sizeof(text));
  Console.print(text);
}

// Tier as shown to a person: a capped quiet-list router reads QUIET.
static const char* shownTierName(uint8_t tier, bool quiet) {
  return (quiet && tier == TIER_ECHO) ? "QUIET" : tierName(tier);
}

static void printDeviceLine(const char* tag, const TrackedDevice& d, uint32_t now) {
  Console.printf("%s %02X:%02X:%02X:%02X:%02X:%02X %-5s %-4s ",
                tag, d.mac[0], d.mac[1], d.mac[2], d.mac[3], d.mac[4], d.mac[5],
                d.suppressed ? "IGN" : shownTierName(d.tier, d.quietCap),
                (d.src == SRC_BLE) ? "BLE" : "WIFI");
  if (d.hasRssi) Console.printf("rssi=%d ", fp8ToRssi(d.smoothedRssiFp8));
  else           Console.print(F("rssi=-- "));
  if (d.src == SRC_WIFI) Console.printf("ch=%u ", d.channel);
  Console.printf("age=%lums seen=%u \"%s\" ",
                static_cast<unsigned long>(now - d.lastSeen),
                static_cast<unsigned>(d.sightings),
                d.label ? d.label : "");
  if (d.ssid[0]) Console.printf("ssid=\"%s\" ", d.ssid);
  printReasonCodes(d.reasonMask);
  Console.println();
}

// ============================================================
// CRUISER CLUSTER
// ============================================================
// One MAYBE device alone beeps once (a Cradlepoint is also a utility truck).
// MAYBE devices from two or more different roles in range at once - say an
// in-vehicle router and a Motorola radio, or a Toughbook and a camera - are
// what a patrol car carries, so the MAYBE heartbeat comes back while they
// are around, and their journal lines say cluster=yes. Never POLICE: a
// contractor's truck can carry the same mix; the journal shows how often
// it is really a cruiser.
// CalAmp and Digi have no role on purpose (Digi: buses and rail). CalAmp's trackers are in delivery and service
// fleets of every kind, and one beside a driver's Zebra scanner would count as
// a cruiser. It still beeps once as MAYBE. Give it a role once one is matched
// to a police unit.
// Roles are kinds of equipment, so two of them really are two different things:
// Federal Signal makes lights and sirens (not radios), and radar and plate
// readers are sensors, not cameras.
enum : uint8_t { GEAR_ROUTER = 1, GEAR_RADIO = 2, GEAR_COMPUTER = 4, GEAR_CAMERA = 8, GEAR_LIGHTS = 16,
                 GEAR_SENSOR = 32 };
struct GearRole { const char* text; uint8_t role; };
const GearRole gearRoles[] = {
  {"Cradlepoint", GEAR_ROUTER}, {"Sierra", GEAR_ROUTER}, {"Peplink", GEAR_ROUTER}, {"Pepwave", GEAR_ROUTER},
  {"FirstNet", GEAR_ROUTER}, {"GRTC", GEAR_ROUTER}, {"Patrol", GEAR_ROUTER}, {"Sheriff", GEAR_ROUTER},
  {"State Police", GEAR_ROUTER}, {"VA State", GEAR_ROUTER}, {"Fleet Router", GEAR_ROUTER},
  {"Motorola", GEAR_RADIO}, {"Harris", GEAR_RADIO}, {"L-3", GEAR_RADIO}, {"Cobham", GEAR_RADIO},
  {"E.F. Johnson", GEAR_RADIO}, {"Tait", GEAR_RADIO}, {"BK radio", GEAR_RADIO},
  {"Federal Signal", GEAR_LIGHTS},
  {"Panasonic", GEAR_COMPUTER}, {"Getac", GEAR_COMPUTER}, {"Gamber", GEAR_COMPUTER}, {"Havis", GEAR_COMPUTER},
  {"Zebra", GEAR_COMPUTER}, {"PocketJet", GEAR_COMPUTER},
  {"Axon", GEAR_CAMERA}, {"WatchGuard", GEAR_CAMERA}, {"Coban", GEAR_CAMERA}, {"BodyWorn", GEAR_CAMERA},
  {"Arbitrator", GEAR_CAMERA}, {"PRO-Vision", GEAR_CAMERA}, {"i-PRO", GEAR_CAMERA}, {"Vievu", GEAR_CAMERA},
  {"L3 Mobile-Vision", GEAR_CAMERA},
  {"Stalker", GEAR_SENSOR}, {"Kustom", GEAR_SENSOR}, {"Decatur", GEAR_SENSOR}, {"ALPR", GEAR_SENSOR},
};
static uint8_t gearRole(const char* label) {
  if (!label) return 0;
  for (const GearRole& g : gearRoles)
    if (strstr(label, g.text)) return g.role;
  return 0;
}

// ============================================================
// TARGET TRACKER
// ============================================================

#if ENABLE_MARK_LOG
static void journalAlert(const TrackedDevice& d, uint32_t now, bool ongoing = false, const char* ended = nullptr);
static void journalFlushOngoing();
#endif

static inline int8_t* timelineOf(const TrackedDevice& d) {
  if (!deviceTimeline) return nullptr;
  return deviceTimeline + static_cast<size_t>(&d - deviceCache) * TIMELINE_SECONDS;
}

static inline void timelineNote(const TrackedDevice& d, int8_t rssi, uint32_t now) {
  int8_t* t = timelineOf(d);
  if (!t || rssi >= 0) return;
  const uint32_t i = (now - d.firstSeen) / 1000UL;
  if (i >= TIMELINE_SECONDS) return;
  if (t[i] == 0 || rssi > t[i]) t[i] = rssi;
}

// " tl=-80,-78,,-71 from=lat,lon to=lat,lon" (empty = not heard that second)
static void printTimeline(Print& out, const TrackedDevice& d) {
  if (const int8_t* t = timelineOf(d)) {
    int last = -1;
    for (int i = 0; i < static_cast<int>(TIMELINE_SECONDS); ++i) if (t[i]) last = i;
    if (last >= 0) {
      out.print(" tl=");
      for (int i = 0; i <= last; ++i) {
        if (i) out.print(',');
        if (t[i]) out.print(static_cast<int>(t[i]));
      }
    }
  }
  if (d.hasTrail) out.printf(" from=%.5f,%.5f to=%.5f,%.5f moved=%lu", d.fromLat, d.fromLon, d.toLat, d.toLon,
                             static_cast<unsigned long>(d.movedM));
}

// No repeat MAYBE beeps while stopped: airwatch_hush.h (tested on a PC).
BeepMemory beepMemory{};
uint32_t   hushedBeeps = 0;                     // beeps held back since power-on (telemetry)

static bool stoppedWithFix(uint32_t now) { return gpsFixFresh(now) && gps.speedMph < HOME_STOPPED_MPH; }

// A beep that was held back: has the device come closer, or along with you, so
// that it should sound after all? Asked every HUSH_RECHECK_MS, and only for one
// heard since the last time (not for the seconds it lingers after it has gone),
// and again after the rate limit refused it: when to ask is heldBackAsk()
// (airwatch_track.h), in alertTick.
constexpr uint32_t HUSH_RECHECK_MS = 1000;
static bool hushedBeepDue(const TrackedDevice& d, uint32_t now) {
  if (!d.hushed || d.quietCap) return false;
  uint32_t since = d.firstSeen;                 // when the first of this router's radios came into range
  for (size_t i = 0; i < DEVICE_CACHE_SIZE; ++i) {
    const TrackedDevice& o = deviceCache[i];
    if (!o.valid || o.suppressed || (now - o.lastSeen) >= ENCOUNTER_GAP_MS) continue;
    if (macsAreSiblings(o.mac, d.mac) && static_cast<int32_t>(o.firstSeen - since) < 0) since = o.firstSeen;
  }
  const float lat = static_cast<float>(gps.lat), lon = static_cast<float>(gps.lon);
  BeepRecord first{};                           // where it was first heard this time
  first.lat = d.fromLat;
  first.lon = d.fromLon;
  const bool along = d.hasTrail && !beepWasHere(first, lat, lon);
  return beepRecheck(beepMemory, d.mac, since, gpsFixFresh(now), lat, lon, d.bestRssi, d.tier, along);
}

static void startEncounter(TrackedDevice& d, const uint8_t mac[6], uint32_t now) {
  // the slot's last encounter, before it is cleared: its strongest signal counts as "before"
  // (not of one whose beep was held back: it was never heard, and counting it
  // moved the bar up a little each pass, so a device coming closer in steps
  // smaller than the margin was never heard at all; nor of one that ended still
  // waiting for a louder sound to finish)
  if (d.valid && beepBarAtEnd(d.announcedTier != TIER_NONE, d.hushed, d.soundPending, d.sounded))
    beepEncounterBest(beepMemory, d.mac, d.bestRssi);
#if ENABLE_MARK_LOG
  // The slot is being reused (evicted from a full cache, or after a long
  // stall): an alert in it that never reached the journal goes there now.
  if (d.valid && !d.journaled && !d.suppressed && d.announcedTier != TIER_NONE) {
    d.journaled = true;
    journalAlert(d, now, (now - d.lastSeen) < PRESENCE_TIMEOUT_MS);
  }
#endif
  memset(&d, 0, sizeof(d));
  if (int8_t* t = timelineOf(d)) memset(t, 0, TIMELINE_SECONDS);
  d.valid           = true;
  d.suppressed      = false;
  memcpy(d.mac, mac, 6);
  d.tier            = TIER_NONE;
  d.announcedTier   = TIER_NONE;
  d.sounded         = false;
  d.echoOnly        = true;
  d.hasRssi         = false;
  d.smoothedRssiFp8 = rssiToFp8(-100);
  d.firstSeen       = now;
  d.lastSeen        = now;
  d.lastLogAt       = now - DETECTION_RELOG_MS;
  d.holdUntil       = now;
  d.label           = nullptr;
  d.labelRank       = LABEL_RANK_NONE;
  d.bestRssi        = -127;
}

// Finds the entry for this MAC, or claims one. newEncounter is set when the
// device is new or has been silent for ENCOUNTER_GAP_MS.
static TrackedDevice* resolveDevice(const uint8_t mac[6], uint32_t now, bool& newEncounter) {
  newEncounter = false;

  for (size_t i = 0; i < DEVICE_CACHE_SIZE; ++i) {
    TrackedDevice& d = deviceCache[i];
    if (d.valid && macMatches(d.mac, mac)) {
      // Also a new encounter: a device silenced for riding on a fleet router,
      // when that router has gone (fleetRiderGone, airwatch_sigs.h). It stayed
      // silenced for as long as it was heard itself, with the label and the
      // announced tier from before.
      // And a router silenced only on a guess (a serial-number neighbour of a
      // fleet router, a derived address near one), when no fleet router has
      // stood behind the guess for some minutes: it stayed silenced for as
      // long as it was heard (fleetSilenceOver, airwatch_track.h).
      const bool letGo = fleetSilenceOver(deviceCache, DEVICE_CACHE_SIZE, d, now, ENCOUNTER_GAP_MS,
                                          FLEET_GUESS_HOLD_MS);
      if ((now - d.lastSeen) >= ENCOUNTER_GAP_MS || letGo) {
        startEncounter(d, mac, now);
        newEncounter = true;
      }
      return &d;
    }
  }

  newEncounter = true;

  // A free slot first. Then a stale one (silent for ENCOUNTER_GAP_MS),
  // preferring one past MARK_HISTORY_MS, which nothing reads any more, and
  // otherwise the one silent longest: recent alerts stay for EARLIER lines
  // and the web page.
  size_t stale = DEVICE_CACHE_SIZE;
  uint32_t staleAge = 0;
  for (size_t i = 0; i < DEVICE_CACHE_SIZE; ++i) {
    TrackedDevice& d = deviceCache[i];
    if (!d.valid) {
      startEncounter(d, mac, now);
      return &d;
    }
    const uint32_t age = now - d.lastSeen;
    if (age >= ENCOUNTER_GAP_MS && (stale == DEVICE_CACHE_SIZE || age > staleAge)) {
      stale = i;
      staleAge = age;
    }
  }
  if (stale < DEVICE_CACHE_SIZE) {
    startEncounter(deviceCache[stale], mac, now);
    return &deviceCache[stale];
  }

  // Cache full of live entries: evict suppressed devices first, then lowest
  // tier, then stalest (evictBefore, airwatch_track.h: a POLICE alert goes last).
  size_t victimIndex = 0;
  for (size_t i = 1; i < DEVICE_CACHE_SIZE; ++i) {
    const TrackedDevice& d = deviceCache[i];
    const TrackedDevice& v = deviceCache[victimIndex];
    if (evictBefore(d.tier, d.suppressed, now - d.lastSeen, v.tier, v.suppressed, now - v.lastSeen)) victimIndex = i;
  }

  ++cacheEvictions;
  startEncounter(deviceCache[victimIndex], mac, now);
  return &deviceCache[victimIndex];
}

// Marks a device as a non-police fleet (e.g. Fire/EMS) so its router OUI
// does not trigger or continue LOW/ECHO alerts during this encounter.
// Records what was heard from a silenced device too, so its mark log line
// shows signal, channel, network name and why it was silenced.
// event: the frame that caused it. ssidText: that frame's network name if
// it was the device's own (beacon / probe response), else nullptr.
static bool macsAreSiblings(const uint8_t a[6], const uint8_t b[6]);

// Silences one tracked device as a non-police fleet. If it had already
// alerted, that alert goes into the journal first (marked ended=fleet), so
// the review still shows what beeped and why it stopped.
static void silenceTracked(TrackedDevice& d, const char* reasonLabel, uint32_t now) {
#if ENABLE_MARK_LOG
  if (!d.journaled && d.announcedTier != TIER_NONE) {
    d.journaled = true;
    journalAlert(d, now, (now - d.lastSeen) < PRESENCE_TIMEOUT_MS, "fleet");
  }
#endif
  d.suppressed = true;
  d.tier       = TIER_NONE;
  if (reasonLabel) d.label = reasonLabel;
  ++suppressedDevicesTotal;
  if (detLogReady()) printDeviceLine("[DET] IGN ", d, now);
}

// how: FLEET_TIE_NONE = by its own fleet name; else what ties it to a silenced
// fleet router (fleetTie, airwatch_sigs.h).
static void suppressDevice(const uint8_t mac[6], const char* reasonLabel, const HeaderEvent& event,
                           const char* ssidText, uint16_t reasons, uint32_t now, uint8_t how = FLEET_TIE_NONE) {
  if (!mac || isGroupMac(mac)) return;
  bool newEncounter = false;
  TrackedDevice* d = resolveDevice(mac, now, newEncounter);
  if (!d) return;

  d->lastSeen = now;
  if (d->sightings < 0xFFFF) ++d->sightings;
  d->reasonMask |= reasons;
  if (macMatches(mac, event.addr2)) {          // it transmitted this frame: the signal is its own
    const int16_t rawFp8 = rssiToFp8(event.rssi);
    if (!d->hasRssi) { d->smoothedRssiFp8 = rawFp8; d->hasRssi = true; }
    else d->smoothedRssiFp8 = static_cast<int16_t>(d->smoothedRssiFp8 +
                              (static_cast<int32_t>(rawFp8) - d->smoothedRssiFp8) / 2);
    d->echoOnly       = false;
    d->lastDirectSeen = now;
    d->src            = SRC_WIFI;
    d->channel        = event.channel;
    if (ssidReplaces(d->ssid, ssidText)) {      // (a hidden name does not replace one it gave: airwatch_sigs.h)
      strncpy(d->ssid, ssidText, sizeof(d->ssid) - 1);
      d->ssid[sizeof(d->ssid) - 1] = '\0';
    }
  } else if (!d->hasRssi) {
    d->src     = SRC_WIFI;
    d->channel = event.channel;
  }
  // The fleet's router (it gave the fleet name, was joined under it, or is
  // another radio of such a router), or a rider seen using one? A rider is
  // silenced on the router's word: it silences nothing itself and is let go
  // when the router has gone. Its radios that go quiet with it below are
  // marked the same (fleetMarkSilenced, airwatch_sigs.h).
  fleetMarkSilenced(deviceCache, DEVICE_CACHE_SIZE, *d, (reasons & REASON_FLEET_SSID) != 0, event.addr2, event.addr1,
                    event.addr3, now, ENCOUNTER_GAP_MS, static_cast<uint8_t>(TIER_HIGH));

  // It goes quiet, and its sibling radios already in the cache with it
  // (fleetSilence, airwatch_track.h).
  fleetSilence(deviceCache, DEVICE_CACHE_SIZE, *d, how, now, ENCOUNTER_GAP_MS, static_cast<uint8_t>(TIER_HIGH),
               [&](TrackedDevice& o) { silenceTracked(o, reasonLabel, now); });
}


// Quiet only at its own spot: needs a fresh GPS fix within QUIET_RADIUS_M.
// sitesOnly: only LE sites (the server's "=site" entries).
static bool isQuietMac(const uint8_t mac[6], bool sitesOnly) {
  if (numQuietRouters == 0) return false;
  const uint32_t now = millis();
  if (!gpsFixFresh(now)) return false;
  const float lat = static_cast<float>(gps.lat), lon = static_cast<float>(gps.lon);
  for (size_t i = 0; i < numQuietRouters; ++i) {
    const QuietRouter& q = quietRouters[i];
    if (q.unit || q.spot) continue;           // a known police unit / spot is never a quiet router
    if (sitesOnly && !q.site) continue;
    if (memcmp(q.mac, mac, 6) != 0 && !macsAreSiblings(q.mac, mac)) continue;
    const float dy = (lat - q.lat) * 111320.0f;
    const float dx = (lon - q.lon) * 111320.0f * cosf(q.lat * 0.01745329f);
    if (dx * dx + dy * dy <= QUIET_RADIUS_M * QUIET_RADIUS_M) return true;
  }
  return false;
}

// A quiet-list router (by address; its other radios too) heard with a fresh fix
// well outside its spot: it is not where it was logged, so it is in something
// that moves. Half a radius of margin, so one at the edge does not flip.
constexpr float QUIET_LEFT_FACTOR = 1.5f;
static bool quietMacLeftSpot(const uint8_t mac[6], uint32_t now) {
  if (numQuietRouters == 0 || !gpsFixFresh(now)) return false;
  const float lat = static_cast<float>(gps.lat), lon = static_cast<float>(gps.lon);
  const float far = QUIET_RADIUS_M * QUIET_LEFT_FACTOR;
  bool listed = false;
  for (size_t i = 0; i < numQuietRouters; ++i) {
    const QuietRouter& q = quietRouters[i];
    if (q.unit || q.spot) continue;
    if (memcmp(q.mac, mac, 6) != 0 && !macsAreSiblings(q.mac, mac)) continue;
    const float dy = (lat - q.lat) * 111320.0f;
    const float dx = (lon - q.lon) * 111320.0f * cosf(q.lat * 0.01745329f);
    if (dx * dx + dy * dy <= far * far) return false;      // still at (one of) its spots
    listed = true;
  }
  return listed;
}

// Known police units (the server's "=unit" entries): this exact device, or
// another radio of it, was alerting where the owner saw police and has since
// been heard a mile or more away. POLICE wherever it is heard; no GPS needed.
constexpr char KNOWN_UNIT_LABEL[] = "Known police unit";
static bool isKnownUnit(const uint8_t mac[6]) {
  for (size_t i = 0; i < numQuietRouters; ++i) {
    const QuietRouter& q = quietRouters[i];
    if (q.unit && (memcmp(q.mac, mac, 6) == 0 || macsAreSiblings(q.mac, mac))) return true;
  }
  return false;
}

// loop(): rebuilds the capture callbacks' watch list (see WATCH_MAX). Known
// police units first, then Wi-Fi devices alerting now that no static address
// signature covers (those already pass the filter).
static void watchListTick(uint32_t now) {
  static uint32_t lastAt = 0;
  if (lastAt && !timeReached(now, lastAt + WATCH_REFRESH_MS)) return;
  lastAt = now;
  const uint8_t next = static_cast<uint8_t>((__atomic_load_n(&watchActive, __ATOMIC_ACQUIRE) & 1) ^ 1);
  WatchList& w = watchLists[next];
  uint8_t n = 0;
  for (size_t i = 0; i < numQuietRouters && n < WATCH_MAX; ++i) {
    if (!quietRouters[i].unit) continue;
    memcpy(w.mac[n], quietRouters[i].mac, 6);
    w.unit[n++] = true;
  }
  for (size_t i = 0; i < DEVICE_CACHE_SIZE && n < WATCH_MAX; ++i) {
    const TrackedDevice& d = deviceCache[i];
    if (!d.valid || d.suppressed || d.quietCap || d.src != SRC_WIFI || d.echoOnly || d.tier < TIER_LOW) continue;
    if ((now - d.lastSeen) >= PRESENCE_TIMEOUT_MS || isGroupMac(d.mac)) continue;
    if (matchEligiblePrefixMac(d.mac)) continue;     // its address passes the filter already
    memcpy(w.mac[n], d.mac, 6);
    w.unit[n++] = false;
  }
  w.n = n;
  __atomic_store_n(&watchActive, next, __ATOMIC_RELEASE);
}

// A known police unit by its exact address, or a router's derived address
// (first byte changed, the rest the same or a small step). Not same-maker
// neighbours by serial: for a frame with no signature at all, those would make
// another agency's or a consumer's adjacent card alert as POLICE.
static bool isKnownUnitStrict(const uint8_t mac[6]) {
  for (size_t i = 0; i < numQuietRouters; ++i) {
    const QuietRouter& q = quietRouters[i];
    if (!q.unit) continue;
    if (memcmp(q.mac, mac, 6) == 0) return true;
    if (q.mac[0] != mac[0] && macsAreSiblings(q.mac, mac)) return true;
  }
  return false;
}

// A live, not silenced, alerting Wi-Fi device (for frames let through by the watch list).
static bool isLiveAlerting(const uint8_t mac[6], uint32_t now) {
  for (size_t i = 0; i < DEVICE_CACHE_SIZE; ++i) {
    const TrackedDevice& d = deviceCache[i];
    if (d.valid && memcmp(d.mac, mac, 6) == 0)     // the same rules as watchListTick
      return !d.suppressed && !d.quietCap && d.src == SRC_WIFI && !d.echoOnly && d.tier >= TIER_LOW &&
             (now - d.lastSeen) < PRESENCE_TIMEOUT_MS;
  }
  return false;
}

// "MAC@lat,lon" entries separated by ';' (or new lines), added to the list.
// Returns how many entries could not be read.
static size_t parseQuietRouters(const char* list) {
  size_t bad = 0;
  const char* p = list;
  while (*p) {
    while (*p == ';' || *p == ' ' || *p == '\n' || *p == ',') ++p;
    if (!*p) break;
    unsigned m[6];
    float lat = 0, lon = 0;
    int used = 0;
    if (sscanf(p, "%2x:%2x:%2x:%2x:%2x:%2x@%f,%f%n", &m[0], &m[1], &m[2], &m[3], &m[4], &m[5],
               &lat, &lon, &used) == 8 && used > 0 && lat >= -90 && lat <= 90 && lon >= -180 && lon <= 180 &&
        numQuietRouters < QUIET_ROUTERS_MAX) {
      QuietRouter& q = quietRouters[numQuietRouters];
      for (int k = 0; k < 6; ++k) q.mac[k] = static_cast<uint8_t>(m[k]);
      q.lat = lat;
      q.lon = lon;
      q.site = (strncmp(p + used, "=site", 5) == 0);   // an LE site (see isQuietMac)
      q.unit = (strncmp(p + used, "=unit", 5) == 0);   // a known police unit (see isKnownUnit)
      q.spot = (strncmp(p + used, "=spot", 5) == 0);   // a known police spot (see spotTick)
      ++numQuietRouters;                  // counted only once complete
      p += used;
    } else {
      ++bad;
    }
    while (*p && *p != ';' && *p != '\n') ++p;          // next entry
  }
  return bad;
}

#define QUIET_FILE_PATH "/quiet.txt"
// secrets.h QUIET_ROUTERS + the server's list saved on the board. Filled into
// the table first and then published by setting the count, so the Wi-Fi
// path never sees a half-written entry.
static void loadQuietRouters(bool withFile) {
  numQuietRouters = 0;
  size_t bad = parseQuietRouters(QUIET_ROUTERS);
  size_t fromServer = 0;
#if ENABLE_MARK_LOG
  if (withFile && markLogReady) {
    File f = LittleFS.open(QUIET_FILE_PATH, FILE_READ);
    if (f) {
      const String text = f.readString();
      f.close();
      const size_t before = numQuietRouters;
      bad += parseQuietRouters(text.c_str());
      fromServer = numQuietRouters - before;
    }
  }
#endif
  if (!withFile) return;
  if (numQuietRouters || bad) {
    char extra[64] = "";
    if (bad) snprintf(extra, sizeof(extra), " - some entries could not be read, or more than %u",
                      static_cast<unsigned>(QUIET_ROUTERS_MAX));
    Console.printf("[INIT] Quiet routers: %u (%u from the review page; silent only within %.0f m of their spot, "
                   "with a GPS fix)%s\n", static_cast<unsigned>(numQuietRouters), static_cast<unsigned>(fromServer),
                   QUIET_RADIUS_M, extra);
  }
}

// Is this address (or a sibling radio of it) currently silenced as a
// Fire/EMS/transit fleet?
// The label of a silenced fleet router this address is, or is a radio of (nullptr: none).
// (fleetSilencer, airwatch_track.h.)
static const char* ignoredFleetLabel(const uint8_t mac[6], uint32_t now) {
  const int i = fleetSilencer(deviceCache, DEVICE_CACHE_SIZE, mac, now, ENCOUNTER_GAP_MS, false, nullptr);
  if (i < 0) return nullptr;
  return deviceCache[i].label ? deviceCache[i].label : FLEET_EMERGENCY;
}
static bool isIgnoredFleetMac(const uint8_t mac[6], uint32_t now) { return ignoredFleetLabel(mac, now) != nullptr; }

// A router that was silenced on a guess is tracked again: the devices silenced
// only for using it are let go with it. They stayed silenced for as long as
// the fleet router next to it was heard (fleetLetGoRiders, airwatch_track.h).
// startEncounter closes the silenced entry (what its last encounter leaves
// for the beep memory) and clears it; fleetLetGoRiders then frees the slot,
// so the rider's next frame is a new encounter in resolveDevice, with the
// wait for a fleet name, the count and the NEW log line that go with one.
static void letGoRidersOf(const uint8_t router[6], uint32_t now) {
  fleetLetGoRiders(deviceCache, DEVICE_CACHE_SIZE, router, [&](TrackedDevice& o) {
    uint8_t own[6];
    memcpy(own, o.mac, 6);                    // startEncounter clears the entry it copies the address into
    if (detLogReady()) printDeviceLine("[DET] FLEET LIFTED", o, now);
    startEncounter(o, own, now);
  });
}

// A router silenced on a guess (as a serial-number neighbour of a fleet router,
// or through a frame's other address before it had given a name: fleetLiftable,
// airwatch_track.h) has now given its own network name, and nothing surer ties
// it to the fleet: it is tracked again like any other (and can alert). It used
// to stay silenced for the whole encounter, whatever it said about itself.
static void liftNeighbourSilence(const uint8_t mac[6], uint32_t now) {
  const int i = fleetLiftable(deviceCache, DEVICE_CACHE_SIZE, mac, now, ENCOUNTER_GAP_MS);
  if (i < 0) return;
  TrackedDevice& d = deviceCache[i];
  if (detLogReady()) printDeviceLine("[DET] FLEET LIFTED", d, now);
  fleetLetGo(d);
  d.label     = nullptr;          // the fleet's label goes: the next sighting gives its own
  d.labelRank = LABEL_RANK_NONE;
  letGoRidersOf(mac, now);
}

// Is a sibling radio of this address currently capped as a quiet-list router?
// -1 when no other radio of the same router heard this encounter is quiet;
// else 1 when that one is quiet as an LE site, 0 as a quiet router.
static int quietSiblingKind(const uint8_t mac[6], uint32_t now) {
  for (size_t i = 0; i < DEVICE_CACHE_SIZE; ++i) {
    const TrackedDevice& d = deviceCache[i];
    if (!d.valid || !d.quietCap || d.quietFire) continue;   // (a fire laptop's silence is its own)
    if ((now - d.lastSeen) >= ENCOUNTER_GAP_MS) continue;
    if (macsAreSiblings(d.mac, mac)) return d.quietSite ? 1 : 0;
  }
  return -1;
}

// Caps one device at QUIET. A device that already has HIGH evidence is left alone.
// Its label stays what it matched (journal: quiet=router / quiet=site / quiet=fire).
static void applyQuietCap(TrackedDevice& d, uint32_t now, bool site, bool fire = false) {
  if (d.quietCap || d.suppressed || d.tier >= TIER_HIGH) return;
  d.quietCap  = true;
  d.quietSite = site;
  d.quietFire = fire;
  if (d.tier == TIER_LOW) {
    d.tier = TIER_ECHO;          // already announced as LOW: the heartbeat just stops
    // ... and when the cap is lifted (it came along) its return to MAYBE is a
    // new alert. The announced tier stayed at MAYBE, so one that had beeped
    // before the GPS had a fix came along without a sound.
    if (d.announcedTier > d.tier) d.announcedTier = d.tier;
    if (detLogReady()) printDeviceLine("[DET] QUIET", d, now);
  }
}

// Devices that searched for a fire department's or a police agency's network
// (fireAskNote, airwatch_track.h).
constexpr size_t FIRE_ASKERS = 32;
static FireAsker fireAskers[FIRE_ASKERS] = {};

// A device searched for (or joined) such a network. If it is alerting already
// it goes silent now; one silent for it that turns out to search for a police
// agency's network too alerts again.
static void noteFireAsker(const uint8_t mac[6], bool agency, uint32_t now) {
  fireAskNote(fireAskers, FIRE_ASKERS, mac, agency, now);
  const bool fire = fireAsks(fireAskers, FIRE_ASKERS, mac);
  for (size_t i = 0; i < DEVICE_CACHE_SIZE; ++i) {
    TrackedDevice& d = deviceCache[i];
    if (!d.valid || !macMatches(d.mac, mac)) continue;
    if (fire) applyQuietCap(d, now, false, true);
    else if (d.quietFire) d.quietCap = d.quietFire = false;
    return;
  }
}

// ALERT_SOUND: may this alert be heard? (sound = the tier it would sound as)
static bool alertSoundAllowed(const TrackedDevice& d, uint8_t sound) {
#if ALERT_SOUND >= 2
  (void)sound;
  return d.label && strcmp(d.label, KNOWN_UNIT_LABEL) == 0;
#elif ALERT_SOUND == 1
  (void)d;
  return sound >= TIER_HIGH;
#else
  (void)d; (void)sound;
  return true;
#endif
}

static void announceDevice(TrackedDevice& d, uint32_t now) {
  d.soundPending = false;
  if (d.suppressed) return;
  const uint8_t tier = d.tier;
  if (tier > d.announcedTier) d.hushed = false;   // more serious than what was held back: a new alert
  d.announcedTier = tier;
  if (!d.hasPos && gpsFixFresh(now)) setDevicePos(d);
  if (tier == TIER_NONE || tier > TIER_HIGH) return;
  if (d.quietCap) return;          // quiet-list router: logged and journaled, never heard

  // At a known police spot a MAYBE gets the POLICE sound (only the sound:
  // the journal still says what it matched). Only with a position behind it:
  // the spot is left by position, so with the fix lost there (a parking deck,
  // a tunnel) every MAYBE sounded as POLICE until a fix came back, anywhere.
  const uint8_t sound = (tier == TIER_LOW && atPoliceSpot && gpsFixFresh(now)) ? static_cast<uint8_t>(TIER_HIGH)
                                                                                : tier;
  if (!alertSoundAllowed(d, sound)) {   // ALERT_SOUND: shown and logged, not heard
    d.soundOff = true;
    return;
  }
  d.soundOff = false;
  if (sound < TIER_HIGH && beepHush(beepMemory, d.mac, now, stoppedWithFix(now), static_cast<float>(gps.lat),
                                     static_cast<float>(gps.lon), d.bestRssi, sound)) {   // stopped where it beeped already
    d.hushed = true;
    ++hushedBeeps;
    if (detLogReady()) printDeviceLine("[DET] HUSHED (stopped, beeped here already)", d, now);
    return;
  }
  const bool rateOk = !announcedOnce[sound] ||
                      ((now - lastAnnounceAt[sound]) >= ALERT_RETRIGGER_MS);
  if (!rateOk) {         // the heartbeat still covers it
    // ... but a new alert must not be lost to a held-back one that has just sounded late,
    // and a held-back one that is due now is asked about again (not played
    // unasked: its router's other radio may be the one that has just beeped).
    // It was asked about again only while heard in the last second, so one
    // refused here on the last frame heard from it for a while was lost
    // (refusedBeep, airwatch_track.h).
    const RefusedBeep then = refusedBeep(d.hushed, announcedLate[sound]);
    if (then == REFUSED_RETRY) d.soundPending = true;
    else if (then == REFUSED_ASK_AGAIN) d.hushRetry = true;
    return;
  }

  const Note* jingle = JINGLE_NEW_ECHO;
  uint8_t count      = sizeof(JINGLE_NEW_ECHO) / sizeof(Note);
  uint8_t priority   = AUDIO_PRIO_ECHO;
  if (sound == TIER_HIGH) {
    jingle   = JINGLE_NEW_HIGH;
    count    = sizeof(JINGLE_NEW_HIGH) / sizeof(Note);
    priority = AUDIO_PRIO_HIGH;
  } else if (sound == TIER_LOW) {
    jingle   = JINGLE_NEW_LOW;
    count    = sizeof(JINGLE_NEW_LOW) / sizeof(Note);
    priority = AUDIO_PRIO_LOW;
  }

  if (audioPlay(jingle, count, priority, now)) {
    lastAnnounceAt[sound] = now;
    announcedOnce[sound]  = true;
    announcedLate[sound]  = d.hushed;
    d.hushed              = false;   // it beeped after all (e.g. it rose to POLICE)
    d.sounded             = true;
    beepNote(beepMemory, d.mac, now, gpsFixFresh(now), static_cast<float>(gps.lat), static_cast<float>(gps.lon),
             d.bestRssi, sound);
    // Let the jingle finish before the heartbeat takes over.
    nextHeartbeatAt = now + jingleDurationMs(jingle, count) + 250;
  } else if (!audioMuted) {
    // A louder sound is playing (a POLICE jingle, a mark beep): MAYBE and
    // minor alerts have no heartbeat, so without a retry this one would
    // never be heard. alertTick tries again once that sound is done.
    d.soundPending = true;
  }
}

// Single entry point for every detection, from either radio.
static void noteSighting(const Sighting& s, uint32_t now) {
  bool newEncounter = false;
  TrackedDevice* d = resolveDevice(s.mac, now, newEncounter);
  if (!d) return;

  const uint32_t silentFor = newEncounter ? 0 : (now - d->lastSeen);
  d->lastSeen = now;

  // If this device was suppressed (e.g. broadcasting a Fire/EMS SSID), ignore
  // subsequent LOW/ECHO router OUI matches unless a HIGH police signature appears.
  // Heard again after its alert was journaled (went quiet 8 s, came back
  // within the encounter): journal it again when it ends, so a comeback or a
  // later upgrade to HIGH is not lost. The server keeps the latest line.
  // (In that order: sightingCounts, airwatch_track.h.)
  // A router silenced on a guess that police evidence brings back takes the
  // devices silenced only for using it with it (letGoRidersOf).
  const bool silencedOnGuess = d->suppressed && !fleetTieIsSure(d->tiedBy);
  if (!sightingCounts(d->suppressed, d->journaled, s.tier >= TIER_HIGH)) return;
  d->tiedBy = FLEET_TIE_NONE;
  if (silencedOnGuess) letGoRidersOf(d->mac, now);

  // A POLICE alert that had gone out of range and is back within the encounter
  // plays its new-alert sound again: once, and not on a radar channel, where a
  // gap is no sign that it left (returnSounds, airwatch_track.h).
  if (returnSounds(d->tier >= TIER_HIGH && d->announcedTier >= TIER_HIGH, d->soundedBack,
                   s.src == SRC_WIFI ? s.channel : 0, silentFor, PRESENCE_TIMEOUT_MS)) {
    d->soundPending = true;
    d->soundedBack  = true;
  }

  ++sightingCount;
  if (d->sightings < 0xFFFF) ++d->sightings;
  d->reasonMask |= s.reasons;

  // Quiet list (see quietSsidTargets). A HIGH signature always lifts the cap.
  if (s.tier >= TIER_HIGH) {
    d->quietCap = false;
  } else if (d->quietCap && !s.quiet && !s.fire && quietMacLeftSpot(d->mac, now)) {
    // Quiet at its spot, and still heard well away from it: it came along (a
    // router in a car that pulled out behind you). The cap used to last the
    // whole encounter, however far that went; now it alerts like anywhere else.
    d->quietCap = false;
    if (detLogReady()) printDeviceLine("[DET] QUIET LIFTED", *d, now);
  } else if (!d->quietCap && d->tier < TIER_HIGH) {
    int sib = -1;
    if (s.quiet) {
      applyQuietCap(*d, now, s.site);
      for (size_t i = 0; i < DEVICE_CACHE_SIZE; ++i) {       // its other radios too
        TrackedDevice& o = deviceCache[i];
        if (&o != d && o.valid && macsAreSiblings(o.mac, d->mac) &&
            (now - o.lastSeen) < ENCOUNTER_GAP_MS) applyQuietCap(o, now, s.site);
      }
    } else if (s.fire) {
      applyQuietCap(*d, now, false, true);     // this device alone: a neighbour by serial number may be anyone's
    } else if (newEncounter && (sib = quietSiblingKind(d->mac, now)) >= 0) {
      applyQuietCap(*d, now, sib == 1);
    }
  }

  // Fleet-check grace (see FLEET_CHECK_GRACE_MS). Anything that proves the
  // network name was checked, or any HIGH signature, releases it at once.
  if (s.tier >= TIER_HIGH || s.ssidSeen || s.src == SRC_BLE) {
    d->holdUntil = now;
  } else if (newEncounter) {
    d->holdUntil = now + (s.channel > 14 ? FLEET_CHECK_GRACE_5G_MS : FLEET_CHECK_GRACE_MS);
  }

  if (!s.viaEcho) d->echoOnly = false;

  if (s.hasRssi) {
    const int16_t rawFp8 = rssiToFp8(s.rssi);
    if (!d->hasRssi) {
      d->smoothedRssiFp8 = rawFp8;
      d->hasRssi = true;
    } else {
      // Light smoothing: sightings can be seconds apart on a drive-by.
      const int32_t delta = static_cast<int32_t>(rawFp8) -
                            static_cast<int32_t>(d->smoothedRssiFp8);
      d->smoothedRssiFp8 = static_cast<int16_t>(d->smoothedRssiFp8 + delta / 2);
    }
    d->lastDirectSeen = now;
    d->src            = s.src;
    d->channel        = s.channel;
    // Remember where its signal was strongest (closest to it).
    if (s.rssi > d->bestRssi) {
      d->bestRssi = s.rssi;
      d->bestChannel = s.channel;
      if (gpsFixFresh(now)) setDevicePos(*d);
    } else if (!d->hasPos && gpsFixFresh(now)) {
      setDevicePos(*d);
    }
    timelineNote(*d, s.rssi, now);
    if (gpsFixFresh(now)) noteDeviceTrail(*d);
  } else if (!d->hasRssi) {
    d->src     = s.src;
    d->channel = s.channel;
  }

  if (s.label && (s.labelRank > d->labelRank || d->label == nullptr)) {   // quiet or not: what it matched
    d->label     = s.label;
    d->labelRank = s.labelRank;
    d->role      = gearRole(d->label);
  }
  // A new MAYBE / POLICE transmitter on this channel without its network
  // name yet: stay a little longer so its next beacon (~100 ms) shows the
  // name (which is also what tells Fire / EMS apart).
  if (newEncounter && s.src == SRC_WIFI && !s.viaEcho && s.tier >= TIER_LOW && !d->ssid[0] &&
      !(s.ssid && s.ssid[0]) && (s.heardOn ? s.heardOn : s.channel) == currentChannel)
    dwellExtendWanted = true;
  // (A hidden network's row of dots does not replace a name the device gave
  // earlier: ssidReplaces, airwatch_sigs.h.)
  if (ssidReplaces(d->ssid, s.ssid)) {
    strncpy(d->ssid, s.ssid, sizeof(d->ssid) - 1);
    d->ssid[sizeof(d->ssid) - 1] = '\0';
  }
  if (s.asked && s.asked[0]) strlcpy(d->asked, s.asked, sizeof(d->asked));
  if (s.wps && s.wps[0])     strlcpy(d->wps, s.wps, sizeof(d->wps));

  uint8_t effectiveTier = (d->quietCap && s.tier == TIER_LOW)
      ? static_cast<uint8_t>(TIER_ECHO) : s.tier;
  // Evidence that needs confirming alerts at once as LOW ("maybe") and
  // becomes HIGH on the second sighting, so nothing is delayed.
  if (s.needsSecond && effectiveTier == TIER_HIGH && d->sightings < 2) effectiveTier = TIER_LOW;
  const bool upgraded = (effectiveTier > d->tier);
  if (upgraded) d->tier = effectiveTier;

  if (newEncounter && d->tier <= TIER_HIGH) ++encounterCount[d->tier];

  // The "new target" jingle is played from alertTick() once any grace ends.

  if (detLogReady() &&
      (newEncounter || upgraded || (now - d->lastLogAt) >= DETECTION_RELOG_MS)) {
    d->lastLogAt = now;
    printDeviceLine(newEncounter ? "[DET] NEW " : (upgraded ? "[DET] UP  " : "[DET] SEEN"),
                    *d, now);
  }
}

// True when a should lead over b: tier, then a real RSSI, then stronger RSSI.
// Signal strength for ranking and the heartbeat: the smoothed value, fading
// RSSI_STALE_DB_PER_S once it has not been heard directly for longer than a
// full sweep of the channel plan (so a device on 3 or 9, or a 1 s Bluetooth
// advertiser, does not fade between normal sightings). A cruiser that has gone
// (still "present" for 8 s) must not keep the near-rate heartbeat or the screen
// over one that is getting closer.
constexpr uint32_t RSSI_STALE_MIN_MS    = 4000;
constexpr int32_t  RSSI_STALE_DB_PER_S  = 4;
static int32_t effectiveRssiFp8(const TrackedDevice& d, uint32_t now) {
  const uint32_t sweep = static_cast<uint32_t>(NUM_SCAN_CHANNELS) * channelHopMs;
  const uint32_t grace = sweep > RSSI_STALE_MIN_MS ? sweep : RSSI_STALE_MIN_MS;
  uint32_t age = now - d.lastDirectSeen;
  if (age <= grace) return d.smoothedRssiFp8;
  if (age > grace + 60000UL) age = grace + 60000UL;   // no overflow below
  return static_cast<int32_t>(d.smoothedRssiFp8) -
         static_cast<int32_t>((age - grace) * RSSI_STALE_DB_PER_S * 256 / 1000);
}

static bool deviceOutranks(const TrackedDevice& a, const TrackedDevice& b, uint32_t now) {
  if (a.tier != b.tier) return a.tier > b.tier;
  if (a.hasRssi != b.hasRssi) return a.hasRssi;
  return effectiveRssiFp8(a, now) > effectiveRssiFp8(b, now);
}

// Decides what to show and when to beat. Runs every loop() pass.

static void alertTick(uint32_t now) {
  const TrackedDevice* displayLead = nullptr;
  const TrackedDevice* audioLead   = nullptr;
  bool    audioLeadLingering = false;
  const TrackedDevice* graceTrack  = nullptr;  // a 2.4 GHz target in its fleet-check grace
  const TrackedDevice* graceTrack5 = nullptr;  // ... a 5 GHz one (the 5 GHz board is asked to focus)
  uint8_t freshCount = 0;
  // MAYBE devices in range right now that have a GEAR_* role, for the cruiser
  // cluster. Static: this runs in loop() only, and 448 bytes stay off its stack.
  static uint8_t clusterMacs[DEVICE_CACHE_SIZE][6];
  static uint8_t clusterRoleOf[DEVICE_CACHE_SIZE];
  size_t clusterN = 0;
  static uint32_t lastHushCheck = 0;
  const bool hushCheck = (now - lastHushCheck) >= HUSH_RECHECK_MS;
  if (hushCheck) lastHushCheck = now;

#if ENABLE_MARK_LOG
  // An alert that has ended goes into the journal once. One per pass, and
  // after this pass's new alerts have been announced (below): a flash write
  // must never hold up the beep for something that has just appeared (PR #2).
  TrackedDevice* toJournal = nullptr;
  // One that has not ended: a "still in range" line (ongoing=yes) when the car
  // has just stopped, and now and then while it lasts (airwatch_checkpoint.h).
  // The power goes with the ignition, and an alert in range at that moment
  // (or one that never went quiet) used to leave no line at all. The receiver
  // keeps the latest line per alert, so the finished one replaces it.
  TrackedDevice* toCheckpoint = nullptr;
  static uint32_t stopSince = 0;          // stood still (GPS) since; 0 = moving, or no fix
  if (!stoppedWithFix(now)) stopSince = 0;
  else if (stopSince == 0)  stopSince = now ? now : 1;
#endif
  for (size_t i = 0; i < DEVICE_CACHE_SIZE; ++i) {
    TrackedDevice& d = deviceCache[i];
#if ENABLE_MARK_LOG
    if (d.valid && !d.journaled && !d.suppressed && d.announcedTier != TIER_NONE) {
      if ((now - d.lastSeen) >= PRESENCE_TIMEOUT_MS) {
        // (heard again since its last line and quiet again: not a line every time, but at a
        // stop like the ones still in range: airwatch_checkpoint.h)
        if (!toJournal && comebackLineDue(now, d.firstSeen, d.journalAt, d.tier > d.journalTier, stopSince)) toJournal = &d;
      } else if (!toCheckpoint && checkpointDue(now, d.firstSeen, d.journalCheckAt, stopSince)) {
        toCheckpoint = &d;
      }
    }
#endif
    if (!d.valid || d.suppressed || d.tier == TIER_NONE) continue;
    if (hushCheck && beepBarWhileHeard(d.announcedTier != TIER_NONE, d.hushed, d.soundPending))
      beepEncounterBest(beepMemory, d.mac, d.bestRssi);
    if ((now - d.lastSeen) >= PRESENCE_TIMEOUT_MS) continue;
    if (!timeReached(now, d.holdUntil)) {              // still in fleet-check grace
      // waiting for its beacon name: the most recently heard one gets tracked
      if (!d.quietCap && !d.echoOnly && d.src == SRC_WIFI) {
        const TrackedDevice*& g = (d.channel > 14) ? graceTrack5 : graceTrack;
        if ((d.channel > 14 || (d.channel >= 1 && d.channel <= 11)) && (!g || d.lastSeen > g->lastSeen)) g = &d;
      }
      continue;
    }

    // (hushed stays set until it has really sounded, so a late beep refused here is asked about again)
    bool sound = d.tier > d.announcedTier || d.soundPending;
    if (!sound && heldBackAsk(d.hushed, d.hushRetry, hushCheck, now - d.lastSeen, HUSH_RECHECK_MS))
      sound = hushedBeepDue(d, now);
    d.hushRetry = false;
    if (sound) announceDevice(d, now);
    if (d.quietCap) continue;        // silent: no screen, LED or heartbeat either

    if (freshCount < 255) ++freshCount;
    if (!displayLead || deviceOutranks(d, *displayLead, now)) displayLead = &d;
    if (d.tier == TIER_LOW && !d.echoOnly && d.role) {
      memcpy(clusterMacs[clusterN], d.mac, 6);
      clusterRoleOf[clusterN++] = d.role;
    }

    if (d.tier < HEARTBEAT_MIN_TIER) continue;
    if (!alertSoundAllowed(d, d.tier)) continue;   // ALERT_SOUND: no heartbeat for it either
    const bool lingering = (LINGER_MS != 0) && ((now - d.firstSeen) >= LINGER_MS);
    if (lingering && d.tier < TIER_HIGH) continue;
    if (!audioLead || deviceOutranks(d, *audioLead, now)) {
      audioLead = &d;
      audioLeadLingering = lingering;
    }
  }

#if ENABLE_MARK_LOG
  if (toJournal) {
    toJournal->journaled   = true;
    toJournal->journalAt   = now ? now : 1;
    toJournal->journalTier = toJournal->tier;
    journalAlert(*toJournal, now);
  } else if (toCheckpoint) {              // one flash write a pass, and a finished alert first
    toCheckpoint->journalCheckAt = now ? now : 1;
    journalAlert(*toCheckpoint, now, true);
  }
#endif

  // Cruiser cluster: two or more roles at once bring the MAYBE heartbeat back.
  // Two roles from two things: the radios of one router count once (clusterOfTwo).
  if (clusterOfTwo(clusterMacs, clusterRoleOf, clusterN)) {
    for (size_t i = 0; i < DEVICE_CACHE_SIZE; ++i) {
      TrackedDevice& d = deviceCache[i];
      if (!d.valid || d.suppressed || d.quietCap || d.echoOnly || d.tier != TIER_LOW || !d.role) continue;
      if ((now - d.lastSeen) >= PRESENCE_TIMEOUT_MS || !timeReached(now, d.holdUntil)) continue;
      if (!d.cluster) {                 // logged whatever ALERT_SOUND says: it only changes what is heard
        d.cluster = true;
        Console.printf("[ALERT] cruiser cluster: %s is in range with other police-type gear\n",
                       d.label ? d.label : "?");
      }
      if (!alertSoundAllowed(d, d.tier)) continue;      // ALERT_SOUND: a cluster is still MAYBE
      if (!audioLead) {                 // a POLICE heartbeat, if any, stays in charge
        audioLead = &d;
        audioLeadLingering = (LINGER_MS != 0) && ((now - d.firstSeen) >= LINGER_MS);
      } else if (audioLead->tier == TIER_LOW && deviceOutranks(d, *audioLead, now)) {
        audioLead = &d;
        audioLeadLingering = (LINGER_MS != 0) && ((now - d.firstSeen) >= LINGER_MS);
      }
    }
  }

  // Tracking (see TRACK_DWELL_MS): a target waiting for its name first, else
  // the alert lead; each device for at most TRACK_MAX_MS, and not once it has
  // been silent for TRACK_QUIET_MS (airwatch_lead.h). 2.4 GHz targets are
  // revisited by this board, 5 GHz ones by the 5 GHz board (LINK_CONFIG focus5g).
  // The budget is per device and encounter (trackStart), so two devices taking
  // turns as the lead cannot keep tracking on for ever.
  {
    auto trackOf = [&](const TrackedDevice* t, bool fiveG) -> uint8_t {
      if (!t && displayLead && displayLead->src == SRC_WIFI && !displayLead->echoOnly &&
          (fiveG ? displayLead->channel > 14 : (displayLead->channel >= 1 && displayLead->channel <= 11)))
        t = displayLead;
      if (!t) return 0;
      TrackedDevice& td = deviceCache[t - deviceCache];
      const uint8_t ch = td.bestChannel ? td.bestChannel : td.channel;
      if (fiveG ? ch <= 14 : (ch < 1 || ch > 11)) return 0;   // nothing to revisit: the budget does not start
      if (td.trackStart == 0) td.trackStart = now ? now : 1;
      return trackWanted(now, td.trackStart, td.lastSeen) ? ch : 0;   // within its budget, and still heard
    };
    trackChannel   = trackOf(graceTrack, false);
    focus5gChannel = trackOf(graceTrack5, true);
  }

  if (!displayLead) {
    alertView.active = false;
    alertView.count  = 0;
    trackingActive = false;   // going quiet is silent: beeps only mean a target
    return;
  }

  trackingActive      = true;
  alertView.active    = true;
  alertView.tier      = displayLead->tier;
  alertView.echoOnly  = displayLead->echoOnly;
  alertView.hasRssi   = displayLead->hasRssi;
  alertView.rssi      = fp8ToRssi(displayLead->smoothedRssiFp8);
  alertView.channel   = displayLead->channel;
  alertView.src       = displayLead->src;
  alertView.count     = freshCount;
  alertView.quiet     = displayLead->quietCap;
  // Moving with us: a MAYBE heard while we drove PACING_MIN_M or more, for
  // PACING_MIN_MS, and we are moving. 93% of MAYBE alerts on the owner's drives
  // never got 400 m (a roadside router); the rest were vehicles. Screen only:
  // the tier and the sound stay what they are.
  alertView.moving    = displayLead->tier == TIER_LOW && !displayLead->quietCap && !displayLead->suppressed &&
                        displayLead->movedM >= PACING_MIN_M && (now - displayLead->firstSeen) >= PACING_MIN_MS &&
                        gpsFixFresh(now) && gps.speedMph >= PACING_MIN_MPH;
  strncpy(alertView.label, displayLead->label ? displayLead->label : "",
          sizeof(alertView.label) - 1);
  alertView.label[sizeof(alertView.label) - 1] = '\0';

  lastAlert      = alertView;
  lastAlertValid = true;
  lastAlertAt    = now;

  if (!audioLead || !timeReached(now, nextHeartbeatAt)) return;

  uint32_t period = HEARTBEAT_PERIOD_FAR_MS;
  if (audioLead->hasRssi) {
    const int rssi = constrain(static_cast<int>(effectiveRssiFp8(*audioLead, now) / 256),
                               HEARTBEAT_RSSI_FAR_DBM, HEARTBEAT_RSSI_NEAR_DBM);
    period = static_cast<uint32_t>(map(rssi, HEARTBEAT_RSSI_FAR_DBM, HEARTBEAT_RSSI_NEAR_DBM,
                                       HEARTBEAT_PERIOD_FAR_MS, HEARTBEAT_PERIOD_NEAR_MS));
  }
  if (audioLeadLingering && period < LINGER_REMINDER_MS) period = LINGER_REMINDER_MS;

  if (!audio.active) {
    const bool high = (audioLead->tier == TIER_HIGH);
    if (audioPlay(high ? JINGLE_BEAT_HIGH : JINGLE_BEAT_LOW,
                  high ? sizeof(JINGLE_BEAT_HIGH) / sizeof(Note)
                       : sizeof(JINGLE_BEAT_LOW) / sizeof(Note),
                  AUDIO_PRIO_BEAT, now))
      deviceCache[audioLead - deviceCache].sounded = true;
    ++heartbeatCount;
  }
  nextHeartbeatAt = now + period;
}

// ============================================================
// MARK LOG: remember everything heard recently, save it on a button press
// ============================================================

static void sanitizeText(char* dst, size_t cap, const uint8_t* src, size_t len) {
  const size_t n = (len < cap - 1) ? len : cap - 1;
  for (size_t i = 0; i < n; ++i) {
    const uint8_t c = src[i];
    dst[i] = (c >= 0x20 && c < 0x7F && c != '"') ? static_cast<char>(c) : '.';
  }
  dst[n] = '\0';
}

// True if this address has not been reported within OBS_THROTTLE_MS.
// salt separates kinds of frame from one address, so a router's beacons
// (which carry its name and vendor details) are not starved by its data.
static bool throttlePass(ObsThrottle& t, const uint8_t mac[6], uint32_t now, uint32_t salt, uint32_t windowMs);
static bool obsThrottlePass(ObsThrottle& t, const uint8_t mac[6], uint32_t now, uint32_t salt = 0) {
  return throttlePass(t, mac, now, salt, OBS_THROTTLE_MS);
}

// One pass per key (address + salt) per windowMs. A slot shared by two keys
// lets both through: it never holds back an address it has not seen.
static bool throttlePass(ObsThrottle& t, const uint8_t mac[6], uint32_t now, uint32_t salt, uint32_t windowMs) {
  uint32_t key = (static_cast<uint32_t>(mac[2]) << 24) | (static_cast<uint32_t>(mac[3]) << 16) |
                 (static_cast<uint32_t>(mac[4]) << 8)  |  static_cast<uint32_t>(mac[5]);
  key ^= ((static_cast<uint32_t>(mac[0]) << 8) | mac[1]) * 2654435761UL;
  key ^= salt;
  if (key == 0) key = 1;
  uint32_t* const keys = t.key ? t.key : t.smallKey;
  uint32_t* const ats  = t.key ? t.at  : t.smallAt;
  const size_t slot = (key ^ (key >> 7) ^ (key >> 15)) % (t.slots ? t.slots : OBS_THROTTLE_SLOTS);
  if (keys[slot] == key && (now - ats[slot]) < windowMs) return false;
  keys[slot] = key;
  ats[slot]  = now;
  return true;
}

// Capture callbacks: is this exact address a known police unit on the watch list?
// (Bluetooth: a neighbouring address is another device, so no siblings.)
static bool watchListHasUnit(const uint8_t mac[6]) {
  const WatchList& w = watchLists[__atomic_load_n(&watchActive, __ATOMIC_ACQUIRE) & 1];
  const uint8_t n = w.n < WATCH_MAX ? w.n : WATCH_MAX;
  for (uint8_t i = 0; i < n; ++i)
    if (w.unit[i] && memcmp(w.mac[i], mac, 6) == 0) return true;
  return false;
}

// Capture callbacks: is this transmitter on the watch list?
static bool watchListHas(const uint8_t mac[6]) {
  const WatchList& w = watchLists[__atomic_load_n(&watchActive, __ATOMIC_ACQUIRE) & 1];
  const uint8_t n = w.n < WATCH_MAX ? w.n : WATCH_MAX;
  for (uint8_t i = 0; i < n; ++i) {
    const uint8_t* m = w.mac[i];
    if (m[1] != mac[1] || m[2] != mac[2]) continue;   // quick reject (siblings share these too)
    if (memcmp(m, mac, 6) == 0) return true;
    if (w.unit[i] && macsAreSiblings(m, mac)) return true;
  }
  return false;
}

// A short hash of an address, to key the coalescing.
static inline uint32_t macSalt(const uint8_t mac[6]) {
  return ((static_cast<uint32_t>(mac[3]) << 16) | (static_cast<uint32_t>(mac[4]) << 8) | mac[5]) * 0x9E3779B1UL ^ mac[0];
}

// Coalescing key salt for a frame: its receiver AND the addresses behind the
// AP (addr3, WDS addr4), so a police laptop that shows up only as the sender
// or destination behind a busy router never shares a slot with its other traffic.
static inline uint32_t frameSalt(const HeaderEvent& h) {
  const uint32_t s3 = macSalt(h.addr3);
  uint32_t salt = macSalt(h.addr1) ^ ((s3 << 13) | (s3 >> 19));
  if (h.hasAddr4) salt ^= macSalt(h.addr4) * 0x85EBCA6BUL;
  return salt;
}

// Wi-Fi task: note the transmitter of any frame, matched or not.
// Appends printable text to the WPS summary in o.detail, "/"-separated.
static void obsAppendWpsText(Observation& o, const uint8_t* src, size_t len, size_t maxChars) {
  char* dst = reinterpret_cast<char*>(o.detail);
  size_t used = strlen(dst);
  if (len == 0 || used + 2 >= OBS_DETAIL_LEN) return;
  if (used > 0) dst[used++] = '/';
  size_t room = OBS_DETAIL_LEN - 1 - used;
  if (room > maxChars) room = maxChars;
  const size_t n = (len < room) ? len : room;
  for (size_t i = 0; i < n; ++i) {
    const uint8_t c = src[i];
    dst[used + i] = (c >= 0x20 && c < 0x7F && c != '"' && c != '/') ? static_cast<char>(c) : '.';
  }
  dst[used + n] = '\0';
}

// Wi-Fi task: pulls the identifying details out of a beacon / probe frame's
// information elements for the mark log - the vendor codes it carries and
// what its WPS block says the device is.
// Layout fingerprint (fp=): which information elements a frame carries, in
// order, plus its supported rates and HT capability bits. Same make, model
// and settings = same value, whatever the network is called; the Signature
// finder counts it like any other detail. Logged only - nothing alerts on it.
// The TIM (sent in beacons, not probe answers) and the SSID's text are left
// out so a device's beacons and probe answers agree.
static inline void fpMix(uint32_t& h, uint8_t b) { h = (h ^ b) * 16777619UL; }

// True if the elements in ies[0..len) end exactly at len (no element runs over).
static bool ieWalkExact(const uint8_t* ies, size_t len) {
  size_t offset = 0;
  while (offset + 2 <= len) {
    const size_t next = offset + 2 + ies[offset + 1];
    if (next > len) return false;
    offset = next;
  }
  return offset == len;
}

static void obsExtractIeDetail(Observation& o, const uint8_t* ies, size_t len, bool mayTrimFcs) {
  // The capture ends with the frame's 4-byte checksum (FCS; ESP-IDF counts it
  // in sig_len). Since core 3.3.13 those bytes often start 00 00, which read as
  // one more, empty network-name element: every such beacon was flagged
  // hidden=yes and its fp= changed (drive 191). Leave them out whenever the
  // elements end exactly before them.
  // Only when the capture is the whole frame: cut short, it has no FCS at its end.
  if (mayTrimFcs && len >= 4 && ieWalkExact(ies, len - 4)) len -= 4;
  size_t offset = 0;
  uint32_t fp = 2166136261UL;
  bool fpAny = false;
  bool dsSeen = false;          // a DS element (tag 3): 2.4 GHz access points send it, most 5 GHz ones do not
  const uint8_t* p2pName = nullptr;   // a Wi-Fi Direct device name (airwatch_p2p.h), if any
  size_t p2pNameLen = 0;
  while (offset + 2 <= len) {
    const uint8_t tagId  = ies[offset];
    const uint8_t tagLen = ies[offset + 1];
    if (offset + 2 + tagLen > len) break;
    const uint8_t* p = ies + offset + 2;

    if (tagId == 3 && tagLen >= 1) { o.apChannel = p[0]; dsSeen = true; }   // the channel it says it is on
    // 5 GHz: the primary channel of its HT Operation element (tag 61) instead
    // (it comes after tag 3 when both are there: the DS element wins)
    else if (tagId == 61 && tagLen >= 1 && !dsSeen && p[0]) o.apChannel = p[0];
    // The network name is always the first element; only it says "hidden".
    if (tagId == 0 && offset == 0 && (o.kind & (OBS_BEACON | OBS_PROBE_RESP))) {
      bool allZero = true;
      for (uint8_t k = 0; k < tagLen && allZero; ++k) allZero = (p[k] == 0);
      if (allZero) o.hidden = true;                   // empty or all-zero name: hidden network
    }
    if (tagId != 5) {                                  // not the TIM
      fpMix(fp, tagId);
      fpAny = true;
      if (tagId == 1 || tagId == 50) {                 // supported / extended rates
        for (uint8_t i = 0; i < tagLen; ++i) fpMix(fp, p[i] & 0x7F);
      } else if (tagId == 45 && tagLen >= 2) {         // HT capability bits
        fpMix(fp, p[0]); fpMix(fp, p[1]);
      } else if (tagId == 221 && tagLen >= 4) {        // vendor element: whose, and which type
        fpMix(fp, p[0]); fpMix(fp, p[1]); fpMix(fp, p[2]); fpMix(fp, p[3]);
      } else if (tagId == 191 && tagLen >= 4) {        // VHT (802.11ac) capability bits
        fpMix(fp, p[0]); fpMix(fp, p[1]); fpMix(fp, p[2]); fpMix(fp, p[3]);
      } else if (tagId == 255 && tagLen >= 1) {        // an extension element: which one
        fpMix(fp, p[0]);
        if (p[0] == 35 && tagLen >= 7)                 // HE (802.11ax) capabilities: its 6 MAC capability bytes
          for (uint8_t i = 1; i <= 6; ++i) fpMix(fp, p[i]);
      }
    }

    if (tagId == 221 && tagLen >= 3) {
      const bool microsoft = (p[0] == 0x00 && p[1] == 0x50 && p[2] == 0xF2);
      if (!p2pNameLen) p2pDeviceName(p, tagLen, p2pName, p2pNameLen);   // Wi-Fi Direct: logged below
      if (!microsoft) {                       // 00:50:F2 (WPA/WMM/WPS) is on nearly everything
        bool known = false;
        for (uint8_t i = 0; i < o.ouiCount; ++i) {
          if (memcmp(&o.ouis[i * 3], p, 3) == 0) { known = true; break; }
        }
        if (!known && o.ouiCount < OBS_MAX_VENDOR_OUIS) {
          memcpy(&o.ouis[o.ouiCount * 3], p, 3);
          ++o.ouiCount;
        }
      } else if (tagLen >= 4 && p[3] == 0x04 && o.detail[0] == 0) {   // WPS
        const uint8_t* mfr = nullptr;  size_t mfrLen = 0;
        const uint8_t* model = nullptr; size_t modelLen = 0;
        const uint8_t* num = nullptr;  size_t numLen = 0;
        const uint8_t* name = nullptr; size_t nameLen = 0;
        size_t sub = 4;
        while (sub + 4 <= tagLen) {
          const uint16_t attrType = static_cast<uint16_t>((p[sub] << 8) | p[sub + 1]);
          const uint16_t attrLen  = static_cast<uint16_t>((p[sub + 2] << 8) | p[sub + 3]);
          if (sub + 4 + attrLen > tagLen) break;
          const uint8_t* v = p + sub + 4;
          if (attrType == 0x1021)      { mfr = v;   mfrLen = attrLen; }
          else if (attrType == 0x1023) { model = v; modelLen = attrLen; }
          else if (attrType == 0x1024) { num = v;   numLen = attrLen; }
          else if (attrType == 0x1011) { name = v;  nameLen = attrLen; }
          sub += 4 + attrLen;
        }
        obsAppendWpsText(o, mfr, mfrLen, 16);       // maker / model / number / device name
        obsAppendWpsText(o, model, modelLen, 16);
        obsAppendWpsText(o, num, numLen, 12);
        obsAppendWpsText(o, name, nameLen, OBS_DETAIL_LEN);
      }
    }
    offset += 2 + static_cast<size_t>(tagLen);
  }
  // A Wi-Fi Direct name, when there were no WPS details: in the same field, marked
  // "P2P:" (the finder counts it as a WPS device; the board matches it as one).
  if (p2pNameLen && o.detail[0] == 0) {
    static const uint8_t tag[] = {'P', '2', 'P', ':'};
    char* dst = reinterpret_cast<char*>(o.detail);
    memcpy(dst, tag, sizeof(tag));
    dst[sizeof(tag)] = '\0';
    size_t used = sizeof(tag);
    const size_t n = std::min(p2pNameLen, static_cast<size_t>(OBS_DETAIL_LEN - 1 - used));
    for (size_t i = 0; i < n; ++i) {
      const uint8_t c = p2pName[i];
      dst[used + i] = (c >= 0x20 && c < 0x7F && c != '"' && c != '/') ? static_cast<char>(c) : '.';
    }
    dst[used + n] = '\0';
  }
  if (fpAny) o.fp = fp ? fp : 1;
  // mayTrimFcs = the capture is the whole frame (and len is without its FCS now)
  if (o.kind & (OBS_BEACON | OBS_PROBE_RESP)) o.net = netCfgParse(ies, len, mayTrimFcs);
}

static void observeWifiFrame(const HeaderEvent& h, const uint8_t* ssid, size_t ssidLen,
                             const uint8_t* ies = nullptr, size_t iesLen = 0,
                             ObsThrottle* throttle = nullptr, bool iesWhole = true) {
#if ENABLE_MARK_LOG
  if (isGroupMac(h.addr2)) return;
  // Salt: beacons separately from data, and each different searched-for or
  // joined name separately, so a burst of probes for several networks is not
  // cut to one, and a join right after a (wildcard) probe is not cut either.
  const bool joinReq = h.frameType == WIFI_PKT_MGMT && (h.subtype == 0x00 || h.subtype == 0x02);
  uint32_t salt = ies ? 0x9E3779B9UL : 0;
  if (joinReq) salt ^= 0x85EBCA6BUL;
  // A probe response apart from beacons: a router hiding its name in its beacons
  // gives it in its probe responses, which a beacon a moment before cut out.
  if (h.frameType == WIFI_PKT_MGMT && h.subtype == 0x05) salt ^= 0xC2B2AE35UL;
  if ((h.subtype == 0x04 || joinReq) && ssid && ssidLen) {
    for (size_t i = 0; i < ssidLen; ++i) salt = (salt ^ ssid[i]) * 16777619UL;
  }
  if (!obsThrottlePass(throttle ? *throttle : wifiObsThrottle, h.addr2, millis(), salt)) return;

  Observation o{};
  memcpy(o.mac, h.addr2, 6);
  if (h.frameType == WIFI_PKT_DATA)   o.kind = OBS_DATA;
  else if (h.subtype == 0x08)         o.kind = OBS_BEACON;
  else if (h.subtype == 0x04)         o.kind = OBS_PROBE_REQ;
  else if (h.subtype == 0x05)         o.kind = OBS_PROBE_RESP;
  else                                o.kind = OBS_MGMT_OTHER;
  o.rssi    = h.rssi;
  o.channel = h.channel;
  if (ssid && ssidLen > 0) sanitizeText(o.text, sizeof(o.text), ssid, ssidLen);
  o.joined = joinReq && o.text[0];
  if (ies && iesLen > 0) obsExtractIeDetail(o, ies, iesLen, iesWhole);

  // Who it was talking to: the receiver if that is one device, otherwise the
  // network (BSSID) the frame belongs to.
  if (!isGroupMac(h.addr1) && !macMatches(h.addr1, h.addr2)) {
    memcpy(o.peer, h.addr1, 6); o.hasPeer = true;
  } else if (!isGroupMac(h.addr3) && !macMatches(h.addr3, h.addr2)) {
    memcpy(o.peer, h.addr3, 6); o.hasPeer = true;
  }

  if (xQueueSend(obsQueue, &o, 0) != pdTRUE) bump(obsDrops);
#else
  (void)h; (void)ssid; (void)ssidLen; (void)ies; (void)iesLen; (void)throttle; (void)iesWhole;
#endif
}

// The full record (SEEN LOG, below): how a stay's line came to be written.
enum : uint8_t {
  SEEN_ENDED   = 0,   // not heard for MARK_WINDOW_MS: the stay is over
  SEEN_CUT     = 1,   // pushed out of a crowded table while still in range
  SEEN_ONGOING = 2,   // a long stay, still in range: a progress line (a later one replaces it)
  SEEN_LAST    = 3,   // still in range when the record was closed (home, road access, a reboot)
};
#if ENABLE_MARK_LOG
static void seenRecord(size_t slot, uint32_t now, uint8_t why);
static void seenFlushAll(uint32_t now, const char* why);
#endif

// loop(): fold one observation into the table of recently heard transmitters.
static void recentNote(const Observation& o, uint32_t now) {
  const bool ble = (o.kind & OBS_RADIO_BLE) != 0;
  // A device that uses one address on both radios gets one entry per radio.
  uint32_t key = (static_cast<uint32_t>(o.mac[2]) << 24) | (static_cast<uint32_t>(o.mac[3]) << 16) |
                 (static_cast<uint32_t>(o.mac[4]) << 8)  |  static_cast<uint32_t>(o.mac[5]);
  key ^= ((static_cast<uint32_t>(o.mac[0]) << 8) | o.mac[1]) * 2654435761UL;
  key = (key << 1) | (ble ? 1U : 0U);
  if (key == 0) key = 2;

  // 16-way sets: an address can only sit in the 16 slots of its set, so each
  // report checks 16 entries, not the whole table (4096 with PSRAM); a new
  // address takes the free or stalest of its 16.
  const size_t base = static_cast<size_t>(((key * 2654435761UL) >> 8) % (recentCap / RECENT_WAYS)) * RECENT_WAYS;
  size_t found = recentCap;
  size_t spare = base;
  uint32_t spareAge = 0;
  bool haveSpare = false;

  for (size_t i = base; i < base + RECENT_WAYS; ++i) {
    const RecentIndex& x = recentIndex[i];
    if (x.key == key && macMatches(recentTable[i].mac, o.mac)) { found = i; break; }
    const uint32_t age = x.key ? (now - x.lastSeen) : 0xFFFFFFFFUL;
    if (!haveSpare || age > spareAge) { spare = i; spareAge = age; haveSpare = true; }
  }

  const bool isNew = (found == recentCap);
  const size_t slot = isNew ? spare : found;   // new transmitter: the free or stalest slot
  // A new one pushing out a device still inside the mark window: the table is
  // too crowded for this place (recent_evicted= in the marks).
  const bool pushedOut = isNew && recentIndex[slot].key && (now - recentIndex[slot].lastSeen) < MARK_WINDOW_MS;
  if (pushedOut) ++recentEvictions;
  RecentEntry* e = &recentTable[slot];
  RecentIndex& x = recentIndex[slot];
  if (isNew || (now - x.lastSeen) >= MARK_WINDOW_MS) {   // new, or stale: start over
    // the stay this slot held ends here: into the full record first
#if ENABLE_MARK_LOG
    if (x.key && e->valid && !e->seenDone && !maintActive) seenRecord(slot, now, pushedOut ? SEEN_CUT : SEEN_ENDED);
#endif
    memset(e, 0, sizeof(*e));
    if (recentProbes) memset(recentProbes[slot], 0, sizeof(ProbeNames));
    e->valid     = true;
    memcpy(e->mac, o.mac, 6);
    e->bestRssi  = o.rssi;
    e->firstSeen = now;
    e->bestAt    = now;
    x.key        = key;
    if (gpsFixFresh(now)) {
      e->fromLat = e->bestLat = static_cast<float>(gps.lat);
      e->fromLon = e->bestLon = static_cast<float>(gps.lon);
      e->bestMph = static_cast<uint8_t>(std::min(255.0f, gps.speedMph + 0.5f));
      e->hasFrom = e->hasBestPos = true;
    }
  }

  e->lastSeen = now;
  x.lastSeen  = now;
  e->kinds   |= o.kind;
  if (o.rssi > e->bestRssi) {
    e->bestRssi = o.rssi;
    e->bestAt   = now;
    if (gpsFixFresh(now)) {
      e->bestLat = static_cast<float>(gps.lat);
      e->bestLon = static_cast<float>(gps.lon);
      e->bestMph = static_cast<uint8_t>(std::min(255.0f, gps.speedMph + 0.5f));
      e->hasBestPos = true;
    }
  }
  x.bestRssi  = e->bestRssi;
  if (o.channel) e->channel = o.channel;
  // Count each clock second once, however many reports arrive in it. The
  // per-task throttle is only best-effort (hash slots collide when ~100
  // devices are in range), so the real limit is enforced here.
  const uint32_t sec = now / 1000UL;
  if (e->reports == 0 || sec != e->lastCountedSec) {
    if (e->reports < 0xFFFF) ++e->reports;
    e->lastCountedSec = sec;
  }
  if (o.kind & OBS_HAS_CID) e->bleCompany = o.bleCompany;
  if (o.bleService) e->bleService = o.bleService;
  if (o.text[0]) { strncpy(e->text, o.text, sizeof(e->text) - 1); e->text[sizeof(e->text) - 1] = '\0'; }
  // Every different network name it searches for (a cruiser laptop or radio
  // looking for its agency's networks is one of the best clues there is).
  // Networks it asked to join (association requests) go in the same list,
  // flagged, and are written as joined="..." (its home / agency network).
  if (recentProbes && ((o.kind & OBS_PROBE_REQ) || o.joined) && o.text[0]) {
    uint8_t at = 0xFF;
    for (uint8_t i = 0; i < e->probeCount && at == 0xFF; ++i) if (strcmp(recentProbes[slot][i], o.text) == 0) at = i;
    if (at == 0xFF && e->probeCount < RECENT_PROBES) {
      at = e->probeCount++;
      strncpy(recentProbes[slot][at], o.text, OBS_TEXT_LEN);
      recentProbes[slot][at][OBS_TEXT_LEN] = '\0';
    }
    if (at != 0xFF) {
      if (o.joined) e->joinedMask |= static_cast<uint8_t>(1U << at);
      else          e->probedMask |= static_cast<uint8_t>(1U << at);
    }
  }
  if (o.hasPeer) { memcpy(e->peer, o.peer, 6); e->hasPeer = true; }
  if (o.ouiCount) { memcpy(e->ouis, o.ouis, sizeof(e->ouis)); e->ouiCount = o.ouiCount; }
  if (o.fp) e->fp = o.fp;
  if (o.net.width)    e->net.width    = o.net.width;
  if (o.net.security) e->net.security = o.net.security;
  if (o.phone) e->phone = true;   // sticky for this stay: one phone-type advert is enough
  if (o.hidden) e->hidden = true;
  if (o.apChannel) e->apChannel = o.apChannel;
  if (o.kind & (OBS_BLE | OBS_BLE_PUBLIC)) {
    // keep the fullest advert seen (a device may alternate short and long ones)
    if (o.detailLen >= e->detailLen && o.detailLen > 0) {
      memcpy(e->detail, o.detail, o.detailLen); e->detailLen = o.detailLen;
    }
  } else if (o.detail[0]) {
    const size_t n = strnlen(reinterpret_cast<const char*>(o.detail), sizeof(o.detail) - 1);
    memcpy(e->detail, o.detail, n);
    e->detail[n] = 0;
  }
}

static void showNotice(const char* line1, const char* line2, uint32_t now) {
  strncpy(noticeLine1, line1, sizeof(noticeLine1) - 1); noticeLine1[sizeof(noticeLine1) - 1] = '\0';
  strncpy(noticeLine2, line2, sizeof(noticeLine2) - 1); noticeLine2[sizeof(noticeLine2) - 1] = '\0';
  noticeUntil  = now + MARK_NOTICE_MS;
  noticeActive = true;
  noticeDirty  = true;
}

#if HOME_SYNC
static void maintEnter(uint32_t now, const char* why);
#endif
#if WEB_UI
// How maintenance ends: what the next boot may do by itself.
enum : uint8_t { MAINT_EXIT_FREE = 0, MAINT_EXIT_LOCK = 1, MAINT_EXIT_LEAVE = 2, MAINT_EXIT_RETRY = 3 };
static void maintExit(const char* why, uint8_t how);
static void roadEnter(uint32_t now);
#endif
static void printResetLog();
// Update probation (see updateGuardBoot): set just before rebooting into a
// newly installed build; a build that crashed here is never installed again.
static void markUpdatePending();
static void unmarkUpdatePending();
char updateBadBuild[40] = "";
char updateBadWhy[12]   = "";      // why it was refused: "crashed" or "no_home"
static void homeGuardArrival();     // a new build must also reach home (see homeGuardBoot)
static void homeContactOk();
static void homeProofAsk();

// ============================================================
// FREEZE WATCHDOG
// ============================================================
// The task watchdog normally only checks the idle tasks, so a loop() stuck
// on the display, Bluetooth or a network call would freeze the board for good
// (no alerts) without a restart. loop() is watched too: no pass for
// LOOP_WDT_LISTEN_MS while listening restarts the board ("FROZE"), which also
// counts toward rolling back a new update. Web modes (parked at home, or the
// road page) have long legitimate waits - uploads, downloads, updates - so
// they get LOOP_WDT_WEB_MS.
constexpr uint32_t LOOP_WDT_LISTEN_MS = 60000;
constexpr uint32_t LOOP_WDT_WEB_MS    = 300000;
static bool loopWdtOn = false;

static void loopWatchdog(uint32_t ms) {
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
  if (esp_task_wdt_reconfigure(&cfg) != ESP_OK && esp_task_wdt_init(&cfg) != ESP_OK) {
    Console.println(F("[INIT] task watchdog not available - loop() not watched"));
    return;
  }
  if (!loopWdtOn) {
    enableLoopWDT();                     // loop() is now watched; Arduino feeds it every pass
    loopWdtOn = true;
  }
}

static inline void feedLoopWatchdog() {
  if (loopWdtOn) esp_task_wdt_reset();
}

static void serviceCore();   // one pass of listening / alerting / hopping (defined near loop())

#if HOME_SYNC
// True once a fresh GPS fix has shown HOME_DRIVING_MPH or more for
// HOME_DRIVING_MS: you are driving, so this is not "at home". Without a GPS
// (or a fix) it is always false and the Wi-Fi signal decides.
static bool homeDriving(uint32_t now) {
  static uint32_t fastSince = 0;
  if (!gpsFixFresh(now) || gps.speedMph < HOME_DRIVING_MPH) { fastSince = 0; return false; }
  if (fastSince == 0) fastSince = now;
  return (now - fastSince) >= HOME_DRIVING_MS;
}

// ---------------- Home area (GPS) ----------------
// Where home is decides home mode whenever the GPS has a fix: join the Wi-Fi
// only within HOME_AREA_IN_M (not from down the road), never treat a weak or
// dropped link there as leaving, and go back to listening beyond
// HOME_AREA_OUT_M. The spot is learned the first time the board is parked
// next to your Wi-Fi (HOME_LEARN_MS stopped with the position holding, signal
// HOME_LEARN_RSSI or stronger, joined or not), kept on the board (NVS), refined
// on later arrivals; HOME_LAT / HOME_LON in secrets.h give it a starting point.
// Without a fix the Wi-Fi rules decide, as before.
float homeLat = 0, homeLon = 0;
bool  homePosKnown = false;
const char* homePosSource = "not learned yet";   // for the console / status

// metersBetween() is in airwatch_homespot.h.

static HomeArea homeArea(uint32_t now) {
  if (!homePosKnown || !gpsFixFresh(now)) return AREA_UNKNOWN;
  const float d = metersBetween(static_cast<float>(gps.lat), static_cast<float>(gps.lon), homeLat, homeLon);
  return d <= HOME_AREA_IN_M ? AREA_INSIDE : d > HOME_AREA_OUT_M ? AREA_OUTSIDE : AREA_NEAR;
}

// HOME_LAT / HOME_LON in secrets.h are a starting point, not a lock: the
// board uses them until it has measured home itself, keeps refining after
// that, and starts over from them whenever you change them in secrets.h.
static void homePosBegin() {
  Preferences p;
  if (!p.begin("homepos", false)) return;
#if defined(HOME_LAT) && defined(HOME_LON)
  const float sLat = HOME_LAT, sLon = HOME_LON;
  if (!p.isKey("slat") || p.getFloat("slat", 0) != sLat || p.getFloat("slon", 0) != sLon) {
    p.putFloat("slat", sLat); p.putFloat("slon", sLon);   // new or changed in secrets.h: start from it
    p.putFloat("lat", sLat);  p.putFloat("lon", sLon);
  }
  homePosSource = "secrets.h starting point, refined by learning";
#endif
  if (p.isKey("lat")) {
    homeLat = p.getFloat("lat", 0); homeLon = p.getFloat("lon", 0); homePosKnown = true;
#if !(defined(HOME_LAT) && defined(HOME_LON))
    homePosSource = "learned";
#endif
  }
  p.end();
  Console.printf("[HOME] home area: %s\n", homePosSource);
}

static void homeLog(uint32_t now, const char* fmt, ...);

// "home forget": drops the learned home spot, so the board learns it again
// where it is next parked beside your Wi-Fi (as a new board does). For a home
// that moved, or a spot learned in the wrong place: more than 150 m from the
// stored spot the board never joins, and learning the new one by itself needs
// five minutes parked there in one go, which a car that cuts the power at
// ignition-off never gets. That rule is unchanged: for such a car this
// command is the only way to move the spot. A HOME_LAT / HOME_LON in secrets.h is not put back
// (it is what was wrong, or it is the old home) until it is changed there.
[[maybe_unused]] static void homePosForget() {
  Preferences p;
  if (p.begin("homepos", false)) { p.remove("lat"); p.remove("lon"); p.end(); }
  homePosKnown = false;
  homePosSource = "not learned yet";
  homeLog(millis(), "home spot forgotten (command): learned again where the car is next parked beside your Wi-Fi");
}

static void homePosSave(float lat, float lon, const char* why) {
  homeLat = lat; homeLon = lon; homePosKnown = true;
  Preferences p;
  if (p.begin("homepos", false)) { p.putFloat("lat", lat); p.putFloat("lon", lon); p.end(); }
  homeLog(millis(), "home spot %s", why);
}

// Learns (and later refines) the home spot: stopped, with a GPS fix, next to
// your own Wi-Fi - wifiRssi is its signal (the sniffer's while listening or
// joining, the link's once joined). It used to need "joined and parked 15 s";
// arrivals join within seconds and the car is often switched off right after,
// so a board could go weeks without learning home (and without it, a stop
// sign within Wi-Fi range counted as being home). Called while listening
// (homeTick) and in home Wi-Fi mode (maintTick).
//
// "Stopped" is not enough: the position has to hold as well (homeVoteHeld in
// airwatch_homespot.h). One fix hundreds of metres off, at the second the stop
// was long enough, used to be learned as home, or to move the spot away.
static void homePosLearn(uint32_t now, int wifiRssi) {
  static HomeSpotVote vote;
  static bool refined = false;                 // once per boot
  if (!gpsFixFresh(now) || gps.speedMph >= HOME_STOPPED_MPH || wifiRssi < HOME_LEARN_RSSI) { homeVoteClear(vote); return; }
  const float lat = static_cast<float>(gps.lat), lon = static_cast<float>(gps.lon);
  const uint32_t still = homeVoteHeld(vote, now, lat, lon);   // stopped here, within HOME_SPOT_HOLD_M, this long
  if (!homePosKnown) {
    if (still >= HOME_LEARN_MS) homePosSave(lat, lon, "learned (parked next to your Wi-Fi)");
    return;
  }
  const float d = metersBetween(lat, lon, homeLat, homeLon);
  if (d > 2 * HOME_AREA_OUT_M) {
    if (still >= HOME_MOVE_MS) homePosSave(lat, lon, "moved (parked next to your Wi-Fi somewhere new)");
  } else if (!refined && still >= HOME_LEARN_MS && homeRefineShare(d, HOME_AREA_IN_M) > 0.0f) {
    refined = true;                            // average in today's spot: a little, or half way when the saved one is plainly off
    const float share = homeRefineShare(d, HOME_AREA_IN_M);
    homePosSave(homeLat + (lat - homeLat) * share, homeLon + (lon - homeLon) * share,
                share > 0.2f ? "refined (it was outside the join distance: half way)" : "refined");
  }
}

// Home log: one line per decision about the home Wi-Fi (joining, why it is
// waiting, leaving, locks), kept on the board across power cuts and sent on
// the next arrival (Overview, "Home Wi-Fi log"), so a missed sync can be
// traced afterwards. Also printed on the serial console.
static void homeLog(uint32_t now, const char* fmt, ...) {
  char msg[160];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(msg, sizeof(msg), fmt, ap);
  va_end(ap);
  Console.printf("[HOME] %s\n", msg);
#if ENABLE_MARK_LOG
  if (!markLogReady) return;
  File f = LittleFS.open(HOME_LOG_PATH, FILE_READ);
  const size_t size = f ? f.size() : 0;
  if (f) f.close();
  if (size > HOME_LOG_MAX) LittleFS.remove(HOME_LOG_PATH);
  f = LittleFS.open(HOME_LOG_PATH, FILE_APPEND);
  if (!f) return;
  char when[24] = "";
  if (clockValid()) isoTime(when, sizeof(when), time(nullptr));
  f.printf("drive=%lu up=%lus%s%s", static_cast<unsigned long>(bootCount), static_cast<unsigned long>(now / 1000UL),
           when[0] ? " time=" : "", when);
  if (gpsFixFresh(now)) {
    f.printf(" mph=%.0f", static_cast<double>(gps.speedMph));
    if (homePosKnown)
      f.printf(" home_m=%.0f", static_cast<double>(metersBetween(static_cast<float>(gps.lat),
                                                                   static_cast<float>(gps.lon), homeLat, homeLon)));
  } else {
    f.print(" gps=nofix");
  }
  if (!homePosKnown) f.print(" home_spot=unknown");
  if (homeHeardAt) f.printf(" wifi=%d heard=%lus_ago", static_cast<int>(homeBeaconRssi),
                            static_cast<unsigned long>((now - homeHeardAt) / 1000UL));
  f.printf(" \"%s\"\n", msg);
  f.close();
#endif
}
#endif

// Road access offer: the first ROAD_WINDOW_MS after power-up only. Latched
// shut, so it cannot come back when millis() wraps after 49.7 days.
static bool roadWindowOpen(uint32_t now) {
  static bool closed = false;
  if (!closed && now >= ROAD_WINDOW_MS) closed = true;
  return !closed;
}

// 3 taps, the 'm' command or the web page (works without the mark log too)
static void toggleMute(uint32_t now) {
  audioMuted = !audioMuted;
  muteMagic  = audioMuted ? MUTE_MAGIC : 0;
  if (audioMuted && audio.active) { buzzerOff(); audio.active = false; }
  if (audioMuted) audioPlay(JINGLE_MUTE, sizeof(JINGLE_MUTE) / sizeof(Note), AUDIO_PRIO_BOOT, now);
  else            audioPlay(JINGLE_UNMUTE, sizeof(JINGLE_UNMUTE) / sizeof(Note), AUDIO_PRIO_BOOT, now);
  showNotice(audioMuted ? "MUTED" : "SOUND ON", audioMuted ? "3 taps = sound on" : "3 taps = mute", now);
  Console.println(audioMuted ? F("[SND] alert sounds muted") : F("[SND] alert sounds on"));
  lastRenderedState = DisplaySnapshot{};
}

// HOME_WIFI_BSSID parsing (needs only HOME_SYNC)
#if HOME_SYNC
static int hexNibble(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  c = static_cast<char>(toupper(static_cast<unsigned char>(c)));
  return (c >= 'A' && c <= 'F') ? c - 'A' + 10 : -1;
}

// "AA:BB:CC:DD:EE:FF, 11-22-33-44-55-66" -> homeBssidList. Any separators
// inside an address are fine; commas, spaces or semicolons split addresses.
static void parseHomeBssids(const char* list) {
  homeBssidCount = 0;
  homeBssidFilter = false;
  uint8_t mac[6];
  int digits = 0;
  bool bad = false;
  for (const char* p = list;; ++p) {
    const char c = *p;
    if (c == '\0' || c == ',' || c == ';' || c == ' ') {
      if (digits == 12) {
        homeBssidFilter = true;
        if (homeBssidCount < HOME_BSSID_MAX) memcpy(homeBssidList[homeBssidCount++], mac, 6);
        else bad = true;
      } else if (digits) {
        bad = true;
      }
      digits = 0;
      if (c == '\0') break;
      continue;
    }
    const int v = hexNibble(c);
    if (v < 0) continue;                       // ':' '-' '.'
    if (digits < 12) {
      if (digits % 2 == 0) mac[digits / 2] = static_cast<uint8_t>(v << 4);
      else                 mac[digits / 2] |= static_cast<uint8_t>(v);
    }
    ++digits;
  }
  if (bad) {
    homeBssidFilter = true;                    // stay strict: a typo must not widen the match
    Console.printf("[HOME] HOME_WIFI_BSSID: could not read all of \"%s\" (max %u addresses)\n",
                   list, static_cast<unsigned>(HOME_BSSID_MAX));
  }
  if (homeBssidCount)
    Console.printf("[HOME] home access points: %u from HOME_WIFI_BSSID\n", static_cast<unsigned>(homeBssidCount));
}
#endif

#if ENABLE_MARK_LOG

static size_t markLogFreeBytes() {
  const size_t total = LittleFS.totalBytes();
  const size_t used  = LittleFS.usedBytes();
  return (total > used) ? (total - used) : 0;
}

// LittleFS.usedBytes() walks the whole file system. The alert journal, which
// writes a line whenever an alert ends (inside the detection loop), uses an
// estimate instead: the last real figure plus what has been appended since,
// re-measured at most every MARK_LOG_USAGE_REFRESH_MS (from PR #2).
constexpr uint32_t MARK_LOG_USAGE_REFRESH_MS = 60000;
static size_t   markLogUsedAtRefresh = 0;
static size_t   markLogAppendedSince = 0;
static uint32_t markLogRefreshedAt   = 0;
static void markLogSetPercent(size_t used);

// Refreshes the "LOG:nn%" figure. 100% means no further marks will be saved.
static void markLogRefreshUsage() {
  if (!markLogReady) { markLogPercent = 0; return; }
  const size_t used = LittleFS.usedBytes();
  markLogUsedAtRefresh = used;
  markLogAppendedSince = 0;
  markLogRefreshedAt   = millis();
  markLogSetPercent(used);
}

static size_t markLogFreeEstimate() {
  if (!markLogRefreshedAt || (millis() - markLogRefreshedAt) >= MARK_LOG_USAGE_REFRESH_MS) markLogRefreshUsage();
  const size_t total = LittleFS.totalBytes();
  const size_t used  = markLogUsedAtRefresh + markLogAppendedSince;
  return (total > used) ? (total - used) : 0;
}

static void markLogNoteAppended(size_t bytes) {
  markLogAppendedSince += bytes;
  markLogSetPercent(markLogUsedAtRefresh + markLogAppendedSince);
}

static void markLogSetPercent(size_t used) {
  const size_t total = LittleFS.totalBytes();
  const size_t usable = (total > MARK_LOG_RESERVE_BYTES) ? (total - MARK_LOG_RESERVE_BYTES) : 0;
  const uint8_t was = markLogPercent;
  if (usable == 0 || used >= usable) markLogPercent = 100;
  else markLogPercent = static_cast<uint8_t>((static_cast<uint64_t>(used) * 100ULL) / usable);
  // Crossing LOG_WARN_PERCENT (not at power-on): say so while there is time
  // to get home and upload. The idle screen keeps showing it (LOG nn%).
  if (was < LOG_WARN_PERCENT && markLogPercent >= LOG_WARN_PERCENT && markLogPercent < 100 && millis() > 30000) {
    Console.printf("[LOG] storage %u%% full: background samples and the full record stop about now, marks at 100%% - "
                   "upload at home to clear it\n", static_cast<unsigned>(markLogPercent));
    showNotice("LOG 80% FULL", "upload at home soon", millis());
  }
}

// This drive's number from now on (and the next drive's is one more). Lines
// already written this drive keep the number they were written with; the
// receiver renumbers them on upload (driveMapSet).
// The drive counter is written to a copy and renamed over the old one, so a
// power dip (cranking the engine right after power-on) leaves the old number or
// the new one, never an empty file: an empty one read back as drive 1, and
// that drive's records would have gone up as a long-gone drive's.
#define BOOT_COUNT_TMP_PATH "/boot.txt.tmp"
static bool writeBootCount(uint32_t n) {
  File f = LittleFS.open(BOOT_COUNT_TMP_PATH, FILE_WRITE);
  if (!f) return false;
  const bool wrote = f.printf("%lu\n", static_cast<unsigned long>(n)) > 0;
  f.close();
  if (!wrote) return false;
  if (LittleFS.rename(BOOT_COUNT_TMP_PATH, BOOT_COUNT_PATH)) return true;
  LittleFS.remove(BOOT_COUNT_PATH);            // a rename that will not replace: then remove first
  return LittleFS.rename(BOOT_COUNT_TMP_PATH, BOOT_COUNT_PATH);
}

static uint32_t readBootCount(const char* path) {
  File f = LittleFS.open(path, FILE_READ);
  if (!f) return 0;
  const long v = f.parseInt();
  f.close();
  return v > 0 ? static_cast<uint32_t>(v) : 0;
}

static bool setDriveNumber(uint32_t n) {
  if (n == 0 || !markLogReady) return false;
  bootCount = n;
  return writeBootCount(bootCount);
}

// Records written under a drive number that was changed afterwards
// (airwatch_drive.h): sent with every upload until the logs have all gone up.
#define DRIVE_MAP_PATH "/drivemap.txt"
static uint32_t driveMapWas = 0, driveMapNow = 0;   // 0: nothing to tell the receiver
// The change covers every drive from driveMapLow to driveMapWas, and driveLow
// is the lowest drive number that can still have records on the board
// (airwatch_drive.h): only the drive that was running when the receiver was
// asked used to be renumbered, so the earlier drives of a new or erased board
// were filed with old drives of the same numbers.
#define DRIVE_LOW_PATH "/drivelow.txt"
static uint32_t driveMapLow = 0, driveLow = 0;

static void driveMapLoad() {
  driveMapWas = driveMapNow = 0;
  File f = LittleFS.open(DRIVE_MAP_PATH, FILE_READ);
  if (!f) return;
  char text[32];
  const size_t n = f.readBytes(text, sizeof(text) - 1);
  f.close();
  text[n] = '\0';
  if (!parseDriveMap(text, driveMapWas, driveMapNow, driveMapLow)) driveMapWas = driveMapNow = driveMapLow = 0;
}

// From this drive on: nothing older is left on the board (a new board's first
// start, and after every upload that left nothing behind).
static void driveLowSet(uint32_t n) {
  if (driveLow == n) return;
  driveLow = n;
  File f = LittleFS.open(DRIVE_LOW_PATH, FILE_WRITE);
  if (f) { f.printf("%lu\n", static_cast<unsigned long>(n)); f.close(); }
}

[[maybe_unused]] static void driveMapSet(uint32_t was, uint32_t now, uint32_t low) {
  // An earlier change still waiting is inside the new range when that starts at
  // or below it (its drives are renumbered again, from the numbers they were
  // written with); only when it is not does it fall away.
  if (driveMapWas && driveMapWas != was && driveMapWas < low)
    Console.printf("[DRIVE] records still on the board as drive %lu will not be renumbered (one change is kept)\n",
                   static_cast<unsigned long>(driveMapWas));
  File f = LittleFS.open(DRIVE_MAP_PATH, FILE_WRITE);
  if (f) {
    f.printf("%lu %lu %lu\n", static_cast<unsigned long>(was), static_cast<unsigned long>(now),
             static_cast<unsigned long>(low));
    f.close();
  }
  driveMapWas = was;                    // in memory even if the file failed: this arrival's uploads still say it
  driveMapNow = now;
  driveMapLow = low;
}

[[maybe_unused]] static void driveMapClear() {
  if (!driveMapWas) return;
  driveMapWas = driveMapNow = driveMapLow = 0;
  LittleFS.remove(DRIVE_MAP_PATH);
}

// Opens the log partition. It is erased ("formatted") on first use, and
// otherwise only when it has failed to open on several power-ups in a row
// (airwatch_room.h): it used to be erased on any failure, so one bad read
// took every mark, alert and the full record not yet uploaded with it.
static bool logErased = false;           // this start erased a partition that had held logs
static bool logMount() {
  Preferences p;
  const bool nvs = p.begin("logfs", false);
  const bool openedBefore = nvs && p.getBool("ok", false);
  bool up = LittleFS.begin(false);
  for (int i = 0; !up && openedBefore && i < 2; ++i) {   // a dip while the engine cranks: try again shortly
    delay(300);
    up = LittleFS.begin(false);
  }
  if (!up) {
    const uint8_t failed = static_cast<uint8_t>(std::min<int>((nvs ? p.getUChar("fails", 0) : 0) + 1, 255));
    if (logMayErase(openedBefore, failed)) {
      up = LittleFS.begin(true);
      logErased = up && openedBefore;
      if (logErased) Console.printf("[LOG] storage would not open on %u starts in a row: erased, starting again\n",
                                    static_cast<unsigned>(failed));
    } else {
      p.putUChar("fails", failed);
      Console.printf("[LOG] storage would not open (start %u of %u before it is erased): nothing is saved this drive, "
                     "what is on it is kept\n", static_cast<unsigned>(failed), static_cast<unsigned>(LOG_ERASE_AFTER_STARTS));
    }
  }
  if (up && nvs) {
    if (!openedBefore) p.putBool("ok", true);
    if (p.getUChar("fails", 0)) p.putUChar("fails", 0);
  }
  if (nvs) p.end();
  return up;
}

static void markLogBegin() {
  markLogReady = logMount();
  if (!markLogReady) return;
  markLogRefreshUsage();
  zlogReady();                           // the self-test, now rather than at the first mark

  bootCount = readBootCount(BOOT_COUNT_PATH);
  if (!bootCount) bootCount = readBootCount(BOOT_COUNT_TMP_PATH);   // the rename never happened
  ++bootCount;
  writeBootCount(bootCount);
  driveMapLoad();
  driveLow = readBootCount(DRIVE_LOW_PATH);
  if (!driveLow || driveLow > bootCount) driveLowSet(bootCount);   // a new or erased board, or the first start with this
  if (logErased) {                       // on the review page's Board tab, with the crashes and power dips
    File f = LittleFS.open(RESET_LOG_PATH, FILE_APPEND);
    if (f) {
      f.printf("drive=%lu log storage would not open on %u starts in a row: erased, logs not yet uploaded are gone\n",
               static_cast<unsigned long>(bootCount), static_cast<unsigned>(LOG_ERASE_AFTER_STARTS));
      f.close();
    }
  }
}

// Appends one mark to the log:
//   #MARK header (saw = POLICE or NOTHING, from the button; type =
//   DURING_ALERT or NO_ALERT, from the detector; what was leading the alert)
//   one WIFI/BLE line per transmitter heard in the last MARK_WINDOW_MS
//   one ALERT line per device the detector was tracking in that window
// A follow-up mark (followUp = true) is complete too: it writes every
// transmitter again and only adds followup_of= to the header. "written" is
// how many device lines that was. Returns false if nothing could be written.
// Collects small prints and hands them to the file in 2 KB pieces.
class BufferedFileWriter : public Print {
 public:
  explicit BufferedFileWriter(File& f) : file_(f) {}
  size_t write(uint8_t c) override { return write(&c, 1); }
  size_t write(const uint8_t* buf, size_t len) override {
    for (size_t done = 0; done < len;) {
      if (used_ == sizeof(buf_)) flush();
      const size_t n = std::min(len - done, sizeof(buf_) - used_);
      memcpy(buf_ + used_, buf + done, n);
      used_ += n;
      done  += n;
    }
    return len;
  }
  void flush() override {
    if (used_ && file_.write(buf_, used_) != used_) failed_ = true;   // storage full mid-write
    used_ = 0;
  }
  void close() { flush(); file_.close(); }
  bool failed() const { return failed_; }
 private:
  File&  file_;
  size_t used_ = 0;
  bool   failed_ = false;
  static uint8_t buf_[2048];   // static: keeps 2 KB off the loop task's stack
};
uint8_t BufferedFileWriter::buf_[2048];

// Compressed blocks need PSRAM: the compressor (~320 KB, kept) and the block
// being built. A board without it writes plain text, as before.
static tdefl_compressor* zlogComp = nullptr;
static void* zlogGrow(void* p, size_t n) { return ps_realloc(p, n); }

// Packs ~24 KB of mark-shaped text with the ROM compressor and unpacks it with
// the ROM decompressor: only an exact copy turns compressed logs on.
struct ZlogCheck { const char* want; size_t at; bool same; };
static bool zlogCheckSink(void* u, const uint8_t* p, size_t n) {
  ZlogCheck* c = static_cast<ZlogCheck*>(u);
  c->same = c->same && memcmp(c->want + c->at, p, n) == 0;
  c->at += n;
  return true;
}
static bool zlogSelfTest() {
  const size_t cap = 24 * 1024;
  char* text = static_cast<char*>(ps_malloc(cap));
  tinfl_decompressor* d = static_cast<tinfl_decompressor*>(ps_malloc(sizeof(tinfl_decompressor)));
  uint8_t* dict = static_cast<uint8_t*>(ps_malloc(TINFL_LZ_DICT_SIZE));
  bool ok = text && d && dict;
  size_t len = 0;
  uint32_t x = 0x1234567;
  while (ok && len + 120 < cap) {
    x = x * 1103515245UL + 12345UL;
    len += snprintf(text + len, cap - len, "BLE %02X:%02X:%02X:%02X:%02X:%02X addr=random rssi=-%u secs=%u adv=%08lX%08lX\n",
                    (x >> 8) & 255, (x >> 16) & 255, (x >> 24) & 255, x & 255, (x >> 4) & 255, (x >> 12) & 255,
                    static_cast<unsigned>(40 + x % 55), static_cast<unsigned>(x % 30),
                    static_cast<unsigned long>(x), static_cast<unsigned long>(x ^ 0x5A5A5A5AUL));
  }
  ZlogBuf b;
  b.grow = zlogGrow;
  ZlogEncoder* e = ok ? new ZlogEncoder() : nullptr;   // heap, not the stack (2 KB)
  ok = e && e->begin(zlogComp, &b, ZLOG_PROBES);
  for (size_t i = 0; ok && i < len; i += 700) ok = e->write(reinterpret_cast<const uint8_t*>(text + i), std::min<size_t>(700, len - i));
  ok = ok && e->finish();
  ZlogCheck c{text, 0, true};
  if (ok) {
    ZlogDecoder dec;
    dec.begin(d, dict, zlogCheckSink, &c);
    for (size_t i = 0; ok && i < b.len; i += 333) ok = dec.feed(b.p + i, std::min<size_t>(333, b.len - i));
    ok = ok && dec.clean() && dec.blocks() == 1 && c.same && c.at == len;
  }
  if (ok) Console.printf("[LOG] compressed logs on: self-test packed %u bytes into %u\n",
                         static_cast<unsigned>(len), static_cast<unsigned>(b.len));
  delete e;
  free(b.p); free(text); free(d); free(dict);
  return ok;
}

static bool zlogReady() {
  static bool tried = false;
  if (!tried) {
    tried = true;
    if (psramFound()) zlogComp = static_cast<tdefl_compressor*>(ps_malloc(sizeof(tdefl_compressor)));
    if (zlogComp && !zlogSelfTest()) {
      Console.println(F("[LOG] compressed-log self-test FAILED: writing logs as plain text"));
      free(zlogComp);
      zlogComp = nullptr;
    }
  }
  return zlogComp != nullptr;
}

static size_t logFileSize(const char* path) {
  File f = LittleFS.open(path, FILE_READ);
  if (!f) return 0;
  const size_t n = f.size();
  f.close();
  return n;
}

// One mark, sample or note. Compressed: built in PSRAM, then appended to
// zPath in one write, only if it fits whole (an append that runs short is
// cut back off, so the file only ever holds whole blocks). Plain (no PSRAM):
// streamed to plainPath through BufferedFileWriter, as before.
class LogWriter : public Print {
 public:
  LogWriter(const char* plainPath, const char* zPath) : bw_(file_) {
    if (zlogReady() && !busy_) {          // one block at a time (a nested one is written plain)
      buf_.grow = zlogGrow;
      if (enc_.begin(zlogComp, &buf_, ZLOG_PROBES)) { z_ = true; busy_ = true; path_ = zPath; ok_ = true; return; }
      free(buf_.p);
      buf_ = ZlogBuf();
    }
    file_ = LittleFS.open(plainPath, FILE_APPEND);
    ok_ = static_cast<bool>(file_);
  }
  ~LogWriter() { free(buf_.p); if (file_) file_.close(); if (z_) busy_ = false; }
  bool ok() const { return ok_; }
  bool compressed() const { return z_; }
  size_t write(uint8_t c) override { return write(&c, 1); }
  size_t write(const uint8_t* p, size_t n) override {
    if (!ok_) return 0;
    if (!z_) return bw_.write(p, n);
    if (!enc_.write(p, n)) failed_ = true;
    return n;
  }
  // Stores it. false: not stored (full_ when for lack of room).
  bool close() {
    if (!ok_) return false;
    if (!z_) { bw_.close(); full_ = bw_.failed(); return !full_; }
    if (failed_ || !enc_.finish()) return false;
    if (markLogFreeBytes() < buf_.len + ZLOG_SPARE_BYTES) { full_ = true; return false; }
    File f = LittleFS.open(path_, FILE_APPEND);
    if (!f) return false;
    const size_t before = f.size();
    // In LOG_WRITE_CHUNK pieces with the detector running in between (PR #2):
    // hopping, the queues, alerts and sound keep going through a crowded mark.
    // serviceCore() never writes a block itself (marks, samples, notes and the
    // full record are all written from loop() or the web handlers), so this
    // cannot nest; what it adds to the full record goes to a fresh buffer.
    size_t wrote = 0;
    while (wrote < buf_.len) {
      const size_t n = std::min(LOG_WRITE_CHUNK, buf_.len - wrote);
      if (f.write(buf_.p + wrote, n) != n) break;
      wrote += n;
      if (wrote < buf_.len) serviceCore();
    }
    f.close();
    if (wrote == buf_.len) { stored_ = buf_.len; markLogNoteAppended(buf_.len); return true; }
    char full[48];
    snprintf(full, sizeof(full), LFS_ROOT "%s", path_);
    if (truncate(full, static_cast<off_t>(before)) != 0)
      Console.printf("[LOG] could not cut a short write off %s: the upload keeps its whole blocks\n", path_);
    full_ = true;
    return false;
  }
  bool full() const { return full_; }
  size_t plainBytes() const { return z_ ? enc_.plainBytes() : 0; }
  size_t storedBytes() const { return stored_; }
 private:
  File file_;
  BufferedFileWriter bw_;
  static ZlogEncoder enc_;   // static: its 2 KB staging buffer stays off the loop task's stack
  static bool busy_;
  ZlogBuf buf_;
  const char* path_ = nullptr;
  bool z_ = false, ok_ = false, failed_ = false, full_ = false;
  size_t stored_ = 0;
};
ZlogEncoder LogWriter::enc_;
bool LogWriter::busy_ = false;

// One heard transmitter, as a mark / sample line (seen = false: ago= and
// first= before now) or a full-record line (seen = true: start=, dur= and
// best_at= in seconds since power-on). Everything but the newline.
static void printRecentDevice(Print& f, const RecentEntry& r, uint32_t now, bool seen) {
  const bool ble = (r.kinds & (OBS_BLE | OBS_BLE_PUBLIC)) != 0;
  f.printf("%s %02X:%02X:%02X:%02X:%02X:%02X ", ble ? "BLE " : "WIFI",
           r.mac[0], r.mac[1], r.mac[2], r.mac[3], r.mac[4], r.mac[5]);
  if (ble) {
    f.print((r.kinds & OBS_BLE_PUBLIC) ? "addr=public " : "addr=random ");
  } else {
    f.print("frames=");
    if (r.kinds & OBS_BEACON)     f.print("B");   // beacon
    if (r.kinds & OBS_PROBE_REQ)  f.print("P");   // probe request
    if (r.kinds & OBS_PROBE_RESP) f.print("R");   // probe response
    if (r.kinds & OBS_DATA)       f.print("D");   // data
    if (r.kinds & OBS_MGMT_OTHER) f.print("M");   // other management
    f.printf(" ch=%u ", r.channel);
  }
  if (!seen) {
    f.printf("rssi=%d secs=%u ago=%lums first=%lums", r.bestRssi, static_cast<unsigned>(r.reports),
             static_cast<unsigned long>(now - r.lastSeen),
             static_cast<unsigned long>(now - r.firstSeen));
  } else {         // the full record: when the stay began and how long it lasted (seconds since power-on)
    f.printf("rssi=%d secs=%u start=%lus dur=%lus best_at=%lus", r.bestRssi, static_cast<unsigned>(r.reports),
             static_cast<unsigned long>(r.firstSeen / 1000UL),
             static_cast<unsigned long>((r.lastSeen - r.firstSeen) / 1000UL),
             static_cast<unsigned long>(r.bestAt / 1000UL));
  }
  if (r.text[0])             f.printf(" %s=\"%s\"", ble ? "name" : "ssid", r.text);
  if (!ble && r.probeCount && recentProbes) {           // every name it searched for / asked to join
    const ProbeNames& pn = recentProbes[&r - recentTable];
    for (uint8_t pass = 0; pass < 2; ++pass) {          // 0: probes="..."  1: joined="..."
      bool first = true;
      for (uint8_t i = 0; i < r.probeCount; ++i) {
        // a name it both searched for and joined is in both lists
        if (!(((pass ? r.joinedMask : r.probedMask) >> i) & 1U)) continue;
        f.print(first ? (pass ? " joined=\"" : " probes=\"") : "|");
        first = false;
        for (const char* c = pn[i]; *c; ++c) f.print(*c == '|' ? '/' : *c);
      }
      if (!first) f.print('"');
    }
  }
  if (r.kinds & OBS_HAS_CID) f.printf(" cid=%04X", r.bleCompany);
  if (r.bleService)          f.printf(" svc=%04X", r.bleService);
  if (ble) {
    if (r.detailLen) {                                   // the whole raw advert
      f.print(" adv=");
      for (uint8_t i = 0; i < r.detailLen && i < OBS_DETAIL_LEN; ++i) f.printf("%02X", r.detail[i]);
    }
  } else {
    if (r.mac[0] & 0x02) f.print(" mac=private");        // randomised, not a vendor address
    if (r.hasPeer) f.printf(" peer=%02X:%02X:%02X:%02X:%02X:%02X",
                            r.peer[0], r.peer[1], r.peer[2], r.peer[3], r.peer[4], r.peer[5]);
    if (r.detail[0]) f.printf(" wps=\"%s\"", reinterpret_cast<const char*>(r.detail));
    if (r.ouiCount) {
      f.print(" vie=");
      for (uint8_t i = 0; i < r.ouiCount && i < OBS_MAX_VENDOR_OUIS; ++i) {
        f.printf("%s%02X%02X%02X", i ? "," : "", r.ouis[i * 3], r.ouis[i * 3 + 1], r.ouis[i * 3 + 2]);
      }
    }
    if (r.fp) f.printf(" fp=%08lX", static_cast<unsigned long>(r.fp));
    char net[32];
    if (netCfgText(r.net, net)[0]) f.printf(" net=%s", net);   // channel width / security
    if (r.apChannel) f.printf(" apch=%u", static_cast<unsigned>(r.apChannel));   // its own channel
    if (r.hidden) f.print(" hidden=yes");
  }
}

// ============================================================
// SEEN LOG: the full record
// ============================================================
// Marks and background samples are snapshots (the 30 s before a press, and
// 30 s every 3 minutes). The full record is every transmitter heard: one line
// per device per stay in range, written when it has not been heard for
// MARK_WINDOW_MS (or pushed out of a crowded table), with a progress line every
// SEEN_ONGOING_MS while it stays. Lines wait in PSRAM and go to flash as one
// compressed block a minute (#SEEN header + lines; airwatch_zlog.h). Not while
// parked at home or in road access: what is still open is written on the way in.
// Needs PSRAM (the table, the compressor and the waiting text).
class SeenBuf : public Print {
 public:
  size_t write(uint8_t c) override { return write(&c, 1); }
  size_t write(const uint8_t* b, size_t n) override {
    if (len_ + n > cap_) {
      size_t want = cap_ ? cap_ : 65536;
      while (want < len_ + n) want *= 2;
      void* q = ps_realloc(p_, want);
      if (!q) { failed_ = true; return 0; }
      p_ = static_cast<uint8_t*>(q);
      cap_ = want;
    }
    memcpy(p_ + len_, b, n);
    len_ += n;
    return n;
  }
  size_t size() const { return len_; }
  const uint8_t* data() const { return p_; }
  void clear() { len_ = 0; lines = 0; failed_ = false; }
  void cutBack(size_t n) { if (n < len_) len_ = n; failed_ = false; }   // drop a half-written line
  void swap(SeenBuf& o) {
    std::swap(p_, o.p_); std::swap(len_, o.len_); std::swap(cap_, o.cap_);
    std::swap(failed_, o.failed_); std::swap(lines, o.lines);
  }
  bool failed() const { return failed_; }
  uint32_t lines = 0;
 private:
  uint8_t* p_ = nullptr;
  size_t len_ = 0, cap_ = 0;
  bool failed_ = false;
};
static SeenBuf  seenPending, seenWriting;
static uint32_t seenLinesTotal  = 0;   // stays this drive (kept or not)
static uint32_t seenLinesLost   = 0;   // of those, not kept (storage nearly full, no memory)
static uint32_t seenBlocks      = 0;
static size_t   seenStoredBytes = 0;   // compressed bytes written this drive
// Has this drive (this start) been away from home: GPS outside the home area,
// driving (10+ mph for 3 s), or the home Wi-Fi unheard for HOME_RELEASE_MS?
// Until then the full record holds its lines back, and a drive that never
// leaves (the car started in the driveway, a board on the bench) keeps none:
// they would be your neighbours' devices, uploaded at every start as a "drive"
// and counted as no-police data. Without home Wi-Fi set, every drive counts.
static bool     driveLeftHome   = !HOME_SYNC;

static bool seenReady() { return markLogReady && recentInPsram && zlogComp != nullptr; }

static void seenRecord(size_t slot, uint32_t now, uint8_t why) {
  RecentEntry& r = recentTable[slot];
  if (why == SEEN_ONGOING) r.seenWrittenAt = now;
  else                     r.seenDone = true;
  if (!seenReady()) return;
  ++seenLinesTotal;                         // every stay counts; lost = the ones not kept
  if (seenPending.size() >= SEEN_PENDING_MAX) { ++seenLinesLost; return; }
  const size_t before = seenPending.size();
  printRecentDevice(seenPending, r, now, true);
  if (r.hasBestPos) seenPending.printf(" at=%.5f,%.5f mph=%u", static_cast<double>(r.bestLat),
                                       static_cast<double>(r.bestLon), static_cast<unsigned>(r.bestMph));
  if (r.hasFrom)    seenPending.printf(" from=%.5f,%.5f", static_cast<double>(r.fromLat), static_cast<double>(r.fromLon));
  if (r.phone)      seenPending.print(" phone=yes");
  if (why == SEEN_ONGOING || why == SEEN_LAST) seenPending.print(" ongoing=yes");
  if (why == SEEN_CUT) seenPending.print(" cut=yes");
  seenPending.print("\n");
  if (seenPending.failed()) {               // no PSRAM left for it: drop the half line only
    seenPending.cutBack(before);
    ++seenLinesLost;
    return;
  }
  ++seenPending.lines;
}

// Ended stays (and progress lines for long ones); all = everything still open
// too. stopped = the car has just come to a stop: a progress line for every
// stay still open that has none, or an old one (airwatch_checkpoint.h).
static void seenSweep(uint32_t now, bool all, bool stopped = false) {
  if (!recentIndex || !recentTable) return;
  for (size_t i = 0; i < recentCap; ++i) {
    const RecentIndex& x = recentIndex[i];
    if (!x.key) continue;
    RecentEntry& r = recentTable[i];
    if (!r.valid || r.seenDone) continue;
    const bool gone = heardLongAgo(now, x.lastSeen, MARK_WINDOW_MS);
    if (gone)      seenRecord(i, now, SEEN_ENDED);
    else if (all)  seenRecord(i, now, SEEN_LAST);
    else if (stopped ? seenStopLineDue(now, r.seenWrittenAt)
                     : (now - (r.seenWrittenAt ? r.seenWrittenAt : r.firstSeen)) >= SEEN_ONGOING_MS)
      seenRecord(i, now, SEEN_ONGOING);
  }
}

// One block: what is waiting goes to flash (it is swapped out first, so lines
// that end during the write wait for the next block).
static void seenWriteBlock(uint32_t now) {
  if (!seenPending.size()) return;
  seenWriting.swap(seenPending);
  seenPending.clear();
  const uint32_t lines = seenWriting.lines;
  bool stored = false;
  if (markLogFreeBytes() > seenFloorBytes(LittleFS.totalBytes(), MARK_LOG_RESERVE_BYTES)) {   // room is kept for marks and alerts
    LogWriter f(SEEN_PATH, SEEN_Z_PATH);
    if (f.ok() && f.compressed()) {
      char tag[100];
      gpsTag(tag, sizeof(tag), now, 0, true);
      f.printf("#SEEN drive=%lu n=%lu uptime=%lus lines=%lu total=%lu lost=%lu%s\n",
               static_cast<unsigned long>(bootCount), static_cast<unsigned long>(seenBlocks + 1),
               static_cast<unsigned long>(now / 1000UL), static_cast<unsigned long>(lines),
               static_cast<unsigned long>(seenLinesTotal), static_cast<unsigned long>(seenLinesLost), tag);
      // Compressed SEEN_COMPRESS_CHUNK at a time with the detector running in
      // between: a minute's text (up to ~100 KB) would otherwise hold loop()
      // long enough to fill the 10-slot matched-frame queue. Safe: this text was
      // swapped out, and serviceCore() never writes a block itself.
      for (size_t off = 0; off < seenWriting.size(); off += SEEN_COMPRESS_CHUNK) {
        f.write(seenWriting.data() + off, std::min(SEEN_COMPRESS_CHUNK, seenWriting.size() - off));
        serviceCore();
      }
      stored = f.close();
      if (stored) { ++seenBlocks; seenStoredBytes += f.storedBytes(); }
    }
  }
  if (!stored) {
    seenLinesLost += lines;
    // the compressor could not start (no memory for it): the plain file LogWriter
    // opened instead is empty - not left behind
    if (logFileSize(SEEN_PATH) == 0 && LittleFS.exists(SEEN_PATH)) LittleFS.remove(SEEN_PATH);
  }
  seenWriting.clear();
}

// Lines from a drive still parked at home (driveLeftHome): not kept, not counted.
static void seenDropParked() {
  seenLinesTotal -= std::min(seenLinesTotal, seenPending.lines);
  seenPending.clear();
}

static void seenTick(uint32_t now) {
  if (!seenReady() || maintActive) return;
  static uint32_t lastSweep = 0, lastBlock = 0;
  if (!timeReached(now, lastSweep + SEEN_SWEEP_MS)) return;
  lastSweep = now;
  // The car has stopped, and the power may go any moment (it goes with the
  // ignition): what is still in range gets its line now, and the block is
  // written now instead of within the minute. Once per stop, and every
  // SEEN_STOP_REPEAT_MS while it stands (airwatch_checkpoint.h). It used to
  // lose everything in range at switch-off, and up to a minute before it.
  static uint32_t stopSince = 0, lastStopSave = 0;
  if (!stoppedWithFix(now)) stopSince = 0;
  else if (stopSince == 0)  stopSince = now ? now : 1;
  const bool stopSave = driveLeftHome && seenStopDue(now, stopSince, lastStopSave);
  if (stopSave) lastStopSave = now ? now : 1;
  seenSweep(now, false, stopSave);
  if (!driveLeftHome) {                     // still at home: held back (see driveLeftHome)
    if (seenPending.size() >= SEEN_FLUSH_BYTES) seenDropParked();   // parked a long time
    return;
  }
  if (seenPending.size() && (stopSave || seenPending.size() >= SEEN_FLUSH_BYTES || timeReached(now, lastBlock + SEEN_FLUSH_MS))) {
    lastBlock = now;
    seenWriteBlock(now);
  }
}

// Closing the record: on the way into home or road mode (before uploading),
// and before a deliberate reboot while listening.
static void seenFlushAll(uint32_t now, const char* why) {
  if (!seenReady()) return;
  seenSweep(now, true);
  if (!driveLeftHome) {
    seenDropParked();
    Console.printf("[LOG] full record (%s): this drive never left home - nothing kept\n", why);
    return;
  }
  seenWriteBlock(now);
  Console.printf("[LOG] full record closed (%s): %lu devices this drive in %lu blocks, %lu KB stored%s\n", why,
                 static_cast<unsigned long>(seenLinesTotal), static_cast<unsigned long>(seenBlocks),
                 static_cast<unsigned long>(seenStoredBytes / 1024),
                 seenLinesLost ? " (some lines could not be kept: see lost= in the record)" : "");
}

static bool saveMark(uint32_t now, bool sawNothing, bool followUp, bool sample,
                     uint16_t& heard, uint16_t& written, bool& logFull) {
  heard = 0;
  written = 0;
  logFull = false;
  if (!markLogReady) return false;

  if (markLogFreeBytes() <= MARK_LOG_RESERVE_BYTES) {
    logFull = true;
    markLogRefreshUsage();     // idle screen switches to LOG:FULL
    return false;
  }

  if (sample) {        // samples stop first: past their cap, or when room is getting short for marks
    if (logFileSize(SAMPLES_PATH) + logFileSize(SAMPLES_Z_PATH) >= SAMPLES_FILE_MAX ||
        markLogFreeBytes() <= samplesFloorBytes(LittleFS.totalBytes(), MARK_LOG_RESERVE_BYTES)) return false;   // until uploaded
  }
  LogWriter f(sample ? SAMPLES_PATH : MARK_LOG_PATH, sample ? SAMPLES_Z_PATH : MARKS_Z_PATH);
  if (!f.ok()) return false;
  // Plain (no PSRAM): the write blocks loop(), so the sound stops first (the
  // mark jingle plays after). Compressed: the detector and sound keep running.
  if (!f.compressed()) audioStop();

  // Strongest signal first: whatever you just drove past is near the top.
  // (Collect, then one O(n log n) sort: a full 2048-entry table stays quick.
  // Ties keep table order, same as the old insertion sort.)
  uint16_t* order = recentOrder;
  for (size_t i = 0; i < recentCap; ++i) {
    if (!recentIndex[i].key || (now - recentIndex[i].lastSeen) >= MARK_WINDOW_MS) continue;
    if (sample && recentTable[i].phone) continue;   // background samples only: marks keep phones
    order[heard++] = static_cast<uint16_t>(i);
  }
  std::sort(order, order + heard, [](uint16_t a, uint16_t b) {
    const int ra = recentIndex[a].bestRssi, rb = recentIndex[b].bestRssi;
    return ra != rb ? ra > rb : a < b;
  });

  const bool duringAlert = alertView.active ||
      (lastAlertValid && (now - lastAlertAt) < MARK_ALERT_RECENT_MS);
  static uint16_t sampleCount = 0;
  if (sample) {
    f.printf("#SAMPLE drive=%lu n=%u type=%s uptime=%lus heard=%u obs_dropped=%lu drops=%lu ble_drops=%lu",
             static_cast<unsigned long>(bootCount), static_cast<unsigned>(++sampleCount),
             duringAlert ? "DURING_ALERT" : "NO_ALERT",
             static_cast<unsigned long>(now / 1000UL), static_cast<unsigned>(heard),
             static_cast<unsigned long>(obsDrops), static_cast<unsigned long>(totalDrops),
             static_cast<unsigned long>(bleDrops));
  } else {
    ++markCount;
    // obs_dropped = background observations lost (marks only); drops /
    // ble_drops = frames from matching targets lost (detection itself)
    f.printf("#MARK drive=%lu mark=%u saw=%s type=%s uptime=%lus heard=%u obs_dropped=%lu drops=%lu ble_drops=%lu",
             static_cast<unsigned long>(bootCount), static_cast<unsigned>(markCount),
             sawNothing ? "NOTHING" : "POLICE",
             duringAlert ? "DURING_ALERT" : "NO_ALERT",
             static_cast<unsigned long>(now / 1000UL), static_cast<unsigned>(heard),
             static_cast<unsigned long>(obsDrops), static_cast<unsigned long>(totalDrops),
             static_cast<unsigned long>(bleDrops));
  }
  if (followUp) f.printf(" followup_of=%u", static_cast<unsigned>(markCount - 1));
  if (heard >= recentCap) f.print(" table_full=yes");
  // Capture health since power-on: frames too long to read whole, queue peaks
  // (used / size) and tracked devices pushed out of a full cache.
  f.printf(" ie_over=%lu q_ie=%u/%u q_hdr=%u/%u q_ble=%u/%u evicted=%lu",
           static_cast<unsigned long>(ieFramesOverCaptureLimit),
           static_cast<unsigned>(mgmtQueueWatermarkBoot), static_cast<unsigned>(mgmtIeQueueCap),
           static_cast<unsigned>(headerQueueWatermarkBoot), static_cast<unsigned>(HEADER_QUEUE_SIZE),
           static_cast<unsigned>(bleQueueWatermarkBoot), static_cast<unsigned>(BLE_QUEUE_SIZE),
           static_cast<unsigned long>(cacheEvictions));
  f.printf(" recent_evicted=%lu", static_cast<unsigned long>(recentEvictions));
  f.printf(" phone_shed=%lu build=%s", static_cast<unsigned long>(phoneShed), AIRWATCH_BUILD);
  // stored compressed (the power-on self-test passed) or plain: checkable from the receiver
  f.printf(" store=%s", f.compressed() ? "z" : "plain");
  f.printf(" loop_stack=%u", static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr)));   // lowest free, bytes
  // Capture pipeline (PR #3): exact repeats not passed to the detector, and the
  // watch list (addresses, frames it let through) - since start.
  f.printf(" coalesced=%lu watch=%u watch_hits=%lu", static_cast<unsigned long>(capCoalesced),
           static_cast<unsigned>(watchLists[watchActive & 1].n), static_cast<unsigned long>(watchHits));
  // the full record: devices, those not kept, and what it has stored this drive (how fast it fills)
  if (seenReady()) f.printf(" seen=%lu seen_lost=%lu seen_kb=%lu", static_cast<unsigned long>(seenLinesTotal),
                            static_cast<unsigned long>(seenLinesLost),
                            static_cast<unsigned long>(seenStoredBytes / 1024));
#if ENABLE_LINK
  // Helper boards: their build while connected, "off" when not (or never) heard.
  {
    char bt[24], c5[24];
    uint8_t btChip, btFlags;
    portENTER_CRITICAL(&linkMux);
    strlcpy(bt, linkBt.up ? linkBt.hello.build : "", sizeof(bt));
    strlcpy(c5, linkC5.up ? linkC5.hello.build : "", sizeof(c5));
    btChip = linkBt.hello.chip;
    btFlags = linkBt.status.flags;
    portEXIT_CRITICAL(&linkMux);
    f.printf(" bt_board=%s c5_board=%s", bt[0] ? bt : "off", c5[0] ? c5 : "off");
    if (bt[0] && linkChipName(btChip)[0]) f.printf(" bt_chip=%s", linkChipName(btChip));
    if (bt[0]) f.printf(" bt_long_range=%s", (btFlags & 1) ? "on" : "off");   // running, not just asked for
    // this drive's capture by each helper (stored per drive by the review server)
    linkHealthPrint(f, linkBt, "bt", linkParseBt.badFrames);
    linkHealthPrint(f, linkC5, "c5", linkParseC5.badFrames);
  }
#endif
  // Bluetooth running at all (a failed start is otherwise silent), and BLE 5
  // extended / long-range adverts heard since power-on.
  // the main board's own Wi-Fi listening: re-arms after silence, failed ones, refused hops
  f.printf(" wifi_rearms=%lu wifi_rearm_fail=%lu wifi_rearm_step=%s wifi_ch_err=%lu",
           static_cast<unsigned long>(wifiRearms), static_cast<unsigned long>(wifiRearmFails),
           wifiRearmFailStep ? wifiRearmFailStep : "ok", static_cast<unsigned long>(channelErrors));
  f.printf(" ble=%s ble_ext=%lu ble_coded=%lu", bleReady ? (bleCodedOn ? "on+coded" : "on") : "off",
           static_cast<unsigned long>(bleExtAdvertsSeen), static_cast<unsigned long>(bleCodedAdvertsSeen));
  {
    char tag[100];
    gpsTag(tag, sizeof(tag), now, 0, true);
    f.print(tag);
  }
  if (alertView.active) {
    f.printf(" alerting=%s lead=\"%s\" in_range=%u\n",
             shownTierName(alertView.tier, alertView.quiet),
             alertView.label, static_cast<unsigned>(alertView.count));
  } else if (lastAlertValid && (now - lastAlertAt) < MARK_EARLIER_MS) {
    // Nothing is alerting now, but something was moments ago.
    f.printf(" alerting=NONE last_alert=%s last_lead=\"%s\" ended_ago=%lums\n",
             shownTierName(lastAlert.tier, lastAlert.quiet), lastAlert.label,
             static_cast<unsigned long>(now - lastAlertAt));
  } else {
    f.print(" alerting=NONE\n");
  }

  // Everything the detector itself was tracking, including devices it only
  // knows from traffic addressed to them (those never appear below). First:
  // if storage runs out partway, the evidence that matters most is in.
  for (size_t k = 0; k < DEVICE_CACHE_SIZE; ++k) {
    const TrackedDevice& d = deviceCache[k];
    if (!d.valid || (now - d.lastSeen) >= MARK_EARLIER_MS) continue;
    // ALERT = seen within the mark window; EARLIER = older, up to 90 seconds.
    const bool current = (now - d.lastSeen) < MARK_WINDOW_MS;

    char why[112];
    formatReasonCodes(d.reasonMask, why, sizeof(why));
    f.printf("%s %02X:%02X:%02X:%02X:%02X:%02X tier=%s src=%s ",
             current ? "ALERT" : "EARLIER", d.mac[0], d.mac[1], d.mac[2], d.mac[3], d.mac[4], d.mac[5],
             d.suppressed ? "IGNORED_FLEET" : shownTierName(d.tier, d.quietCap),
             (d.src == SRC_BLE) ? "BLE" : "WIFI");
    if (d.hasRssi) f.printf("rssi=%d ", fp8ToRssi(d.smoothedRssiFp8));
    else           f.print("rssi=-- ");
    if (d.src == SRC_WIFI) f.printf("ch=%u ", d.channel);
    // beeped= says a sound really played; shown= that it was on the screen as an alert.
    // An alert can be shown and not heard (beep held back while stopped, ALERT_SOUND,
    // muted), and a device listed here can be neither: still in its fleet-check
    // grace, a quiet-list router, a silenced fleet. The receiver counts only shown
    // ones as alerts, and without shown= it cannot tell the two "no"s apart.
    const bool shown = d.announcedTier != TIER_NONE && !d.quietCap && !d.suppressed;
    f.printf("ago=%lums seen=%u in_range_for=%lus beeped=%s shown=%s label=\"%s\"",
             static_cast<unsigned long>(now - d.lastSeen), static_cast<unsigned>(d.sightings),
             static_cast<unsigned long>((d.lastSeen - d.firstSeen) / 1000UL),
             d.sounded ? "yes" : "no",   // was "announced": said yes for quiet and sound=off alerts too
             shown ? "yes" : "no",
             d.label ? d.label : "");
    if (d.ssid[0]) f.printf(" ssid=\"%s\"", d.ssid);
    if (d.bestRssi > -127) f.printf(" best=%d", d.bestRssi);
    if (d.hasPos) f.printf(" at=%.5f,%.5f mph=%u", d.posLat, d.posLon, static_cast<unsigned>(d.posMph));
    printTimeline(f, d);
    f.printf(" why=%s\n", why);
  }

  for (size_t n = 0; n < heard; ++n) {
    RecentEntry& r = recentTable[order[n]];

    // Every mark is complete, follow-ups included (owner's rule: a visual
    // confirmation keeps everything that was heard).
    ++written;

    printRecentDevice(f, r, now, false);

    for (size_t k = 0; k < DEVICE_CACHE_SIZE; ++k) {      // did the detector already know it?
      const TrackedDevice& d = deviceCache[k];
      if (d.valid && macMatches(d.mac, r.mac) && (now - d.lastSeen) < MARK_WINDOW_MS) {
        if (d.suppressed) f.print(" alerted=IGNORED_FLEET");
        else              f.printf(" alerted=%s", shownTierName(d.tier, d.quietCap));
        break;
      }
    }
    f.print("\n");
  }

  const bool stored = f.close();
  markLogRefreshUsage();
  if (!stored) {                  // plain: the start of the mark is kept; compressed: none of it
    logFull = f.full();
    return false;
  }
  return true;
}

// Every saved mark and note (or sample), oldest first, as text: the plain
// file, then the compressed blocks unpacked. out() returning false stops it.
// A damaged or cut-off block is reported in a #ZLOG line, never guessed at.
// (out is a ZlogDecoder::Sink: a typedef here would come after the Arduino
// builder's own prototype of this function.)
static bool readLogText(const char* plainPath, const char* zPath, ZlogDecoder::Sink out, void* user) {
  static uint8_t chunk[1024];
  File f = LittleFS.open(plainPath, FILE_READ);
  if (f) {
    while (f.available()) {
      const size_t n = f.read(chunk, sizeof(chunk));
      if (n == 0) break;
      if (!out(user, chunk, n)) { f.close(); return false; }
    }
    f.close();
  }
  f = LittleFS.open(zPath, FILE_READ);
  if (!f) return true;
  void* (*get)(size_t) = psramFound() ? ps_malloc : malloc;
  tinfl_decompressor* d = static_cast<tinfl_decompressor*>(get(sizeof(tinfl_decompressor)));
  uint8_t* dict = static_cast<uint8_t*>(get(TINFL_LZ_DICT_SIZE));
  bool going = d && dict;
  ZlogDecoder dec;
  if (going) {
    dec.begin(d, dict, out, user);
    while (going && f.available()) {
      const size_t n = f.read(chunk, sizeof(chunk));
      if (n == 0) break;
      going = dec.feed(chunk, n);
    }
  }
  f.close();
  free(d);
  free(dict);
  char note[120];
  note[0] = '\0';
  if (!d || !dict) snprintf(note, sizeof(note), "#ZLOG %s: no memory to unpack it\n", zPath);
  else if (!dec.clean() && (dec.damaged() || dec.lost() || dec.partial()))
    snprintf(note, sizeof(note), "#ZLOG %s: %lu blocks read, %lu damaged%s%s\n", zPath,
             static_cast<unsigned long>(dec.blocks()), static_cast<unsigned long>(dec.damaged()),
             dec.lost() ? ", unreadable from there on" : "", dec.partial() ? ", the last one cut off" : "");
  if (note[0]) out(user, reinterpret_cast<const uint8_t*>(note), strlen(note));
  return going;
}

static bool markLogToSerial(void*, const uint8_t* p, size_t n) {
  Serial.write(p, n);              // straight to USB: too big for the web console
  Serial.flush();
  if (!serialReady()) return false;   // monitor went away: stop instead of stalling
  serviceCore();
  return true;
}

static void printMarkLog() {
  if (!markLogReady) { Console.println(F("[LOG] storage not available")); return; }
  // With the copies an upload set aside and could not send (uploadLog): they
  // are still on the board, but this said "no marks saved" and showed none.
  const size_t stored = logFileSize(MARK_LOG_PATH) + logFileSize(MARKS_Z_PATH) +
                        logFileSize(MARKS_PENDING_PATH) + logFileSize(MARKS_Z_PENDING_PATH);
  if (stored == 0) {
    Console.println(F("[LOG] no marks saved"));
    return;
  }

  setSerialBlockingMode(true);
  Console.printf("\n===== MARK LOG BEGIN (%lu bytes stored, storage %u%% full) =====\n",
                static_cast<unsigned long>(stored), static_cast<unsigned>(markLogPercent));
  Console.flush();

  // The dump can take many seconds. Keep listening, alerting and hopping
  // channels meanwhile; only the [DET] serial lines are held back.
  dumpInProgress = true;
  readLogText(MARKS_PENDING_PATH, MARKS_Z_PENDING_PATH, markLogToSerial, nullptr);   // older: first
  readLogText(MARK_LOG_PATH, MARKS_Z_PATH, markLogToSerial, nullptr);
  dumpInProgress = false;
  Console.println(F("===== MARK LOG END ====="));
  setSerialBlockingMode(false);
}

// Follow-up state for marks; ERASE clears it so the next mark is a full one.
static uint32_t lastMarkAt = 0;
static bool     everMarked = false;

static void eraseMarkLog() {
  if (!markLogReady) { Console.println(F("[LOG] storage not available")); return; }
  everMarked = false;
  LittleFS.remove(MARK_LOG_PATH);
  LittleFS.remove(JOURNAL_PATH);
  LittleFS.remove(JOURNAL_OLD_PATH);
  LittleFS.remove(SAMPLES_PATH);
  LittleFS.remove(MARKS_Z_PATH);
  LittleFS.remove(SAMPLES_Z_PATH);
  LittleFS.remove(SEEN_PATH);
  LittleFS.remove(SEEN_Z_PATH);
  seenPending.clear();
  for (const char* p : {MARKS_PENDING_PATH, ALERTS_PENDING_OLD_PATH, ALERTS_PENDING_PATH, SAMPLES_PENDING_PATH,
                        MARKS_Z_PENDING_PATH, SAMPLES_Z_PENDING_PATH, SEEN_Z_PENDING_PATH,
                        RESETS_PENDING_PATH, HOME_LOG_PENDING_PATH})
    LittleFS.remove(p);   // copies left by a failed upload
  markLogRefreshUsage();
  Console.println(F("[LOG] mark log, alert journal, background samples and the full record erased"));
}

// One line per finished alert:
//   A drive=27 up=312 time=2026-11-21T17:42:10Z tier=LOW src=WIFI mac=...
//     best=-70 ch=6 dur=12 seen=30 label="..." ssid="..." at=lat,lon mph=43 why=[...]
// time = when it started; at = where its signal was strongest, mph = our
// speed right there.
static void journalAlert(const TrackedDevice& d, uint32_t now, bool ongoing, const char* ended) {
  // Runs in the detection loop: the free-space check is an estimate
  // (markLogFreeEstimate), not a walk of the whole file system per line.
  if (!markLogReady || markLogFreeEstimate() <= JOURNAL_FLOOR_BYTES) return;   // last to stop: a few KB a drive
  File f = LittleFS.open(JOURNAL_PATH, FILE_APPEND);
  if (!f) return;
  if (f.size() >= JOURNAL_FILE_MAX) {          // full: the older half goes
    f.close();
    LittleFS.remove(JOURNAL_OLD_PATH);
    LittleFS.rename(JOURNAL_PATH, JOURNAL_OLD_PATH);
    markLogRefreshUsage();                     // space was freed: a fresh figure to add to
    f = LittleFS.open(JOURNAL_PATH, FILE_APPEND);
    if (!f) return;
  }
  const size_t sizeBefore = f.size();
  BufferedFileWriter w(f);                      // one write instead of ~10 small ones
  char tag[100];
  gpsTag(tag, sizeof(tag), now, now - d.firstSeen, false);
  char why[112];
  formatReasonCodes(d.reasonMask, why, sizeof(why));
  w.printf("A drive=%lu up=%lu%s tier=%s src=%s mac=%02X:%02X:%02X:%02X:%02X:%02X",
           static_cast<unsigned long>(bootCount), static_cast<unsigned long>(d.firstSeen / 1000UL), tag,
           shownTierName(d.tier, d.quietCap), (d.src == SRC_BLE) ? "BLE" : "WIFI",
           d.mac[0], d.mac[1], d.mac[2], d.mac[3], d.mac[4], d.mac[5]);
  if (d.bestRssi > -127) w.printf(" best=%d", d.bestRssi);
  else                   w.print(" best=--");
  if (d.src == SRC_WIFI) w.printf(" ch=%u", d.channel);
  w.printf(" dur=%lu seen=%u label=\"%s\"",
           static_cast<unsigned long>((d.lastSeen - d.firstSeen) / 1000UL),
           static_cast<unsigned>(d.sightings), d.label ? d.label : "");
  if (d.ssid[0]) w.printf(" ssid=\"%s\"", d.ssid);
  if (d.asked[0]) w.printf(" asked=\"%s\"", d.asked);   // the name it searched for (probe)
  if (d.wps[0])   w.printf(" wps=\"%s\"", d.wps);       // the WPS field that matched
  if (d.hasPos) w.printf(" at=%.5f,%.5f mph=%u", d.posLat, d.posLon, static_cast<unsigned>(d.posMph));
  if (audioMuted) w.print(" muted=yes");
  if (d.cluster)  w.print(" cluster=yes");      // heard together with other police-type gear
  if (ongoing)    w.print(" ongoing=yes");      // still in range (reboot, or its slot was needed)
  if (ended)      w.printf(" ended=%s", ended); // e.g. fleet: silenced as Fire/EMS mid-alert
  if (d.quietCap) w.print(d.quietFire ? " quiet=fire" : d.quietSite ? " quiet=site" : " quiet=router");   // why it was silent
  if (d.hushed)   w.print(" hushed=stopped");   // its beep was held back: stopped where it beeped already
  if (d.soundOff) w.print(" sound=off");        // ALERT_SOUND: this car does not sound alerts like it
  printTimeline(w, d);
  w.printf(" why=%s\n", why);
  w.flush();
  const size_t sizeAfter = f.size();
  w.close();
  markLogNoteAppended(sizeAfter > sizeBefore ? sizeAfter - sizeBefore : 0);
}

// On the way into home or road mode: the same, marked in RTC memory while it
// runs, so a crash in it backs off like a failed join and the next try leaves it
// out (airwatch_entry.h). It used to be unmarked: a save that crashed every time
// restarted the board every few seconds for as long as it stood at home.
[[maybe_unused]] static void seenFlushEntering(uint32_t now, const char* why) {
  if (skipEntrySave) {
    if (!seenReady()) return;
    const uint32_t waiting = seenPending.lines;
    seenLinesLost += waiting;
    seenPending.clear();
    Console.printf("[LOG] full record NOT closed (%s): that crashed the board just before. %lu waiting lines dropped, "
                   "everything already stored is sent\n", why, static_cast<unsigned long>(waiting));
    return;
  }
  webActiveMagic = WEB_SAVING_MAGIC;
  seenFlushAll(now, why);
  webActiveMagic = WEB_ACTIVE_MAGIC;
}

// Before a deliberate reboot: alerts still in range would otherwise never
// reach the journal (they are written once they have gone quiet).
[[maybe_unused]] static void journalFlushOngoing() {
  if (!maintActive) seenFlushAll(millis(), "reboot");   // home / road mode closed it on the way in
  // The time is read after that write, not before: the write runs the detector
  // between its pieces, and a device heard there has a lastSeen after an
  // earlier now (inRangeAtRestart, airwatch_checkpoint.h). Nothing below runs
  // the detector.
  const uint32_t now = millis();
  for (size_t i = 0; i < DEVICE_CACHE_SIZE; ++i) {
    TrackedDevice& d = deviceCache[i];
    if (d.valid && !d.journaled && !d.suppressed && d.announcedTier != TIER_NONE) {
      d.journaled = true;
      journalAlert(d, now, inRangeAtRestart(now, d.lastSeen, PRESENCE_TIMEOUT_MS));
    }
  }
}

static void printJournal() {
  if (!markLogReady) { Console.println(F("[LOG] storage not available")); return; }
  setSerialBlockingMode(true);
  Console.println(F("\n===== ALERT JOURNAL BEGIN (oldest first) ====="));
  dumpInProgress = true;
  static uint8_t chunk[256];
  // the copies an upload set aside and could not send are older: first
  for (const char* path : {ALERTS_PENDING_OLD_PATH, ALERTS_PENDING_PATH, JOURNAL_OLD_PATH, JOURNAL_PATH}) {
    File f = LittleFS.open(path, FILE_READ);
    if (!f) continue;
    while (f.available()) {
      const size_t n = f.read(chunk, sizeof(chunk));
      if (n == 0) break;
      Serial.write(chunk, n);
      Serial.flush();
      if (!serialReady()) break;
      serviceCore();
    }
    f.close();
  }
  dumpInProgress = false;
  Console.println(F("===== ALERT JOURNAL END ====="));
  setSerialBlockingMode(false);
}

static void takeMark(uint32_t now, bool sawNothing) {
  if (everMarked && (now - lastMarkAt) < MARK_LOCKOUT_MS) return;
  const bool followUp = everMarked && (now - lastMarkAt) < MARK_FOLLOWUP_MS;

  uint16_t heard = 0;
  uint16_t written = 0;
  bool logFull = false;
  char line1[22];
  char line2[22];
  if (saveMark(now, sawNothing, followUp, false, heard, written, logFull)) {
    everMarked = true;
    lastMarkAt = now;
    snprintf(line1, sizeof(line1), "#%u %s", static_cast<unsigned>(markCount),
             sawNothing ? "NOTHING" : "POLICE");
    if (followUp) snprintf(line2, sizeof(line2), "saved again: %u", static_cast<unsigned>(written));
    else          snprintf(line2, sizeof(line2), "saved: %u devices", static_cast<unsigned>(written));
    // The save keeps the detector running, so it takes real time: the beep is
    // timed from now, not from the press. A new-alert sound that started
    // meanwhile is not cut off; the notice shows the mark (PR #2).
    const uint32_t after = millis();
    const bool alertSound = audio.active && audio.priority >= AUDIO_PRIO_LOW && audio.priority < AUDIO_PRIO_BOOT;
    if (alertSound) {
      // leave it playing
    } else if (sawNothing) {
      audioPlay(JINGLE_MARK_NOTHING, sizeof(JINGLE_MARK_NOTHING) / sizeof(Note), AUDIO_PRIO_BOOT, after);
    } else {
      audioPlay(JINGLE_MARK, sizeof(JINGLE_MARK) / sizeof(Note), AUDIO_PRIO_BOOT, after);
    }
  } else {
    snprintf(line1, sizeof(line1), "NOT SAVED");
    snprintf(line2, sizeof(line2), logFull ? "LOG FULL: then ERASE" : "flash storage failed");
  }
  showNotice(line1, line2, millis());
}

// Background sample every SAMPLE_INTERVAL_MS: not in the first 2 minutes
// (still in the driveway), not in web mode, and with a GPS fix only while
// moving. Silent: nothing on screen, no sound.
static void sampleTick(uint32_t now) {
  static uint32_t lastSample = 0;
  if (maintActive || now < 120000UL) return;
  if (lastSample && !timeReached(now, lastSample + SAMPLE_INTERVAL_MS)) return;
  if (gpsFixFresh(now) && gps.speedMph < SAMPLE_MIN_MPH) return;   // stopped: wait until moving
  // Not while something is alerting, nor in the MARK_ALERT_RECENT_MS after
  // (PR #2): those samples are typed DURING_ALERT, which the review server's
  // signature finder leaves out of its baseline anyway. Marks still save.
  if (alertView.active || (lastAlertValid && (now - lastAlertAt) < MARK_ALERT_RECENT_MS)) return;
  lastSample = now;
  uint16_t heard = 0, written = 0;
  bool full = false;
  if (saveMark(now, false, false, true, heard, written, full) && detLogReady())
    Console.printf("[LOG] background sample: %u devices\n", static_cast<unsigned>(written));
}

// Debounced button on D1 or the BOOT button (both switch to GND).
//   tap (released before MARK_LONG_PRESS_MS) = "police" mark, saved once no
//     further tap follows within MULTI_TAP_GAP_MS; 2 taps = still one mark
//   3+ quick taps = mute / unmute
//   held to MARK_LONG_PRESS_MS = "nothing is there" mark (at once)
//   first ROAD_WINDOW_MS after power-up: held ROAD_HOLD_MS = road access;
//     a shorter hold there is decided on release
// A stuck button produces exactly one mark.
#if WEB_UI
static void roadEnter(uint32_t now);
#endif
// When an interrupt last saw a button go down (0 = never): a hold is timed
// from then even if the board was busy and looked late (airwatch_button.h).
// Edges within 50 ms of the last one are contact bounce.
static volatile uint32_t markButtonDownAt = 0, markButtonEdgeAt = 0;
static void ARDUINO_ISR_ATTR markButtonIsr() {
  const uint32_t now = millis();
  if ((now - markButtonEdgeAt) > 50) markButtonDownAt = now ? now : 1;
  markButtonEdgeAt = now;
}

// Watches the pins and remembers what the press meant. Also called from
// serviceCore(), so a press during a long job (a block of the full record, a
// log dump) is seen; nothing is done about it there.
static ButtonState markButton;
static uint8_t     markButtonEvent = BTN_NONE;
static void markButtonSample(uint32_t now) {
  static const ButtonTimes times{MARK_DEBOUNCE_MS, MARK_LONG_PRESS_MS, MULTI_TAP_GAP_MS, ROAD_HOLD_MS, ROAD_WINDOW_MS};
  const bool raw = (digitalRead(MARK_BUTTON_PIN) == LOW) || (digitalRead(BOOT_BUTTON_PIN) == LOW);
  bool roadOk = false;
#if WEB_UI
  roadOk = !maintActive && roadWindowOpen(now);
#endif
  const ButtonEvent e = buttonStep(markButton, times, raw, now, roadOk, markButtonDownAt);
  if (e != BTN_NONE) markButtonEvent = e;
}

// From loop() only: acts on the press (a mark is a long job itself).
static void markButtonTick(uint32_t now) {
  markButtonSample(now);
  const uint8_t e = markButtonEvent;
  markButtonEvent = BTN_NONE;
  switch (e) {
    case BTN_POLICE:  takeMark(now, /*sawNothing=*/false); break;
    case BTN_NOTHING: takeMark(now, /*sawNothing=*/true);  break;
    case BTN_MUTE:    toggleMute(now);                     break;
#if WEB_UI
    case BTN_ROAD:    roadEnter(now);                      break;
#endif
    default: break;
  }
}

#endif  // ENABLE_MARK_LOG

// ============================================================
// PROMISCUOUS HANDLER (Wi-Fi Task Context)
// ============================================================

static bool fillHeaderEvent(HeaderEvent& event, const uint8_t* payload,
                            uint16_t sigLen, wifi_promiscuous_pkt_type_t type,
                            int8_t rssi, uint8_t channel) {
  if (!payload || sigLen < 24) return false;

  memset(&event, 0, sizeof(event));
  memcpy(event.addr1, payload + 4, 6);
  memcpy(event.addr2, payload + 10, 6);
  memcpy(event.addr3, payload + 16, 6);

  event.rssi      = rssi;
  event.channel   = channel;
  event.frameType = static_cast<uint8_t>(type);
  event.subtype   = static_cast<uint8_t>((payload[0] & 0xF0) >> 4);
  event.dsFlags   = static_cast<uint8_t>(payload[1] & 0x03);

  if (type == WIFI_PKT_DATA && event.dsFlags == 0x03) {
    if (sigLen < 30) return false;
    memcpy(event.addr4, payload + 24, 6);
    event.hasAddr4 = true;
  }

  return true;
}

static bool headerHasTargetPrefix(const HeaderEvent& event) {
  if (matchEligiblePrefixMac(event.addr2)) return true; // RF transmitter / TA
  if (matchEligiblePrefixMac(event.addr1)) return true; // receiver / RA
  if (matchEligiblePrefixMac(event.addr3)) return true; // BSSID, DA, or SA by DS bits
  if (event.hasAddr4 && matchEligiblePrefixMac(event.addr4)) return true; // WDS SA
  return false;
}

static void recordIeStatistics(uint8_t subtype, size_t avail, const IeParseResult& parsed) {
  int subIdx = -1;
  if (subtype == 0x04)      subIdx = 0;
  else if (subtype == 0x05) subIdx = 1;
  else if (subtype == 0x08) subIdx = 2;

  if (subIdx >= 0) {
    const uint16_t len = static_cast<uint16_t>(min(avail, static_cast<size_t>(0xFFFF)));
    if (len > maxIeObserved[subIdx]) maxIeObserved[subIdx] = len;
    int bucket = 5;
    if      (len <= 128) bucket = 0;
    else if (len <= 160) bucket = 1;
    else if (len <= 192) bucket = 2;
    else if (len <= 224) bucket = 3;
    else if (len <= 255) bucket = 4;
    bump(ieDistribution[subIdx][bucket]);
  }

  if (parsed.ssidIeSeen) bump(ssidIeSeenFrames);
  if (parsed.wildcardSsid) {
    bump(wildcardSsidFrames);
    if (subtype == 0x04) bump(wildcardProbeFrames);
  }

  if (parsed.wpsStart >= 0) {
    bump(wpsHitsCaptured);
    if (static_cast<uint16_t>(parsed.wpsStart) > maxWpsStartObserved) {
      maxWpsStartObserved = static_cast<uint16_t>(parsed.wpsStart);
    }
    if (static_cast<uint16_t>(parsed.wpsEnd) > maxWpsEndObserved) {
      maxWpsEndObserved = static_cast<uint16_t>(parsed.wpsEnd);
    }
  }
}

// One received frame, from this board's own radio (the Wi-Fi task) or from
// the 5 GHz board (the link task, fromLink): the same matching for both. The
// two callers never share state: each has its own event buffer and throttle,
// and only this board's own frames feed the sniffer watchdog and the home
// network detection (the 5 GHz board's channels are not ones this one joins).
static void wifiCapture(const uint8_t* payload, uint16_t sigLen, wifi_promiscuous_pkt_type_t type,
                        int8_t rssi, uint8_t channel, bool fromLink) {
  // Early RSSI gating: drop fringe/distant frames before parsing headers or copying IEs
  if (ENABLE_CAPTURE_RSSI_FLOOR && rssi < CAPTURE_RSSI_MIN) {
    return;
  }
  if (!payload || sigLen < 24) return;

#if ENABLE_LINK
  ObsThrottle* const throttle = fromLink ? &linkWifiObsThrottle : &wifiObsThrottle;
  ObsThrottle& capThrottle    = fromLink ? linkWifiCapThrottle : wifiCapThrottle;
  if (fromLink) bump(linkWifiFrames);
  else
#else
  ObsThrottle* const throttle = &wifiObsThrottle;
  ObsThrottle& capThrottle    = wifiCapThrottle;
#endif
  bump(wifiFramesSeen);     // proof of life for the sniffer watchdog

  HeaderEvent header{};
  if (!fillHeaderEvent(header, payload, sigLen, type, rssi, channel)) {
    return;
  }

  const bool prefixHit = headerHasTargetPrefix(header) ||
      (type == WIFI_PKT_MGMT && (header.subtype == 0x08 || header.subtype == 0x05) &&
       matchDerivedApPrefix(header.addr2));
  // Not a static signature, but a known police unit or a device alerting now:
  // its data and other frames are wanted too (presence, signal strength).
  const bool watched = !prefixHit && !isGroupMac(header.addr2) && watchListHas(header.addr2);
  // A join request to a router's extra network on a derived address, or to a
  // router that is alerting now: loop() takes a hidden router's name from it.
  // Nothing here looked at the address it is sent to, so it was dropped.
  const bool joinToTracked = joinToDerivedAp(type == WIFI_PKT_MGMT, header.subtype, header.addr3) ||
      (type == WIFI_PKT_MGMT && (header.subtype == 0x00 || header.subtype == 0x02) &&
       !isGroupMac(header.addr3) && watchListHas(header.addr3));
  const uint32_t nowMs = millis();

  if (type == WIFI_PKT_MGMT) {
    // Association (0x00) / reassociation (0x02) requests: a device joining a
    // network names it in the clear - even a hidden one - like a probe does.
    const bool needsIePayload = (header.subtype == 0x04 ||
                                 header.subtype == 0x05 ||
                                 header.subtype == 0x08 ||
                                 header.subtype == 0x00 ||
                                 header.subtype == 0x02);

    if (needsIePayload) {
      const size_t offset = (header.subtype == 0x04) ? 24       // probe request: elements at once
                          : (header.subtype == 0x00) ? 28       // + capability, listen interval
                          : (header.subtype == 0x02) ? 34       // + current AP address
                          : 36;                                 // beacon / probe response
      if (sigLen < offset) return;

      const size_t avail  = static_cast<size_t>(sigLen) - offset;
      const size_t capLen = min(avail, RAW_IE_CAPTURE_MAX);

      // Decide here, in the Wi-Fi task, whether this frame is worth queueing.
      // v1 copied every beacon it heard (556 bytes each), which overflowed the
      // queue in busy areas and dropped frames at random - targets included.
      IeParseResult parsed{};
      parseRawIEsSingle(payload + offset, capLen, parsed);

      observeWifiFrame(header, reinterpret_cast<const uint8_t*>(parsed.ssid), parsed.ssidLen,
                       payload + offset, capLen, throttle, capLen == avail);

#if HOME_SYNC
      // Is this my home network's beacon? (exact name, optional router address)
      if (!fromLink && header.subtype == 0x08 && parsed.ssidLen == sizeof(HOME_WIFI_SSID) - 1 &&
          memcmp(parsed.ssid, HOME_WIFI_SSID, parsed.ssidLen) == 0 && header.rssi >= HOME_MIN_RSSI) {
        bool bssidOk = true;
        if (homeBssidFilter) {                // optional list of the home access points
          bssidOk = false;
          for (uint8_t i = 0; i < homeBssidCount && !bssidOk; ++i)
            bssidOk = (memcmp(homeBssidList[i], header.addr2, 6) == 0);
        }
        if (bssidOk) {
          homeBeaconRssi = header.rssi;
          bump(homeBeaconCount);
          // Keep the strongest; forget it after 5 s so a fading one is replaced.
          // The hop channel can hear a neighbour channel faintly, but the
          // strongest copy is on the real one (and the join falls back anyway).
          const uint32_t t = millis();
          portENTER_CRITICAL(&homeBestMux);
          if (header.rssi > homeBestRssi || (t - homeBestAt) > 5000UL) {
            memcpy(const_cast<uint8_t*>(homeBestBssid), header.addr2, 6);
            homeBestChannel = header.channel;
            homeBestRssi    = header.rssi;
            homeBestAt      = t;
          }
          portEXIT_CRITICAL(&homeBestMux);
        }
      }
#endif

      bool ssidHit = false;
      bool ignoredSsid = false;
      if (parsed.ssidLen > 0) {
        normalizeStringUpper(parsed.ssid);
        ssidHit = (classifySsid(parsed.ssid, ignoredSsid) != nullptr);
      }

      bump(mgmtFramesSeen);
      recordIeStatistics(header.subtype, avail, parsed);
      if (avail > RAW_IE_CAPTURE_MAX) bump(ieFramesOverCaptureLimit);

      // Ignored (Fire/EMS/transit) networks always go through to loop(), even
      // from an address we do not track: multi-SSID routers send them from a
      // derived BSSID (02:30:44:... next to the Cradlepoint 00:30:44:...), and
      // silencing that one silences its sibling radios too.
      const bool fleetOnly = ignoredSsid && !prefixHit && !ssidHit && !watched &&
                             !parsed.remoteId && parsed.wpsMatch == nullptr;
      if (!prefixHit && !ssidHit && !ignoredSsid && !watched && !joinToTracked && !parsed.remoteId &&
          parsed.wpsMatch == nullptr) {
        bump(mgmtFramesFiltered);
        return;
      }
      if (fleetOnly) {
        // A Fire/EMS/transit name and nothing else: loop() uses it only from a
        // beacon / probe response (to silence that router), and once a second is plenty.
        // beacons / probe responses (its router silenced by its own name), and joins (a device
        // naming the network to a router that may hide it, or have a derived address)
        // ... and a search for a fire department's network (the laptop is its own)
        if (!fleetNameFrameWanted(header.subtype, parsed.ssid)) {
          bump(mgmtFramesFiltered);
          return;
        }
        // (not a join request: fleetNameCoalesces, airwatch_sigs.h)
        if (fleetNameCoalesces(header.subtype) &&
            !throttlePass(capThrottle, header.addr2, nowMs, 0xF1EE7000UL, FLEET_COALESCE_MS)) {
          bump(capCoalesced);
          return;
        }
      } else if (watched && !prefixHit && !ssidHit && !ignoredSsid && !parsed.remoteId && parsed.wpsMatch == nullptr) {
        // On the watch list only: no name evidence in it, so the same coalescing as header frames.
        // (not a join request to a tracked router: watchedOnlyCoalesces, airwatch_sigs.h)
        if (watchedOnlyCoalesces(joinToTracked) &&
            !throttlePass(capThrottle, header.addr2, nowMs, frameSalt(header), HDR_COALESCE_MS)) {
          bump(capCoalesced);
          return;
        }
        bump(watchHits);
      }

      // Static: each caller (the Wi-Fi task, the link task) handles one frame
      // at a time, so its event does not need to live on that task's stack.
      static MgmtIeEvent wifiEvent, linkEvent;
      MgmtIeEvent& event = fromLink ? linkEvent : wifiEvent;
      event.header = header;
      event.ieAvailableLen = static_cast<uint16_t>(min(avail, static_cast<size_t>(0xFFFF)));
      event.ieLen = static_cast<uint16_t>(capLen);
      if (event.ieLen > 0) {
        memcpy(event.ieData, payload + offset, event.ieLen);
      }

      bump(selectedFrames);
      bump(selectedMgmtIeFrames);
      if (!mgmtIeQueue || xQueueSend(mgmtIeQueue, &event, 0) != pdTRUE) {
        bump(totalDrops);
        bump(mgmtIeDrops);
      }
      return;
    }
  }

  observeWifiFrame(header, nullptr, 0, nullptr, 0, throttle);

  if (!prefixHit && !watched) return;
  // Header / data frames carry no names: once per HDR_COALESCE_MS for the
  // same transmitter and receiver (the first one always goes through).
  if (!throttlePass(capThrottle, header.addr2, nowMs, frameSalt(header), HDR_COALESCE_MS)) {
    bump(capCoalesced);
    return;
  }
  if (watched) bump(watchHits);

  bump(selectedFrames);
  bump(selectedHeaderFrames);
  if (xQueueSend(headerQueue, &header, 0) != pdTRUE) {
    bump(totalDrops);
    bump(headerDrops);
  }
}

void wifi_promiscuous_handler(void* buf, wifi_promiscuous_pkt_type_t type) {
  if (type != WIFI_PKT_MGMT && type != WIFI_PKT_DATA) return;
  const wifi_promiscuous_pkt_t* pkt = reinterpret_cast<wifi_promiscuous_pkt_t*>(buf);
  if (!pkt || pkt->rx_ctrl.rx_state != 0 || pkt->rx_ctrl.sig_len < 24) return;
  wifiCapture(pkt->payload, pkt->rx_ctrl.sig_len, type, pkt->rx_ctrl.rssi, pkt->rx_ctrl.channel, false);
}

// ============================================================
// WI-FI EVIDENCE EVALUATION (loop context)
// ============================================================

static inline void considerLabel(Sighting& s, const char* label, uint8_t rank) {
  if (label && rank > s.labelRank) {
    s.label     = label;
    s.labelRank = rank;
  }
}

// The target's address appeared as a receiver / BSSID / WDS source: something
// nearby is talking to it even though we did not hear it transmit.
static void reportEcho(const uint8_t mac[6], const MacPrefixTarget* prefixMatch,
                       const HeaderEvent& event, uint32_t now) {
  Sighting s{};
  memcpy(s.mac, mac, 6);
  s.src     = SRC_WIFI;
  s.viaEcho = true;
  s.hasRssi = false;           // RSSI belongs to the transmitter, not to this address
  s.rssi    = event.rssi;
  s.channel = event.channel;
  s.reasons = REASON_ECHO;
  if (prefixMatch->category == CAT_HIGH_CONF) {
    s.tier     = TIER_LOW;     // traffic addressed to a police-specific device
    s.reasons |= REASON_PREFIX_HIGH;
  } else {
    s.tier     = TIER_ECHO;
    s.reasons |= REASON_PREFIX_LOW;
  }
  if (event.frameType == WIFI_PKT_DATA) s.reasons |= REASON_DATA_FRAME;
  s.quiet = isQuietMac(mac, false);   // a reviewed fixed router: silent here too
  s.fire  = prefixMatch->category != CAT_HIGH_CONF && fireAsks(fireAskers, FIRE_ASKERS, mac);
  considerLabel(s, prefixMatch->label, LABEL_RANK_ECHO);
  if (isKnownUnit(mac)) {             // confirmed before: POLICE wherever it is heard, as an echo too
    s.tier  = TIER_HIGH;
    s.quiet = false;
    considerLabel(s, KNOWN_UNIT_LABEL, LABEL_RANK_KNOWN);
  }
  noteSighting(s, now);
}

// "V300-" from a Shenzhen Phaten address is a consumer dashcam, not a
// WatchGuard V300: three of them so far (8C:BD:37 parked near where drives
// start; 04:4A:69 twice, passing at 51 and 74 mph), none at a police mark.
// Quiet (silent, still logged and journaled); V300- from anyone else alerts.
// All nine of Shenzhen Phaten's address blocks (IEEE registry, Dec 2026): a
// tenth V300 alert, on drive 272, came from CC:B8:5E, one of the seven missing.
static const uint32_t V300_DASHCAM_OUIS[] = { 0x044A69, 0x0CC119, 0x10B06E, 0x2C0547, 0x34A6EF,
                                              0x8CBD37, 0xB0FC4B, 0xBCFD0C, 0xCCB85E };

// A Sony TV's Wi-Fi Direct network ("DIRECT-xx-BRAVIA"): Sony uses WNC Wi-Fi
// modules, so its address matches "Axon? (WNC)". Quiet (still logged) when
// the name says BRAVIA; every other WNC device, DIRECT- names included,
// alerts as before (drive 228, Dec 2026).
static bool sonyTvWnc(const MacPrefixTarget* p, const char* ssidText) {
  return p && ssidText && strcmp(p->label, "Axon? (WNC)") == 0 && strcasestr(ssidText, "BRAVIA") != nullptr;
}

static bool dashcamV300(const uint8_t mac[6], const SSIDTarget* t) {
  if (!t || strcmp(t->pattern, "V300-") != 0) return false;
  const uint32_t oui = (static_cast<uint32_t>(mac[0]) << 16) | (static_cast<uint32_t>(mac[1]) << 8) | mac[2];
  for (uint32_t o : V300_DASHCAM_OUIS)
    if (o == oui) return true;
  return false;
}

static void evaluateAddressEvidence(const HeaderEvent& event,
                                    const SSIDTarget* ssidMatch, size_t matchedSsidIdx,
                                    bool isIgnoredSsid, bool isQuietSsid,
                                    const WPSTarget* wpsMatch, size_t matchedWpsIdx,
                                    bool isWildcardProbe,
                                    const char* ssidText,
                                    uint32_t now, bool isRemoteId = false,
                                    const char* wpsText = nullptr) {
  size_t matchedPrefixIdx2 = 0;
  const MacPrefixTarget* prefixMatch2 = matchEligiblePrefixMac(event.addr2, &matchedPrefixIdx2);
  if (!prefixMatch2 && event.frameType == WIFI_PKT_MGMT && (event.subtype == 0x08 || event.subtype == 0x05))
    prefixMatch2 = matchDerivedApPrefix(event.addr2, &matchedPrefixIdx2);   // a router's extra network

  size_t matchedPrefixIdx1 = 0;
  const MacPrefixTarget* prefixMatch1 = matchEligiblePrefixMac(event.addr1, &matchedPrefixIdx1);

  size_t matchedPrefixIdx3 = 0;
  const MacPrefixTarget* prefixMatch3 = matchEligiblePrefixMac(event.addr3, &matchedPrefixIdx3);

  size_t matchedPrefixIdx4 = 0;
  const MacPrefixTarget* prefixMatch4 = event.hasAddr4
      ? matchEligiblePrefixMac(event.addr4, &matchedPrefixIdx4)
      : nullptr;

  const bool ssidHigh = ssidMatch && ssidMatch->category == CAT_HIGH_CONF;

  // If this is a beacon or probe response for an ignored SSID (e.g. "HenricoFire"),
  // suppress the AP's MAC so its generic router OUI (Cradlepoint/Sierra/Peplink)
  // does not trigger LOW/ECHO alerts on data or management frames.
  // A device JOINING a fleet network (association request: the network's name in
  // the clear, addressed to its router) says the same about that router, also one
  // that hides its name in its beacons: both are silenced the same way.
  const bool joinFrame = event.frameType == WIFI_PKT_MGMT && (event.subtype == 0x00 || event.subtype == 0x02);
  // Which fleet the name says: the label the silenced devices get.
  const char* fleetLabel = FLEET_EMERGENCY;
  if (isIgnoredSsid && ssidText && ssidText[0]) {
    char up[AIRWATCH_FLEET_SSID_MAX + 1];
    strncpy(up, ssidText, sizeof(up) - 1);
    up[sizeof(up) - 1] = '\0';
    normalizeStringUpper(up);
    fleetLabel = ignoredSsidLabel(up);
  }
  // A device searching for (or joining) a fire department's network, or a police
  // agency's: noted before anything below, so this frame counts too.
  if (event.frameType == WIFI_PKT_MGMT && (event.subtype == 0x04 || joinFrame) && ssidText && ssidText[0]) {
    if (ssidBeatsFleet(ssidMatch)) {
      noteFireAsker(event.addr2, /*agency=*/true, now);
    } else if (isIgnoredSsid) {
      char up[AIRWATCH_FLEET_SSID_MAX + 1];
      strncpy(up, ssidText, sizeof(up) - 1);
      up[sizeof(up) - 1] = '\0';
      normalizeStringUpper(up);
      if (isFireSearchName(up)) noteFireAsker(event.addr2, /*agency=*/false, now);
    }
  }
  if (isIgnoredSsid && joinFrame && !isGroupMac(event.addr3) && !macMatches(event.addr3, event.addr2)) {
    const bool hasHighHardware =
        (prefixMatch2 && prefixMatch2->category == CAT_HIGH_CONF) ||
        (prefixMatch3 && prefixMatch3->category == CAT_HIGH_CONF) ||
        (wpsMatch && wpsMatch->category == CAT_HIGH_CONF) ||
        isKnownUnit(event.addr2) || isKnownUnit(event.addr3);
    if (!hasHighHardware) {
      suppressDevice(event.addr3, fleetLabel, event, nullptr,
                     REASON_FLEET_SSID | (prefixMatch3 ? REASON_PREFIX_LOW : 0), now);
      if (prefixMatch2 || wpsMatch)
        suppressDevice(event.addr2, fleetLabel, event, nullptr, prefixMatch2 ? REASON_PREFIX_LOW : 0, now);
      return;
    }
  }
  if (isIgnoredSsid && event.frameType == WIFI_PKT_MGMT &&
      (event.subtype == 0x08 || event.subtype == 0x05)) {
    const bool hasHighHardware =
        (prefixMatch2 && prefixMatch2->category == CAT_HIGH_CONF) ||
        (wpsMatch && wpsMatch->category == CAT_HIGH_CONF);
    if (!hasHighHardware) {
      const uint16_t why = REASON_FLEET_SSID | (prefixMatch2 ? REASON_PREFIX_LOW : 0) |
                           (wpsMatch ? REASON_WPS_LOW : 0);
      suppressDevice(event.addr2, fleetLabel, event, ssidText, why, now);
      if (!macMatches(event.addr3, event.addr2)) {
        suppressDevice(event.addr3, fleetLabel, event, nullptr, REASON_FLEET_SSID, now);
      }
      return;
    }
  }

  // Traffic to, from or through a router that is already silenced as a
  // non-police fleet (or through one of its sibling radios): the laptops,
  // cameras and extra SSIDs riding on a fire truck's router are not police
  // either. Silence them too - unless something in the frame is HIGH.
  // A router that gives its own network name here, and not a fleet's, is not
  // silenced for a serial number next to a fleet router's, and one silenced
  // that way before it gave its name is let go (fleetTie, airwatch_sigs.h).
  // A derived (locally administered) address next to one is an extra network,
  // not another router's serial number: silenced whatever its name, as before.
  const bool namesItself = event.frameType == WIFI_PKT_MGMT && (event.subtype == 0x08 || event.subtype == 0x05) &&
                           !isIgnoredSsid && ssidIsAName(ssidText);
  // The surest tie of the frame's three addresses counts (fleetRider, airwatch_track.h).
  FleetTie riderTie = FLEET_TIE_NONE;
  const int riderSlot = fleetRider(deviceCache, DEVICE_CACHE_SIZE, event.addr2, event.addr1, event.addr3, now,
                                   ENCOUNTER_GAP_MS, namesItself, &riderTie, static_cast<uint8_t>(TIER_HIGH));
  const char* riderLabel = nullptr;
  if (riderSlot >= 0) riderLabel = deviceCache[riderSlot].label ? deviceCache[riderSlot].label : FLEET_EMERGENCY;
  if (!riderLabel && namesItself) liftNeighbourSilence(event.addr2, now);
  if (riderLabel) {
    const bool anyHigh =
        (prefixMatch2 && prefixMatch2->category == CAT_HIGH_CONF) ||
        (prefixMatch1 && prefixMatch1->category == CAT_HIGH_CONF) ||
        (prefixMatch3 && prefixMatch3->category == CAT_HIGH_CONF) ||
        (prefixMatch4 && prefixMatch4->category == CAT_HIGH_CONF) ||
        ssidHigh ||
        (wpsMatch     && wpsMatch->category     == CAT_HIGH_CONF) ||
        // a confirmed police unit is never silenced by a fleet router it talks through
        isKnownUnit(event.addr2) || (prefixMatch1 && isKnownUnit(event.addr1)) ||
        (prefixMatch3 && isKnownUnit(event.addr3));
    // Only a data frame or a join request shows that its two ends use one
    // network, and only a fleet's router passes its silence on, not what rides
    // on one. Any frame and any silenced device used to count, so one probe
    // response from a school's access point silenced a patrol car's laptop,
    // the laptop then silenced its own router, and an answer sent to a
    // scanning fire engine's router silenced its sender (fleetFrameRule,
    // airwatch_sigs.h). A frame that silences nobody is judged like any other,
    // below.
    const bool tieFrame = event.frameType == WIFI_PKT_DATA || joinFrame;
    // The sender counts as the fleet's router by its own tie only, and a frame
    // that silences its sender alone silences it by that tie (fleetFrame,
    // airwatch_track.h): a serial-number neighbour stays one, to be let go
    // when it gives its name.
    FleetTie senderTie = FLEET_TIE_NONE;
    const FleetFrame rides = anyHigh ? FLEET_FRAME_NONE
                                     : fleetFrame(deviceCache, DEVICE_CACHE_SIZE, event.addr2, event.addr1,
                                                  event.addr3, tieFrame, namesItself, now, ENCOUNTER_GAP_MS,
                                                  &senderTie);
    if (rides == FLEET_FRAME_SENDER) {
      // The fleet router's own beacon or scan answer: it stays silenced, and
      // nothing it is addressed to is.
      if (prefixMatch2 || ssidMatch || wpsMatch)
        suppressDevice(event.addr2, riderLabel, event,
                       (event.frameType == WIFI_PKT_MGMT && (event.subtype == 0x08 || event.subtype == 0x05))
                           ? ssidText : nullptr,
                       prefixMatch2 ? REASON_PREFIX_LOW : 0, now, senderTie);
      return;
    }
    if (rides == FLEET_FRAME_ALL) {
      // Rides on a silenced router: not its own fleet name, so no FLEET_SSID.
      const bool ownName = (event.frameType == WIFI_PKT_MGMT &&
                            (event.subtype == 0x08 || event.subtype == 0x05));
      // Each address by the frame's tie, but one that has given its own name
      // by its own tie only, which may be none (fleetRideTie, airwatch_track.h):
      // a guess about one address of the frame does not silence a named router
      // at another.
      const FleetTie tie2 = fleetRideTie(deviceCache, DEVICE_CACHE_SIZE, event.addr2, riderTie, namesItself, now,
                                         ENCOUNTER_GAP_MS, static_cast<uint8_t>(TIER_HIGH));
      if ((prefixMatch2 || ssidMatch || wpsMatch) && tie2 != FLEET_TIE_NONE)
        suppressDevice(event.addr2, riderLabel, event, ownName ? ssidText : nullptr,
                       prefixMatch2 ? REASON_PREFIX_LOW : 0, now, tie2);
      const auto rideAlong = [&](const uint8_t* mac) {
        const FleetTie t = fleetRideTie(deviceCache, DEVICE_CACHE_SIZE, mac, riderTie, false, now, ENCOUNTER_GAP_MS,
                                        static_cast<uint8_t>(TIER_HIGH));
        if (t != FLEET_TIE_NONE)
          suppressDevice(mac, riderLabel, event, nullptr, REASON_PREFIX_LOW | REASON_ECHO, now, t);
      };
      if (prefixMatch1) rideAlong(event.addr1);
      if (prefixMatch3) rideAlong(event.addr3);
      if (prefixMatch4) rideAlong(event.addr4);
      return;
    }
  }

  // A tracked router that hides its name in its beacons: a device joining it says
  // the name (addressed to the router), so the alert and journal can show it.
  if (joinFrame && ssidText && ssidText[0] && !isGroupMac(event.addr3) && !macMatches(event.addr3, event.addr2)) {
    for (size_t i = 0; i < DEVICE_CACHE_SIZE; ++i) {
      TrackedDevice& ap = deviceCache[i];
      if (!ap.valid || !macMatches(ap.mac, event.addr3)) continue;
      if (!ap.ssid[0]) {
        strncpy(ap.ssid, ssidText, sizeof(ap.ssid) - 1);
        ap.ssid[sizeof(ap.ssid) - 1] = '\0';
      }
      break;
    }
  }

  if (prefixMatch2) { ++prefixHitsTotal; prefixTargetHits[matchedPrefixIdx2]++; }
  if (prefixMatch1) { ++prefixHitsTotal; prefixTargetHits[matchedPrefixIdx1]++; }
  if (prefixMatch3) { ++prefixHitsTotal; prefixTargetHits[matchedPrefixIdx3]++; }
  if (prefixMatch4) { ++prefixHitsTotal; prefixTargetHits[matchedPrefixIdx4]++; }
  if (ssidMatch)    { ++ssidHitsTotal;   ssidTargetHits[matchedSsidIdx]++; }
  if (wpsMatch)     { ++wpsHitsTotal;    wpsTargetHits[matchedWpsIdx]++; }

  // --- The transmitter itself: one frame is enough. ---
  // With no signature in this frame, a known police unit still counts (POLICE,
  // below), and a device alerting now still gets this sighting for its
  // presence and signal strength - nothing more (presenceOnly).
  const bool anyMatch2   = prefixMatch2 || ssidMatch || wpsMatch || isRemoteId;
  const bool groupAddr2  = isGroupMac(event.addr2);
  const bool knownUnit2  = !groupAddr2 && (anyMatch2 ? isKnownUnit(event.addr2) : isKnownUnitStrict(event.addr2));
  const bool presenceOnly = !anyMatch2 && !knownUnit2 && !groupAddr2 && isLiveAlerting(event.addr2, now);
  if ((anyMatch2 || knownUnit2 || presenceOnly) && !groupAddr2) {
    Sighting s{};
    memcpy(s.mac, event.addr2, 6);
    s.src     = SRC_WIFI;
    s.viaEcho = false;
    s.hasRssi = true;
    s.rssi    = event.rssi;
    s.channel = event.channel;
    s.heardOn = event.heardOn;
    s.ssidSeen = (event.frameType == WIFI_PKT_MGMT &&
                  (event.subtype == 0x08 || event.subtype == 0x05));
    // An LE site (a State Police office's own Wi-Fi): a POLICE match on its
    // network NAME alone is silenced at that spot, at the owner's request -
    // never its address, WPS or anything else heard there, and the same name
    // anywhere else alerts as usual.
    const bool atSite = ssidHigh && ssidMatch && ssidMatch->category == CAT_HIGH_CONF &&
                        !(prefixMatch2 && prefixMatch2->category == CAT_HIGH_CONF) &&
                        !(wpsMatch && wpsMatch->category == CAT_HIGH_CONF) &&
                        isQuietMac(event.addr2, true);
    s.site     = atSite;
    s.quiet    = (isQuietSsid && s.ssidSeen) || isQuietMac(event.addr2, false) || atSite ||
                 dashcamV300(event.addr2, ssidMatch) || (s.ssidSeen && sonyTvWnc(prefixMatch2, ssidText));
    s.fire     = fireAsks(fireAskers, FIRE_ASKERS, event.addr2);   // the fire department's laptop: MAYBE stays silent
    s.ssid     = s.ssidSeen ? ssidText : nullptr;   // its own name, not one it is asking for
    // The name it asked for, or joined (association / reassociation request): the
    // journal's asked= says which name made it alert.
    s.asked    = (event.frameType == WIFI_PKT_MGMT && (event.subtype == 0x04 || joinFrame) && ssidText && ssidText[0])
                     ? ssidText : nullptr;
    s.wps      = wpsMatch ? wpsText : nullptr;

    bool high = false;
    bool low  = false;    // otherwise only MINOR evidence (drone): one tick
    if (prefixMatch2) {
      if (prefixMatch2->category == CAT_HIGH_CONF) {
        high = true;
        s.reasons |= REASON_PREFIX_HIGH;
        considerLabel(s, prefixMatch2->label, LABEL_RANK_HIGH_PRF);
      } else if (prefixMatch2->category == CAT_MINOR) {
        s.reasons |= REASON_PREFIX_LOW | REASON_DRONE;
        considerLabel(s, prefixMatch2->label, LABEL_RANK_ECHO);
      } else {
        low = true;
        s.reasons |= REASON_PREFIX_LOW;
        considerLabel(s, prefixMatch2->label, LABEL_RANK_LOW);
      }
    }
    if (isRemoteId) {
      s.reasons |= REASON_DRONE;
      considerLabel(s, DRONE_LABEL, LABEL_RANK_ECHO);
    }
    if (ssidMatch) {
      // An access point broadcasting "govt" is a building's network, not a laptop.
      const char* ssidLabel = (s.ssidSeen && strcmp(ssidMatch->pattern, "GOVT") == 0)
                                  ? "Govt network" : ssidMatch->label;
      if (ssidHigh && !atSite) {
        high = true;
        s.reasons |= REASON_SSID_HIGH;
        considerLabel(s, ssidLabel, LABEL_RANK_HIGH_SSID);
      } else {
        low = true;
        s.reasons |= REASON_SSID_LOW;
        considerLabel(s, ssidLabel, LABEL_RANK_LOW_NAME);   // "GRTC/Henrico unit" beats "Cradlepoint GW"
      }
      if (event.frameType == WIFI_PKT_MGMT &&
          (event.subtype == 0x04 || event.subtype == 0x00 || event.subtype == 0x02)) {
        s.reasons |= REASON_DIRECTED_PROBE;   // a client asking for (or joining) a target network
      }
    }
    if (wpsMatch) {
      if (wpsMatch->category == CAT_HIGH_CONF) {
        high = true;
        s.reasons |= REASON_WPS_HIGH;
        considerLabel(s, wpsMatch->label, LABEL_RANK_HIGH_WPS);
      } else {
        low = true;
        s.reasons |= REASON_WPS_LOW;
        considerLabel(s, wpsMatch->label, LABEL_RANK_LOW_NAME);
      }
    }
    if (isWildcardProbe && prefixMatch2)  s.reasons |= REASON_WILDCARD_PROBE;
    if (event.frameType == WIFI_PKT_DATA) s.reasons |= REASON_DATA_FRAME;

    if (knownUnit2) {                        // confirmed before: POLICE, whatever matched
      high = true;
      s.quiet = false;
      considerLabel(s, KNOWN_UNIT_LABEL, LABEL_RANK_KNOWN);
    }
    s.tier = high ? TIER_HIGH : low ? TIER_LOW : TIER_ECHO;
    if (presenceOnly) {                     // keeps it present; its tier, reasons and names stay what earned it
      s.tier    = TIER_NONE;
      s.reasons = 0;
      s.asked   = nullptr;
      s.wps     = nullptr;
      s.label   = nullptr;
    }
    noteSighting(s, now);
  }

  // --- Target addresses that appear as receiver / BSSID / WDS source. ---
  if (prefixMatch1 && !macMatches(event.addr1, event.addr2)) {
    reportEcho(event.addr1, prefixMatch1, event, now);
  }

  if (prefixMatch3 &&
      !macMatches(event.addr3, event.addr2) &&
      !macMatches(event.addr3, event.addr1)) {
    reportEcho(event.addr3, prefixMatch3, event, now);
  }

  if (prefixMatch4 &&
      !macMatches(event.addr4, event.addr2) &&
      !macMatches(event.addr4, event.addr1) &&
      !macMatches(event.addr4, event.addr3)) {
    reportEcho(event.addr4, prefixMatch4, event, now);
  }
}

static void evaluateHeaderEvent(const HeaderEvent& event, uint32_t now) {
  evaluateAddressEvidence(event, nullptr, 0, /*isIgnoredSsid=*/false, /*isQuietSsid=*/false,
                          nullptr, 0, /*isWildcardProbe=*/false, /*ssidText=*/nullptr, now);
}

static void evaluateMgmtIeEvent(const MgmtIeEvent& event, uint32_t now) {
  HeaderEvent header = event.header;

  IeParseResult parsed{};
  bool usedFcsTrim = false;
  if (event.ieLen > 0) {
    const bool allowFcsTrim = (event.ieAvailableLen == event.ieLen);
    parseRawIEsFlexible(event.ieData, event.ieLen, allowFcsTrim,
                        parsed, usedFcsTrim);

    if (usedFcsTrim) ++fcsTrimmedIeFrames;
    if (!parsed.structurallyComplete) ++malformedIeFrames;
  }

  // A beacon / probe response says which channel its network is on (DS
  // element). On 2.4 GHz the radio also decodes neighbouring channels, so the
  // tuned channel can be wrong: record the network's own one, which is what
  // the journal, the logs and any channel-plan tuning need.
  if ((header.subtype == 0x08 || header.subtype == 0x05) && header.frameType == WIFI_PKT_MGMT &&
      header.channel >= 1 && header.channel <= 14 && parsed.dsChannel >= 1 && parsed.dsChannel <= 14 &&
      parsed.dsChannel != header.channel) {
    header.heardOn = header.channel;
    header.channel = parsed.dsChannel;
    ++dsChannelCorrected;
  }

  char ssidText[AIRWATCH_MAX_SSID_LEN + 1] = "";     // as broadcast, made printable
  if (parsed.ssidLen > 0) {
    sanitizeText(ssidText, sizeof(ssidText),
                 reinterpret_cast<const uint8_t*>(parsed.ssid), parsed.ssidLen);
    normalizeStringUpper(parsed.ssid);
  }

  bool isIgnoredSsid = false;
  size_t matchedSsidIdx = 0;
  const SSIDTarget* ssidMatch = (parsed.ssidLen > 0)
      ? classifySsid(parsed.ssid, isIgnoredSsid, &matchedSsidIdx)
      : nullptr;

  const bool isWildcardProbe = (header.subtype == 0x04 && parsed.wildcardSsid);
  const bool isQuietSsid = (parsed.ssidLen > 0) && !isIgnoredSsid && matchQuietSSID(parsed.ssid);

  evaluateAddressEvidence(header,
                          ssidMatch, matchedSsidIdx,
                          isIgnoredSsid, isQuietSsid,
                          parsed.wpsMatch, parsed.wpsMatchIdx,
                          isWildcardProbe,
                          ssidText,
                          now, parsed.remoteId && header.subtype == 0x08,
                          parsed.wpsText);
}

// ============================================================
// BLUETOOTH LE PASSIVE SCAN
// ============================================================

static void evaluateBleEvent(const BleEvent& event, uint32_t now) {
  // Thread-safe hit counter updates in loop() context
  if (event.prefixIdx < NUM_PREFIX_TARGETS) {
    ++prefixHitsTotal;
    prefixTargetHits[event.prefixIdx]++;
  }
  for (size_t i = 0; i < NUM_BLE_COMPANY_TARGETS; ++i) {
    if (event.companyMask & (1U << i)) bleCompanyTargetHits[i]++;
  }
  for (size_t i = 0; i < NUM_BLE_SERVICE_TARGETS; ++i) {
    if (event.serviceMask & (1U << i)) bleServiceTargetHits[i]++;
  }
  for (size_t i = 0; i < NUM_BLE_NAME_TARGETS; ++i) {
    if (event.nameMask & (1U << i)) bleNameTargetHits[i]++;
  }

  Sighting s{};
  memcpy(s.mac, event.mac, 6);
  s.src       = SRC_BLE;
  s.viaEcho   = false;
  s.hasRssi   = true;
  s.rssi      = event.rssi;
  s.channel   = 0;
  s.reasons   = event.reasons;
  s.label     = event.label;
  s.labelRank = event.labelRank;
  s.tier      = (event.category == CAT_HIGH_CONF) ? TIER_HIGH
              : (event.category == CAT_LOW_CONF)  ? TIER_LOW : TIER_ECHO;
  s.needsSecond = event.soloCompany;
  s.quiet     = isQuietMac(event.mac, false);   // a quiet-list entry for a fixed Bluetooth transmitter (MAYBE only)
  if (isKnownUnit(event.mac)) {              // confirmed before: POLICE, whatever matched
    s.tier        = TIER_HIGH;
    s.needsSecond = false;
    s.label       = KNOWN_UNIT_LABEL;
    s.labelRank   = LABEL_RANK_KNOWN;
  }
  noteSighting(s, now);
}

// Bluetooth is off on purpose (joining home, uploading, updating: uploadPause).
static bool uploadPaused = false;

#if ENABLE_BLE_SCAN

// Folds one signature match into the event being built for this advert.
static inline void bleConsider(BleEvent& ev, bool& matched, const char* label,
                               TargetCategory category, uint16_t reason) {
  const uint8_t rank = (category == CAT_HIGH_CONF) ? LABEL_RANK_HIGH_BLE
                     : (category == CAT_LOW_CONF)  ? LABEL_RANK_LOW : LABEL_RANK_ECHO;
  if (!matched || rank > ev.labelRank) {
    ev.label     = label;
    ev.labelRank = rank;
  }
  // The event starts as MINOR; the strongest signature in the advert wins
  // (lower category value = stronger).
  if (category < ev.category) ev.category = category;
  ev.reasons |= reason;
  matched = true;
}

static inline void bleCheckService(BleEvent& ev, bool& matched, uint16_t uuid16) {
  for (size_t i = 0; i < NUM_BLE_SERVICE_TARGETS; ++i) {
    if (bleServiceTargets[i].uuid16 == uuid16) {
      ev.serviceMask |= static_cast<uint8_t>(1U << i);
      bleConsider(ev, matched, bleServiceTargets[i].label,
                  bleServiceTargets[i].category, REASON_BLE_SERVICE);
    }
  }
}

// One advertisement, heard by this board (the NimBLE host task) or by the
// Bluetooth board (the link task): match and enqueue only. No Serial, no
// audio, no heap, no shared counter mutations. Each caller has its own
// throttle. le = the address least-significant byte first, as NimBLE gives it.
static void bleEvaluateRaw(const uint8_t* le, bool isPublic, int8_t rssiIn,
                           const uint8_t* payloadData, size_t total, bool ext, bool coded,
                           ObsThrottle& throttle) {
  bump(bleAdvertsSeen);
  if (ext) bump(bleExtAdvertsSeen);
  if (coded) bump(bleCodedAdvertsSeen);

  BleEvent ev{};
  for (int i = 0; i < 6; ++i) ev.mac[i] = le[5 - i];
  ev.rssi      = rssiIn;
  ev.category  = CAT_MINOR;
  ev.prefixIdx = 0xFF;
  bool matched = false;

  // For the mark log: first company ID / service UUID / name in this advert.
  Observation obs{};
  memcpy(obs.mac, ev.mac, 6);
  obs.kind = isPublic ? OBS_BLE_PUBLIC : OBS_BLE;
  obs.rssi = ev.rssi;

  // 1) Vendor prefix - only meaningful for public (IEEE-assigned) addresses.
  if (isPublic) {
    size_t idx = 0;
    const MacPrefixTarget* t = matchEligiblePrefixMac(ev.mac, &idx);
    if (t) {
      ev.prefixIdx = static_cast<uint8_t>(idx);
      bleConsider(ev, matched, t->label, t->category,
                  REASON_BLE_ADDR | (t->category == CAT_MINOR ? REASON_DRONE : 0));
    }
  }

  // 2) Walk the advertising payload: [len][type][data...] repeated.
  const uint8_t* const payload = payloadData;
  size_t pos = 0;
  while (pos + 1 < total) {
    const uint8_t fieldLen = payload[pos];
    if (fieldLen == 0 || pos + 1 + fieldLen > total) break;
    const uint8_t  adType = payload[pos + 1];
    const uint8_t* data   = &payload[pos + 2];
    const size_t   dataLen = fieldLen - 1;

    switch (adType) {
      case 0xFF: {   // manufacturer specific data: company ID, little-endian
        if (dataLen >= 2) {
          const uint16_t companyId = static_cast<uint16_t>(data[0] | (data[1] << 8));
          if (!(obs.kind & OBS_HAS_CID)) { obs.bleCompany = companyId; obs.kind |= OBS_HAS_CID; }
          for (size_t i = 0; i < NUM_BLE_COMPANY_TARGETS; ++i) {
            if (bleCompanyTargets[i].companyId == companyId) {
              ev.companyMask |= static_cast<uint8_t>(1U << i);
              bleConsider(ev, matched, bleCompanyTargets[i].label,
                          bleCompanyTargets[i].category, REASON_BLE_COMPANY);
            }
          }
        }
        break;
      }
      case 0x02:     // incomplete list of 16-bit service UUIDs
      case 0x03: {   // complete list of 16-bit service UUIDs
        for (size_t i = 0; i + 1 < dataLen; i += 2) {
          const uint16_t uuid16 = static_cast<uint16_t>(data[i] | (data[i + 1] << 8));
          if (!obs.bleService) obs.bleService = uuid16;
          bleCheckService(ev, matched, uuid16);
        }
        break;
      }
      case 0x16: {   // service data, 16-bit UUID first
        if (dataLen >= 2) {
          const uint16_t uuid16 = static_cast<uint16_t>(data[0] | (data[1] << 8));
          if (!obs.bleService) obs.bleService = uuid16;
          if (uuid16 == BLE_REMOTE_ID_SERVICE && dataLen >= 3 && data[2] == REMOTE_ID_APP_CODE) {
            bump(bleRemoteIdHits);
            bleConsider(ev, matched, DRONE_LABEL, CAT_MINOR, REASON_DRONE);
          }
          bleCheckService(ev, matched, uuid16);
        }
        break;
      }
      // The same 16-bit IDs can also arrive in their long forms: a 32-bit
      // UUID with zero upper half, or a 128-bit UUID on the Bluetooth base
      // (0000xxxx-0000-1000-8000-00805F9B34FB). Axon's are checked there too.
      case 0x04:     // incomplete list of 32-bit service UUIDs
      case 0x05:     // complete list of 32-bit service UUIDs
      case 0x20: {   // service data, 32-bit UUID first
        const size_t step = (adType == 0x20) ? dataLen : 4;
        for (size_t i = 0; i + 4 <= dataLen && step >= 4; i += step) {
          if (data[i + 2] || data[i + 3]) continue;
          const uint16_t uuid16 = static_cast<uint16_t>(data[i] | (data[i + 1] << 8));
          if (!obs.bleService) obs.bleService = uuid16;
          bleCheckService(ev, matched, uuid16);
        }
        break;
      }
      case 0x06:     // incomplete list of 128-bit service UUIDs
      case 0x07:     // complete list of 128-bit service UUIDs
      case 0x21: {   // service data, 128-bit UUID first
        static const uint8_t kBase[12] = {0xFB, 0x34, 0x9B, 0x5F, 0x80, 0x00,
                                          0x00, 0x80, 0x00, 0x10, 0x00, 0x00};
        const size_t step = (adType == 0x21) ? dataLen : 16;
        for (size_t i = 0; i + 16 <= dataLen && step >= 16; i += step) {
          if (memcmp(data + i, kBase, 12) != 0 || data[i + 14] || data[i + 15]) continue;
          const uint16_t uuid16 = static_cast<uint16_t>(data[i + 12] | (data[i + 13] << 8));
          if (!obs.bleService) obs.bleService = uuid16;
          bleCheckService(ev, matched, uuid16);
        }
        break;
      }
      case 0x08:     // shortened local name
      case 0x09: {   // complete local name
        if (!obs.text[0]) sanitizeText(obs.text, sizeof(obs.text), data, dataLen);
        char name[MAX_BLE_NAME_LEN + 1];
        const size_t copyLen = (dataLen > MAX_BLE_NAME_LEN) ? MAX_BLE_NAME_LEN : dataLen;
        memcpy(name, data, copyLen);
        name[copyLen] = '\0';
        normalizeStringUpper(name);
        const uint8_t nameMask = matchBleNameMask(name);
        for (size_t i = 0; i < NUM_BLE_NAME_TARGETS; ++i) {
          if (nameMask & (1U << i)) {
            ev.nameMask |= static_cast<uint8_t>(1U << i);
            bleConsider(ev, matched, bleNameTargets[i].label,
                        bleNameTargets[i].category, REASON_BLE_NAME);
          }
        }
        break;
      }
      default:
        break;
    }
    pos += 1 + static_cast<size_t>(fieldLen);
  }

  // 3) Axon body-camera tag anywhere in the raw advert, forwards or reversed.
  if (total >= 9) {
    const uint8_t* raw = payload;
    for (size_t i = 0; i + 9 <= total; ++i) {
      bool fw = true, bw = true;
      for (size_t k = 0; k < 9 && (fw || bw); ++k) {
        if (raw[i + k] != static_cast<uint8_t>(AXON_BWC_TAG[k]))     fw = false;
        if (raw[i + k] != static_cast<uint8_t>(AXON_BWC_TAG[8 - k])) bw = false;
      }
      if (fw || bw) {
        bump(bleAxonBwcHits);
        bleConsider(ev, matched, AXON_BWC_LABEL, CAT_HIGH_CONF, REASON_BLE_SERVICE);
        break;
      }
    }
  }

  // A HIGH match that rests on the company ID alone (no Axon service, name
  // or address prefix) is the one signature a stray device can fake by
  // accident. It still alerts on the first advert, but as LOW; a second
  // advert makes it HIGH. (A fitness-band service alongside used to keep it
  // LOW for good; removed at the owner's request: POLICE until proven otherwise.)
  if (matched && ev.category == CAT_HIGH_CONF &&
      (ev.reasons & (REASON_BLE_SERVICE | REASON_BLE_NAME)) == 0 &&
      !(ev.prefixIdx != 0xFF && prefixTargets[ev.prefixIdx].category == CAT_HIGH_CONF)) {
    ev.soloCompany = true;
  }

#if ENABLE_MARK_LOG
  obs.detailLen = static_cast<uint8_t>((total < OBS_DETAIL_LEN) ? total : OBS_DETAIL_LEN);
  if (obs.detailLen) memcpy(obs.detail, payload, obs.detailLen);
  bool phoneAdvert = false;
  if (!matched && !isPublic) {
    if (obs.kind & OBS_HAS_CID) {
      for (size_t i = 0; i < NUM_BLE_PHONE_COMPANY_IDS; ++i) {
        if (blePhoneCompanyIds[i] == obs.bleCompany) { phoneAdvert = true; break; }
      }
    }
    for (size_t i = 0; i < NUM_BLE_PHONE_SERVICE_IDS && !phoneAdvert; ++i) {
      if (blePhoneServiceIds[i] == obs.bleService) phoneAdvert = true;
    }
  }
  obs.phone = phoneAdvert;   // kept: marks are complete; only background samples leave phones out
  // A crowd of phones / earbuds / tags must not crowd out everything else: while
  // the queue is over half full (loop() is busy), phone-type adverts wait their
  // turn (counted in phone_shed=). Normally the queue is near empty and every
  // phone is reported once a second like anything else.
  if (phoneAdvert && uxQueueMessagesWaiting(obsQueue) >= obsQueueCap / 2) {
    bump(phoneShed);
  } else if (obsThrottlePass(throttle, obs.mac, millis())) {
    if (xQueueSend(obsQueue, &obs, 0) != pdTRUE) bump(obsDrops);
  }
#endif

  // A known police unit (a public address on the server's list) whose advert this
  // time matches no signature - devices take turns between adverts: it counts
  // all the same (evaluateBleEvent makes it POLICE).
  if (!matched && isPublic && watchListHasUnit(ev.mac)) {
    matched = true;
    ev.category  = CAT_LOW_CONF;
    ev.label     = KNOWN_UNIT_LABEL;
    ev.labelRank = LABEL_RANK_KNOWN;
  }
  if (!matched) return;

  bump(bleMatches);
  // The same address saying the same thing again within BLE_COALESCE_MS, while
  // the queue is half full or more (loop() is held up, by a flash write say):
  // not queued. A camera advertising every 20 ms put some 50 identical events a
  // second into these 24 slots, and a device heard for the first time just then
  // was the one dropped. With room in the queue nothing changes: every repeat
  // still goes through, for the signal strength and the heartbeat.
  const uint32_t sameSalt = 0xB1E00000UL ^ (static_cast<uint32_t>(ev.reasons) << 3) ^ ev.category ^
                            (static_cast<uint32_t>(ev.labelRank) << 20) ^ (ev.soloCompany ? 0x00080000UL : 0UL);
  const bool repeat = !throttlePass(throttle, ev.mac, millis(), sameSalt, BLE_COALESCE_MS);
  if (repeat && uxQueueMessagesWaiting(bleQueue) >= BLE_QUEUE_SIZE / 2) {
    bump(capCoalesced);
    return;
  }
  if (xQueueSend(bleQueue, &ev, 0) != pdTRUE) {
    bump(bleDrops);
  }
}

static void bleEvaluateAdvert(const NimBLEAdvertisedDevice* dev) {
  if (!dev) return;
  const NimBLEAddress& addr = dev->getAddress();
  const uint8_t* le = addr.getVal();          // least-significant byte first
  if (!le) return;
  bool ext = false, coded = false;
#if AIRWATCH_BLE5
  ext   = !dev->isLegacyAdvertisement();
  coded = dev->getPrimaryPhy() == BLE_HCI_LE_PHY_CODED || dev->getSecondaryPhy() == BLE_HCI_LE_PHY_CODED;
#endif
  const std::vector<uint8_t>& payload = dev->getPayload();
  bleEvaluateRaw(le, addr.getType() == BLE_ADDR_PUBLIC, static_cast<int8_t>(dev->getRSSI()),
                 payload.data(), payload.size(), ext, coded, bleObsThrottle);
}

class AirwatchBleCallbacks : public NimBLEScanCallbacks {
  void onResult(const NimBLEAdvertisedDevice* advertisedDevice) override {
    bleEvaluateAdvert(advertisedDevice);
  }
};

AirwatchBleCallbacks bleCallbacks;

// Radio modes and window for the current long-range setting.
static void bleApplyPhy(NimBLEScan* scan) {
#if AIRWATCH_BLE5
  // NimBLE's default with BLE 5 is both modes: set it explicitly.
  scan->setPhy(bleCodedOn ? NimBLEScan::SCAN_ALL : NimBLEScan::SCAN_1M);
  scan->setWindow(bleCodedOn ? BLE_SCAN_WINDOW_CODED_MS : BLE_SCAN_WINDOW_MS);
#else
  scan->setWindow(BLE_SCAN_WINDOW_MS);
#endif
}

static bool bleStartScan() {
  if (uploadPaused) return true;     // off on purpose until uploadResume()
#if ENABLE_LINK
  if (linkBt.covering) return true;  // the Bluetooth board listens full time instead
#endif
  NimBLEScan* scan = NimBLEDevice::getScan();
  if (!scan) return false;
  // duration 0 = scan until stopped; restart=true clears any stale state
  return scan->start(0, false, true);
}

static bool bleBegin() {
  if (!NimBLEDevice::init("")) return false;

  NimBLEScan* scan = NimBLEDevice::getScan();
  if (!scan) return false;

  scan->setScanCallbacks(&bleCallbacks, /*wantDuplicates=*/true);
  scan->setActiveScan(false);                 // passive: never sends SCAN_REQ
  {
    Preferences p;
    if (p.begin("ble", true)) { bleCodedOn = p.getBool("coded", false); p.end(); }
  }
  scan->setInterval(BLE_SCAN_INTERVAL_MS);
  bleApplyPhy(scan);                          // window, and with BLE 5 which radio modes
  scan->setDuplicateFilter(0);                // we want every repeat for RSSI/presence
  scan->setMaxResults(0);                     // callback only; keep no result list
  return bleStartScan();
}

// Restarts the scan if the controller stops it on its own, or if it claims
// to be scanning but has delivered nothing for BLE_STALL_RESTART_MS.
static void bleWatchdog(uint32_t now) {
  static uint32_t lastCheck    = 0;
  static uint32_t lastAdverts  = 0;
  static uint32_t lastProgress = 0;
  if (!bleReady || !timeReached(now, lastCheck + BLE_WATCHDOG_MS)) return;
  // Paused for the home Wi-Fi: "not scanning" is as it should be. This used
  // to restart the scan within 5 s of the pause, so Bluetooth shared the
  // radio with the whole upload and update after all.
  if (uploadPaused) { lastCheck = now; lastProgress = now; return; }
#if ENABLE_LINK
  if (linkBt.covering) { lastCheck = now; lastProgress = now; return; }   // not scanning on purpose
#endif
  lastCheck = now;

  NimBLEScan* scan = NimBLEDevice::getScan();
  if (!scan) return;

  const uint32_t adverts = bleAdvertsSeen;
  if (adverts != lastAdverts) {
    lastAdverts  = adverts;
    lastProgress = now;
  }

  if (!scan->isScanning()) {
    bleStartScan();
    ++bleRestarts;
    lastProgress = now;
  } else if ((now - lastProgress) >= BLE_STALL_RESTART_MS) {
    scan->stop();
    bleStartScan();
    ++bleRestarts;
    lastProgress = now;
  }
}

#endif  // ENABLE_BLE_SCAN

// ============================================================
// BOARD LINK: the Bluetooth and 5 GHz helper boards
// ============================================================
#if ENABLE_LINK
// Link task: reads both helpers' wires and hands what they heard to the same
// matching this board's own radios use. Everything else happens in loop().
static void linkHandle(LinkPeer& peer, const LinkParser& p) {
  if (p.role() != peer.role) return;            // a frame from the other helper: crossed wires (it does not keep this one up)
  peer.lastAt = millis();
  peer.frames = peer.frames + 1;
  const uint8_t* d = p.payload();
  const size_t   n = p.len();
  switch (p.type()) {
    case LINK_HELLO:
      // a version-1 helper's HELLO ends before .chip: taken, with the chip unknown
      if (n >= offsetof(LinkHello, chip)) {
        portENTER_CRITICAL(&linkMux);
        peer.hello.chip = 0;
        memcpy(&peer.hello, d, std::min(n, sizeof(LinkHello)));
        peer.hello.build[sizeof(peer.hello.build) - 1] = '\0';
        peer.helloNew = true;
        peer.helloSeq = peer.helloSeq + 1;
        portEXIT_CRITICAL(&linkMux);
      }
      break;
    case LINK_STATUS:
      // a version-2 helper's STATUS ends before .setup: taken, those read as 0
      if (n >= offsetof(LinkStatus, setup)) {
        portENTER_CRITICAL(&linkMux);
        memset(&peer.status, 0, sizeof(LinkStatus));
        memcpy(&peer.status, d, std::min(n, sizeof(LinkStatus)));
        portEXIT_CRITICAL(&linkMux);
        peer.statusAt = millis();
      }
      break;
#if ENABLE_BLE_SCAN
    case LINK_BLE_ADV:
      if (peer.role == LINK_ROLE_BT && n >= sizeof(LinkBleAdv) && !linkUpdating) {
        LinkBleAdv a;
        memcpy(&a, d, sizeof(a));
        if (sizeof(a) + a.len <= n) {
          bump(linkBleAdverts);
          bleEvaluateRaw(a.addr, a.addrType == 0, a.rssi, d + sizeof(a), a.len,
                         (a.flags & 1) != 0, (a.flags & 2) != 0, linkBleObsThrottle);
        }
      }
      break;
#endif
    case LINK_WIFI_FRAME:
      if (peer.role == LINK_ROLE_C5 && n >= sizeof(LinkWifiHdr) + 24 && !linkUpdating) {
        LinkWifiHdr h;
        memcpy(&h, d, sizeof(h));
        wifiCapture(d + sizeof(h), static_cast<uint16_t>(n - sizeof(h)),
                    h.pktType == 2 ? WIFI_PKT_DATA : WIFI_PKT_MGMT, h.rssi, h.channel, true);
      }
      break;
    case LINK_UPD_REPLY:
      if (n >= sizeof(LinkUpdReply)) {
        portENTER_CRITICAL(&linkMux);
        memcpy(&linkReply, d, sizeof(LinkUpdReply));
        linkReplyFrom = peer.role;
        linkReplySeq = linkReplySeq + 1;
        portEXIT_CRITICAL(&linkMux);
      }
      break;
    default:
      break;
  }
}

static bool linkPoll(HardwareSerial& port, LinkParser& parser, LinkPeer& peer, uint32_t& lastByteAt) {
  static uint8_t chunk[512];                    // link task only
  int avail = port.available();
  if (avail <= 0) {
    // A frame cut off on the wire (the helper restarted in the middle of it):
    // given up after a pause, so what came after it is not held back until
    // another 1,200 bytes have arrived (LinkParser::idle in airwatch_link.h).
    if (parser.midFrame() && millis() - lastByteAt >= LINK_IDLE_MS)
      parser.idle([&peer](const LinkParser& f) { linkHandle(peer, f); });
    return false;
  }
  lastByteAt = millis();
  for (int rounds = 0; avail > 0 && rounds < 16; ++rounds) {
    const size_t got = port.read(chunk, std::min<size_t>(static_cast<size_t>(avail), sizeof(chunk)));
    for (size_t i = 0; i < got; ++i)
      parser.feed(chunk[i], [&peer](const LinkParser& f) { linkHandle(peer, f); });
    avail = port.available();
  }
  return true;
}

static void linkTask(void*) {
  TickType_t lastRest = xTaskGetTickCount();
  uint32_t btByteAt = 0, c5ByteAt = 0;          // millis() of each wire's last bytes
  for (;;) {
    const bool a = linkPoll(Serial0, linkParseBt, linkBt, btByteAt);
    const bool b = linkPoll(Serial2, linkParseC5, linkC5, c5ByteAt);
    // Nothing waiting: rest. Data never stopping: rest anyway every 20 ms, so
    // core 0's idle task (watched by the task watchdog) still runs; the 16 KB
    // receive buffers hold ~80 ms at 2 Mbaud.
    if ((!a && !b) || (xTaskGetTickCount() - lastRest) >= pdMS_TO_TICKS(20)) {
      vTaskDelay(1);
      lastRest = xTaskGetTickCount();
    }
  }
}

// From loop() only (one writer): the frame goes out to both helpers.
static bool linkSend(uint8_t role, uint8_t type, const void* a, size_t aLen,
                     const void* b = nullptr, size_t bLen = 0) {
  static uint8_t out[LINK_MAX_PAYLOAD + LINK_OVERHEAD];
  const size_t n = linkEncode(out, type, role, a, aLen, b, bLen);
  if (!n) return false;
  return Serial2.write(out, n) == n;
}

// Driving fast (GPS): the 5 GHz board then visits the radar channels less often.
// Two limits, so a speed around one does not flip it; no GPS fix: not fast.
static bool linkFastDrive(uint32_t now) {
  static bool fast = false;
  fast = gpsFixFresh(now) && gps.speedMph >= (fast ? LINK_FAST_OFF_MPH : LINK_FAST_ON_MPH);
  return fast;
}

static void linkSendConfig() {
  LinkConfig c{};
  c.flags = (btCodedOn ? LINK_CFG_BT_CODED : 0) | (linkFastDrive(millis()) ? LINK_CFG_FAST : 0);
  c.focus5g = focus5gChannel;
  linkSend(LINK_ROLE_ALL, LINK_CONFIG, &c, sizeof(c));
}

static void linkLoadBad() {
  Preferences p;
  if (!p.begin("link", true)) return;
  p.getString("bt_bad", linkBt.bad, sizeof(linkBt.bad));
  p.getString("c5_bad", linkC5.bad, sizeof(linkC5.bad));
  p.getString("bt_try", linkBt.trial, sizeof(linkBt.trial));
  p.getString("c5_try", linkC5.trial, sizeof(linkC5.trial));
  btCodedOn = p.getBool("bt_coded", false);
  p.end();
}

[[maybe_unused]] static void linkSaveBad(const LinkPeer& peer) {
  Preferences p;
  if (!p.begin("link", false)) return;
  p.putString(peer.role == LINK_ROLE_BT ? "bt_bad" : "c5_bad", peer.bad);
  p.end();
}

// The build on trial is kept across this board's own restarts (it restarts
// when the car leaves home): the helper's crashes and its way back can take
// minutes, and a trial forgotten half-way left the build unmarked.
[[maybe_unused]] static void linkSaveTrial(const LinkPeer& peer) {
  Preferences p;
  if (!p.begin("link", false)) return;
  p.putString(peer.role == LINK_ROLE_BT ? "bt_try" : "c5_try", peer.trial);
  p.end();
}

static void linkBegin() {
  linkLoadBad();
  // Bluetooth board -> D10. Receive only: this port also carries the chip's
  // own start-up text, which goes out on D6 (not wired).
  Serial0.setRxBufferSize(16384);
  Serial0.begin(LINK_BAUD, SERIAL_8N1, LINK_RX_BT_PIN, -1);
  // 5 GHz board <-> D9 / D8, and the same output on D0 for the Bluetooth board.
  Serial2.setRxBufferSize(16384);
  Serial2.setTxBufferSize(4096);
  Serial2.begin(LINK_BAUD, SERIAL_8N1, LINK_RX_C5_PIN, LINK_TX_PIN);
  esp_rom_gpio_pad_select_gpio(LINK_TX2_PIN);
  gpio_set_direction(static_cast<gpio_num_t>(LINK_TX2_PIN), GPIO_MODE_OUTPUT);
  esp_rom_gpio_connect_out_signal(LINK_TX2_PIN, U2TXD_OUT_IDX, false, false);
  // Without the helpers the two inputs float: hold them at the idle level.
  gpio_pullup_en(static_cast<gpio_num_t>(LINK_RX_BT_PIN));
  gpio_pullup_en(static_cast<gpio_num_t>(LINK_RX_C5_PIN));
  xTaskCreatePinnedToCore(linkTask, "link", 8192, nullptr, 4, nullptr, 0);
  Console.printf("[LINK] listening for the Bluetooth and 5 GHz boards (%lu baud)\n",
                 static_cast<unsigned long>(LINK_BAUD));
}

static void linkPrintPeer(const LinkPeer& peer, uint32_t now) {
  LinkHello h; LinkStatus st;
  portENTER_CRITICAL(&linkMux);
  h = peer.hello; st = peer.status;
  portEXIT_CRITICAL(&linkMux);
  if (!peer.lastAt) {
    Console.printf("[LINK] %s board: never heard\n", peer.name);
    return;
  }
  Console.printf("[LINK] %s board: %s, build %s, up %lus, heard %lu, sent %lu, repeats left out %lu, "
                 "lost %lu%s%s%s%s\n",
                 peer.name, peer.up ? "connected" : "GONE", h.build[0] ? h.build : "?",
                 static_cast<unsigned long>(st.uptimeMs / 1000UL), static_cast<unsigned long>(st.heard),
                 static_cast<unsigned long>(st.sent), static_cast<unsigned long>(st.shed),
                 static_cast<unsigned long>(st.dropped),
                 (st.flags & 2) ? "" : ", NOT listening",
                 peer.role != LINK_ROLE_BT ? ""
                   : (st.flags & 1) ? ", long range on"
                   : btCodedOn ? ", long range asked for but NOT running (refused or not yet set)" : ", long range off",
                 h.proto != LINK_PROTO ? ", link version differs: update it" : "",
                 peer.bad[0] ? (String(", skipping build ") + peer.bad).c_str() : "");
  Console.printf("[LINK]   this drive: heard %lu, sent %lu, lost %lu, cut short %lu, gone or not listening %lu s "
                 "(%u times), setup %s (now %s), channel changes refused %lu\n",
                 static_cast<unsigned long>(peer.tot.heard), static_cast<unsigned long>(peer.tot.sent),
                 static_cast<unsigned long>(peer.tot.lost), static_cast<unsigned long>(peer.tot.cut),
                 static_cast<unsigned long>(peer.downMs / 1000UL), static_cast<unsigned>(peer.gone),
                 linkSetupName(peer.setupFail), linkSetupName(st.setup), static_cast<unsigned long>(peer.tot.chFail));
  (void)now;
}

static void linkPrintAll(uint32_t now) {
  linkPrintPeer(linkBt, now);
  linkPrintPeer(linkC5, now);
  Console.printf("[LINK] bad frames: Bluetooth %lu, 5 GHz %lu; handed over: %lu adverts, %lu frames\n",
                 static_cast<unsigned long>(linkParseBt.badFrames), static_cast<unsigned long>(linkParseC5.badFrames),
                 static_cast<unsigned long>(linkBleAdverts), static_cast<unsigned long>(linkWifiFrames));
}

// loop(): who is up, and this board's own Bluetooth scan to match.
// This drive's capture by one helper (see LinkPeer): the changes between its
// STATUS messages added up (a restart of it starts its counters again), time
// gone or not listening once it had been heard, and the first setup failure.
static void linkHealthTick(LinkPeer& p, bool up, uint32_t now) {
  LinkStatus st;
  portENTER_CRITICAL(&linkMux);
  st = p.status;
  portEXIT_CRITICAL(&linkMux);
  if (st.uptimeMs && st.uptimeMs != p.prev.uptimeMs) {
    if (p.havePrev) {
      const bool restarted = st.uptimeMs < p.prev.uptimeMs;
      auto add = [&](uint32_t& t, uint32_t now_, uint32_t was) { t += (restarted || now_ < was) ? now_ : now_ - was; };
      add(p.tot.heard, st.heard, p.prev.heard);
      add(p.tot.sent, st.sent, p.prev.sent);
      add(p.tot.lost, st.dropped, p.prev.dropped);
      add(p.tot.cut, st.cut, p.prev.cut);
      add(p.tot.chFail, st.chFail, p.prev.chFail);
    }
    p.chFailMask |= st.chFailMask;
    p.prev = st;
    p.havePrev = true;
    if (st.setup && !p.setupFail) p.setupFail = st.setup;
  }
  if (up) p.everUp = true;
  // Gaps count only while this board is listening too: not at home (web mode,
  // where a helper being updated is not listening on purpose) and not while
  // one is being updated.
  if (p.everUp && p.lastTickAt && !maintActive && !linkUpdating) {
    const bool listening = up && (st.flags & 2);
    if (!listening) p.downMs += now - p.lastTickAt;
  }
  if (p.up && !up && !maintActive && !linkUpdating) ++p.gone;
  p.lastTickAt = now;
}

// For a mark / sample header: " bt_heard=... bt_setup=ok" (nothing before it was ever heard).
static void linkHealthPrint(Print& f, const LinkPeer& p, const char* tag, uint32_t badFrames) {
  if (!p.everUp) return;
  f.printf(" %s_heard=%lu %s_sent=%lu %s_lost=%lu %s_cut=%lu %s_down_s=%lu %s_gone=%u %s_bad=%lu %s_setup=%s",
           tag, static_cast<unsigned long>(p.tot.heard), tag, static_cast<unsigned long>(p.tot.sent),
           tag, static_cast<unsigned long>(p.tot.lost), tag, static_cast<unsigned long>(p.tot.cut),
           tag, static_cast<unsigned long>(p.downMs / 1000UL), tag, static_cast<unsigned>(p.gone),
           tag, static_cast<unsigned long>(badFrames), tag, linkSetupName(p.setupFail));
  if (p.role == LINK_ROLE_C5) {        // channels it could not tune to while cycling
    f.printf(" %s_chfail=%lu %s_chfail_ch=", tag, static_cast<unsigned long>(p.tot.chFail), tag);
    bool any = false;
    for (size_t i = 0; i < sizeof(LINK_5G_CHANNELS); ++i)
      if (p.chFailMask & (1UL << i)) { f.printf("%s%u", any ? "," : "", static_cast<unsigned>(LINK_5G_CHANNELS[i])); any = true; }
    if (!any) f.print('-');
  }
}

// A build sent to a helper is on trial until its HELLOs show how it went
// (linkTrialSays in airwatch_link.h): only then is it installed, or bad.
// Called for each new HELLO (linkTick) and, with the last HELLO heard, before
// an update check says what the helper has (linkUpdateOne): that check runs
// in a stretch where linkTick does not. Loop task only.
static void linkTrialSettleOne(LinkPeer& peer, const LinkHello& h, uint32_t now) {
  char sent[LINK_BUILD_LEN];
  strlcpy(sent, peer.trial, sizeof(sent));
  const LinkTrial trial = linkTrialSettle(peer.trial, peer.bad, h);
  if (trial == LINK_TRIAL_WAIT) return;
  linkSaveBad(peer);
  linkSaveTrial(peer);
  char note[22];
  snprintf(note, sizeof(note), "%s board", peer.role == LINK_ROLE_BT ? "BT" : "5G");
  if (trial == LINK_TRIAL_KEPT) {
    Console.printf("[LINK] %s board now runs %s (up %lu s with it)\n", peer.name, sent,
                   static_cast<unsigned long>(h.uptimeMs / 1000UL));
    showNotice("UPDATED", note, now);
  } else {
    Console.printf("[LINK] %s board did not keep build %s (it crashed there, or never heard this board): "
                   "it is back on %.23s, and %s is skipped until a newer one\n",
                   peer.name, sent, h.build, sent);
    showNotice("UPDATE FAIL", note, now);
  }
  peer.tell = true;
}

static void linkTick(uint32_t now) {
  static uint32_t lastTick = 0, lastConfig = 0;
  // Every 5 s; a new 5 GHz focus at once (at most every 100 ms) and every
  // second while one is set, so the 5 GHz board keeps it (LINK_FOCUS_TTL_MS).
  static uint8_t sentFocus = 0;
  const bool focusDue = (focus5gChannel != sentFocus && timeReached(now, lastConfig + 100)) ||
                        (focus5gChannel && timeReached(now, lastConfig + 1000));
  if (focusDue || timeReached(now, lastConfig + 5000)) {
    lastConfig = now;
    sentFocus  = focus5gChannel;
    linkSendConfig();
  }
  if (!timeReached(now, lastTick + 250)) return;
  lastTick = now;
  for (LinkPeer* peer : {&linkBt, &linkC5}) {
    const uint32_t at = peer->lastAt;
    const bool up = at && static_cast<int32_t>(now - at) < static_cast<int32_t>(LINK_DOWN_MS);
    linkHealthTick(*peer, up, now);
    LinkHello h;
    bool hello = false;
    portENTER_CRITICAL(&linkMux);           // read and clear together: a hello arriving now is not lost
    if (peer->helloNew) {
      peer->helloNew = false;
      h = peer->hello;
      hello = true;
    }
    portEXIT_CRITICAL(&linkMux);
    if (hello) {
      static char seen[2][24] = {"", ""};
      char* last = seen[peer->role == LINK_ROLE_BT ? 0 : 1];
      if (strcmp(last, h.build) != 0 || h.uptimeMs < 15000UL) {
        strlcpy(last, h.build, 24);
        Console.printf("[LINK] %s board (%s) running build %s (link version %u%s)%s\n", peer->name,
                       linkChipName(h.chip)[0] ? linkChipName(h.chip) : "chip not given", h.build,
                       static_cast<unsigned>(h.proto), h.proto == LINK_PROTO ? "" : ", this board expects another: update it",
                       h.rolledBack ? " - it undid an update that crashed" : "");
      }
      if (h.proto == LINK_PROTO) linkSendConfig();   // a fresh start: settings at once
      linkTrialSettleOne(*peer, h, now);
    }
    if (up != peer->up) {
      peer->up = up;
      Console.printf("[LINK] %s board %s\n", peer->name, up ? "connected" : "gone (no data for 3 s)");
    }
    // The Bluetooth board takes over only while it says it is listening (STATUS,
    // every second): one that is up but whose scan failed or stopped must not
    // leave the car with no Bluetooth at all.
    if (peer->role == LINK_ROLE_BT) {
      const uint32_t sAt = peer->statusAt;
      const bool fresh = sAt && static_cast<int32_t>(now - sAt) < static_cast<int32_t>(LINK_DOWN_MS);
      LinkStatus st;
      portENTER_CRITICAL(&linkMux);
      st = peer->status;
      portEXIT_CRITICAL(&linkMux);
      // ... nor one that says it is listening and hears nothing (linkBtCovers)
      static uint32_t heardLast = 0, heardGrewAt = 0;
      static bool     deafSaid = false;
      if (!up || !fresh || st.heard != heardLast || heardGrewAt == 0) {
        heardLast   = st.heard;
        heardGrewAt = now ? now : 1;       // counted from when it is up: time away is not silence
      }
      const bool covering = linkBtCovers(up, fresh, st.flags, now - heardGrewAt);
      const bool deaf = up && fresh && (st.flags & 2) && !covering;
      if (deaf != deafSaid) {
        deafSaid = deaf;
        if (deaf) Console.printf("[BLE] the Bluetooth board says it is listening but has heard nothing for %lu s "
                                 "(antenna?): this board scans Bluetooth too until it does\n",
                                 static_cast<unsigned long>(LINK_BT_DEAF_MS / 1000UL));
      }
      if (covering != peer->covering) {
        peer->covering = covering;
#if ENABLE_BLE_SCAN
        if (bleReady) {
          if (!dwellByHand) channelHopMs = covering ? DWELL_BT_BOARD_MS : dwellSharedMs;
          if (covering) {
            NimBLEDevice::getScan()->stop();
            Console.printf("[BLE] the Bluetooth board listens full time: this board's Bluetooth scan is off "
                           "(its Wi-Fi gets the radio all the time: %lu ms a stop)\n", static_cast<unsigned long>(channelHopMs));
          } else {
            bleStartScan();
            Console.println(up ? F("[BLE] Bluetooth board is up but NOT listening: this board scans Bluetooth itself again")
                               : F("[BLE] Bluetooth board gone: this board scans Bluetooth itself again"));
          }
        }
#endif
      }
    }
  }
}
#endif  // ENABLE_LINK

// ============================================================
// WI-FI SNIFFER WATCHDOG
// ============================================================

// If the sniffer has delivered no frame of any kind for WIFI_STALL_REARM_MS,
// switch promiscuous mode off and on again. On an empty road this fires now
// and then for no reason and costs nothing; if the driver really did stall,
// it brings detection back without a power cycle.
static void wifiWatchdog(uint32_t now) {
  static uint32_t lastCheck    = 0;
  static uint32_t lastFrames   = 0;
  static uint32_t lastProgress = 0;
  static uint8_t  failStreak   = 0;       // failed re-arms in a row, no frame in between
  if (!timeReached(now, lastCheck + 5000)) return;
  lastCheck = now;

  const uint32_t frames = wifiFramesSeen;
  if (frames != lastFrames) {
    lastFrames   = frames;
    lastProgress = now;
    failStreak   = 0;
    return;
  }
  if ((now - lastProgress) < WIFI_STALL_REARM_MS) return;

  // Every step checked: a re-arm only counts as working when the callback,
  // the channel and listening mode all took. A failed one is counted, named
  // (kept for this drive's record) and tried again at the next stall check;
  // WIFI_REARM_FAILS_RESTART of them in a row restart the board (below).
  esp_wifi_set_promiscuous(false);
  const char* failed = nullptr;
  if (esp_wifi_set_promiscuous_rx_cb(&wifi_promiscuous_handler) != ESP_OK) failed = "callback";
  if (esp_wifi_set_channel(currentChannel, WIFI_SECOND_CHAN_NONE) != ESP_OK) {
    ++channelErrors;
    if (!failed) failed = "channel";
  }
  if (esp_wifi_set_promiscuous(true) != ESP_OK && !failed) failed = "promiscuous";
  ++wifiRearms;
  if (failed) {
    ++wifiRearmFails;
    if (!wifiRearmFailStep) wifiRearmFailStep = failed;
    Console.printf("[WIFI] listening re-armed after %lu s of silence, but %s FAILED (tried again later)\n",
                   static_cast<unsigned long>(WIFI_STALL_REARM_MS / 1000UL), failed);
  }
  lastProgress = now;

  // It used to be tried again every minute for the rest of the drive, deaf on
  // Wi-Fi all the while. Now the board restarts, the way a failed start does
  // (fatalInitError): abort() counts as a crash, so a new build that cannot
  // listen is undone after three of these (updateGuardBoot).
  failStreak = rearmStreak(failStreak, failed != nullptr);
  if (rearmRestartDue(failStreak)) {
    Console.printf("[WIFI] listening could not be re-armed %u times in a row (%s): restarting\n",
                   static_cast<unsigned>(failStreak), failed ? failed : "?");
#if ENABLE_MARK_LOG
    journalFlushOngoing();                // alerts still in range (Bluetooth) reach the journal first
#endif
    Console.flush();
    delay(200);
    abort();
  }
}

// ============================================================
// HARDWARE OUTPUT & DISPLAY
// ============================================================

// LED test ('led' command / web button): red, green, blue, white, then the
// alert colours, ~0.8 s each, then back to normal. Runs from loop(), so
// detection carries on while it plays.
struct LedTestStep { uint8_t r, g, b; const char* name; };
const LedTestStep LED_TEST_STEPS[] = {
  {255, 0, 0, "red"}, {0, 255, 0, "green"}, {0, 0, 255, "blue"}, {255, 255, 255, "white"},
  {255, 0, 0, "alert: POLICE (red)"}, {255, 127, 0, "alert: MAYBE (amber)"}, {0, 0, 40, "alert: MINOR (dim blue)"},
};
constexpr uint8_t  LED_TEST_COUNT   = sizeof(LED_TEST_STEPS) / sizeof(LED_TEST_STEPS[0]);
constexpr uint32_t LED_TEST_STEP_MS = 800;
bool     ledTestActive = false;
uint32_t ledTestStart  = 0;
uint8_t  ledTestShown  = 0xFF;

static void updateLed() {
  if (ledTestActive) return;               // the test owns the LED for a few seconds
  if (!alertView.active) {
    strip.setPixelColor(0, 0, 0, 0);
  } else {
    int brightness = 40;
    if (alertView.hasRssi) {
      brightness = constrain(static_cast<int>(map(alertView.rssi, RSSI_LED_MIN, RSSI_LED_MAX, 40, 255)),
                             40, 255);
    }
    if (alertView.tier == TIER_HIGH) {
      strip.setPixelColor(0, brightness, 0, 0);               // red
    } else if (alertView.tier == TIER_LOW) {
      strip.setPixelColor(0, brightness, brightness / 2, 0);  // amber
    } else {
      strip.setPixelColor(0, 0, 0, 40);                       // dim blue (echo)
    }
  }
  strip.show();
}

// Known police spots: once per pass, "POLICE SPOT" on the screen and three
// yellow flashes (unless an alert already has the LED). No sound.
static void spotTick(uint32_t now) {
  if (spotFlashing) {
    const uint32_t phase = (now - spotFlashStart) / SPOT_FLASH_MS;
    if (phase >= SPOT_FLASHES * 2U) {
      spotFlashing = false;
      updateLed();
    } else if (!alertView.active && !ledTestActive) {
      if (phase % 2 == 0) strip.setPixelColor(0, 200, 170, 0);   // yellow
      else                strip.setPixelColor(0, 0, 0, 0);
      strip.show();
    }
  }
  static uint32_t lastCheck = 0;
  if (now - lastCheck < 1000) return;
  lastCheck = now;
  if (maintActive || !gpsFixFresh(now)) return;
  const float lat = static_cast<float>(gps.lat), lon = static_cast<float>(gps.lon);
  float best = 1e9f;
  for (size_t i = 0; i < numQuietRouters; ++i) {
    const QuietRouter& q = quietRouters[i];
    if (!q.spot) continue;
    const float dy = (lat - q.lat) * 111320.0f;
    const float dx = (lon - q.lon) * 111320.0f * cosf(q.lat * 0.01745329f);
    best = std::min(best, sqrtf(dx * dx + dy * dy));
  }
  if (!atPoliceSpot && best <= SPOT_NEAR_M) {
    atPoliceSpot   = true;
    spotFlashing   = true;
    spotFlashStart = now;
    showNotice("POLICE SPOT", "seen here 3+ days", now);
    Console.printf("[SPOT] known police spot %.0f m ahead\n", static_cast<double>(best));
  } else if (atPoliceSpot && best > SPOT_LEAVE_M) {
    atPoliceSpot = false;
  }
}

// ============================================================
// NIGHT DIMMING
// ============================================================
// Auto: the display and LED dim while the sun is down where you are (from
// the GPS clock and position; the last position is kept for the next boot).
// "dim day" / "dim night" fix it either way; the board's Status tab has the
// same switch. Without a clock or any position yet, it stays bright.
enum : uint8_t { DIM_AUTO = 0, DIM_DAY = 1, DIM_NIGHT = 2 };
constexpr uint8_t OLED_CONTRAST_DAY   = 0xCF;   // Adafruit's default
constexpr uint8_t OLED_CONTRAST_NIGHT = 0x06;
constexpr uint8_t LED_BRIGHT_DAY      = 75;
constexpr uint8_t LED_BRIGHT_NIGHT    = 14;     // the red POLICE light stays clearly visible
uint8_t dimMode   = DIM_AUTO;
bool    nightNow  = false;
bool    dimPosOk  = false;
float   dimLat    = 0, dimLon = 0;

// Sun height above the horizon in degrees (standard low-precision formula,
// good to well under a degree - plenty for "is it dark").
static float sunElevationDeg(time_t t, float latDeg, float lonDeg) {
  const double n   = static_cast<double>(t) / 86400.0 + 2440587.5 - 2451545.0;   // days since J2000
  const double rad = PI / 180.0;
  const double L   = fmod(280.460 + 0.9856474 * n, 360.0);
  const double g   = fmod(357.528 + 0.9856003 * n, 360.0) * rad;
  const double lam = (L + 1.915 * sin(g) + 0.020 * sin(2 * g)) * rad;
  const double eps = (23.439 - 0.0000004 * n) * rad;
  const double ra  = atan2(cos(eps) * sin(lam), cos(lam));
  const double dec = asin(sin(eps) * sin(lam));
  const double gmstDeg = fmod(280.46061837 + 360.98564736629 * n, 360.0);
  const double ha  = (gmstDeg + lonDeg) * rad - ra;
  const double lat = latDeg * rad;
  return static_cast<float>(asin(sin(lat) * sin(dec) + cos(lat) * cos(dec) * cos(ha)) / rad);
}

static void applyDim(bool night) {
  nightNow = night;
  if (displayReady) {
    display.ssd1306_command(SSD1306_SETCONTRAST);
    display.ssd1306_command(night ? OLED_CONTRAST_NIGHT : OLED_CONTRAST_DAY);
  }
  strip.setBrightness(night ? LED_BRIGHT_NIGHT : LED_BRIGHT_DAY);
  updateLed();
}

static void dimBegin() {
  Preferences p;
  if (p.begin("disp", true)) {
    dimMode = p.getUChar("mode", DIM_AUTO);
    if (p.isKey("lat")) { dimLat = p.getFloat("lat", 0); dimLon = p.getFloat("lon", 0); dimPosOk = true; }
    p.end();
  }
  if (dimMode > DIM_NIGHT) dimMode = DIM_AUTO;
}

static void dimSetMode(uint8_t mode) {
  dimMode = mode;
  Preferences p;
  if (p.begin("disp", false)) { p.putUChar("mode", mode); p.end(); }
  Console.printf("[DIM] display: %s\n", mode == DIM_DAY ? "always bright" : mode == DIM_NIGHT ? "always dim"
                                          : "auto (dim after sunset)");
}

// Every 30 s (and at once after a mode change).
static void dimTick(uint32_t now, bool force = false) {
  static uint32_t last = 0;
  static bool savedPos = false;
  if (!force && (now - last) < 30000UL) return;
  last = now;
  if (gpsFixFresh(now)) {
    dimLat = gps.lat;
    dimLon = gps.lon;
    dimPosOk = true;
    if (!savedPos) {                       // once per boot: the next boot can dim before a fix
      savedPos = true;
      Preferences p;
      if (p.begin("disp", false)) { p.putFloat("lat", dimLat); p.putFloat("lon", dimLon); p.end(); }
    }
  }
  bool night = nightNow;
  if (dimMode == DIM_DAY) night = false;
  else if (dimMode == DIM_NIGHT) night = true;
  else if (clockValid() && dimPosOk) {
    const float el = sunElevationDeg(time(nullptr), dimLat, dimLon);
    if (el < -3.0f) night = true;           // a little past sunset ...
    else if (el > -1.0f) night = false;     // ... and back just before sunrise (no flicker at dusk)
  }
  if (night != nightNow || force) {
    applyDim(night);
    if (!force || night) Console.printf("[DIM] %s\n", night ? "night: display and LED dimmed" : "day: full brightness");
  }
}

static void ledTestBegin(uint32_t now) {
  ledTestActive = true;
  ledTestStart  = now;
  ledTestShown  = 0xFF;
  Console.printf("[LED] test on GPIO%d: red, green, blue, white, then the alert colours (%.1f s)\n",
                 static_cast<int>(LED_PIN), LED_TEST_COUNT * LED_TEST_STEP_MS / 1000.0f);
  Console.println(F("[LED] red and green swapped? change NEO_GRB to NEO_RGB. Nothing at all? check 5V/GND, "
                    "the data wire to D3 and that it goes to DIN (not DOUT)"));
}

static void ledTestTick(uint32_t now) {
  if (!ledTestActive) return;
  const uint32_t step = (now - ledTestStart) / LED_TEST_STEP_MS;
  if (step >= LED_TEST_COUNT) {
    ledTestActive = false;
    Console.println(F("[LED] test done"));
    updateLed();                           // back to whatever the alert state says
    return;
  }
  if (step == ledTestShown) return;
  ledTestShown = static_cast<uint8_t>(step);
  const LedTestStep& s = LED_TEST_STEPS[step];
  strip.setPixelColor(0, s.r, s.g, s.b);
  strip.show();
  Console.printf("[LED] %s\n", s.name);
}

// How many distinct Wi-Fi and Bluetooth devices were heard within the mark window.
static void countRecentDevices(uint32_t now, uint16_t& wifi, uint16_t& ble) {
  wifi = 0; ble = 0;
  for (size_t i = 0; i < recentCap; ++i) {
    const RecentIndex& x = recentIndex[i];
    if (!x.key || (now - x.lastSeen) >= MARK_WINDOW_MS) continue;
    if (x.key & 1U) ++ble; else ++wifi;
  }
}

// Crossed-out speaker, 11 x 8 px, top-left corner at (x, y).
static void drawMuteIcon(int16_t x, int16_t y) {
  display.fillRect(x, y + 2, 3, 4, SSD1306_WHITE);
  display.fillTriangle(x + 2, y + 4, x + 5, y, x + 5, y + 7, SSD1306_WHITE);
  display.drawLine(x + 7, y + 1, x + 10, y + 6, SSD1306_WHITE);
  display.drawLine(x + 10, y + 1, x + 7, y + 6, SSD1306_WHITE);
}

// GPS map pin, 9 x 12 px, top-left corner at (x, y): filled with a fix,
// hollow while the module talks but has no fix yet, nothing without a module.
static void drawGpsIcon(int16_t x, int16_t y, uint32_t now) {
  if (gpsFixFresh(now)) {
    display.fillCircle(x + 4, y + 4, 4, SSD1306_WHITE);
    display.fillTriangle(x + 1, y + 6, x + 7, y + 6, x + 4, y + 11, SSD1306_WHITE);
    display.fillCircle(x + 4, y + 4, 1, SSD1306_BLACK);
  } else if (gpsSeen(now)) {
    display.drawCircle(x + 4, y + 4, 4, SSD1306_WHITE);
    display.drawLine(x + 1, y + 7, x + 4, y + 11, SSD1306_WHITE);
    display.drawLine(x + 7, y + 7, x + 4, y + 11, SSD1306_WHITE);
  }
}

static void refreshDisplay(bool forceRedraw) {
  if (noticeActive) {            // mark confirmation takes over the screen briefly
    display.clearDisplay();
    display.setTextColor(SSD1306_WHITE);
    display.setTextSize(strlen(noticeLine1) <= 10 ? 2 : 1);   // 10 large characters fit
    display.setCursor(0, OLED_TALL ? 8 : 0);
    display.println(noticeLine1);
    display.setTextSize(1);
    display.setCursor(0, OLED_TALL ? 36 : 20);
    display.println(noticeLine2);
    display.display();
    updateLed();
    return;
  }

  DisplaySnapshot current{};
  current.inAlert  = alertView.active;
  current.muted    = audioMuted;
  current.channel  = alertView.active ? alertView.channel : currentChannel;
  if (alertView.active) {
    current.moving   = alertView.moving;
    current.tier     = alertView.tier;
    current.echoOnly = alertView.echoOnly;
    current.hasRssi  = alertView.hasRssi;
    current.src      = alertView.src;
    current.count    = alertView.count;
    current.rssi     = alertView.rssi;
    strncpy(current.label, alertView.label, sizeof(current.label) - 1);
    current.label[sizeof(current.label) - 1] = '\0';
  }

  if (!forceRedraw && current.equals(lastRenderedState)) return;
  lastRenderedState = current;

  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);

  // The 128x32 panel holds two rows of 10 large characters, or one large
  // row plus two small rows of 21. The 128x64 panel (OLED_TALL) has room for
  // one huge row (7 characters), a large row and two small rows.
  if (alertView.active) {
    const char* word = (alertView.tier == TIER_HIGH) ? "POLICE"
                     : (alertView.tier == TIER_LOW)  ? "MAYBE" : "MINOR";
#if OLED_TALL
    display.setTextSize(3);
    display.setCursor(0, 0);
    display.print(word);
    if (audioMuted) drawMuteIcon(116, 0);
    display.setTextSize(2);
    display.setCursor(0, 26);
    if (alertView.moving) {                       // 10 of the 10 large characters at most
      if (alertView.hasRssi && !alertView.echoOnly && alertView.rssi > -100) display.printf("%d MOVING", alertView.rssi);
      else                                                                   display.print(F("MOVING"));
    }
    else if (alertView.hasRssi && !alertView.echoOnly) display.printf("%d dBm", alertView.rssi);
    else                                          display.print(F("echo"));
    display.setTextSize(1);
    display.setCursor(0, 46);
    display.println(alertView.label);
    display.setCursor(0, 56);
    if (alertView.src == SRC_BLE)    display.print(F("Bluetooth "));
    else if (alertView.channel > 14) display.printf("5 GHz ch %u ", alertView.channel);
    else                             display.printf("Wi-Fi ch %u ", alertView.channel);
    display.printf("x%u", alertView.count);
#else
    display.setTextSize(2);
    display.setCursor(0, 0);
    if (alertView.hasRssi && !alertView.echoOnly) display.printf("%-6s%4d", word, alertView.rssi);
    else                                          display.printf("%-6secho", word);

    display.setTextSize(1);
    display.setCursor(0, 16);
    display.println(alertView.label);

    display.setCursor(0, 24);
    if (alertView.src == SRC_BLE) display.print(F("BLE "));
    else                          display.printf("W%u ", alertView.channel);
    display.printf("x%u", alertView.count);
    if (alertView.moving) display.print(F(" MOVING"));
    if (audioMuted) drawMuteIcon(116, 24);
#endif
  } else if (maintActive) {
    const uint32_t now = millis();
    drawGpsIcon(117, 2, now);           // right of HOME WEB / ROAD WEB (they end at x 96)
    display.setTextSize(2);
    display.setCursor(0, 0);
    const int16_t infoY = OLED_TALL ? 24 : 16;
    if (maintRoad) {
      display.print(F("ROAD WEB"));
      display.setTextSize(1);
      display.setCursor(0, infoY);
      display.printf("%s %s", ROAD_AP_SSID, WiFi.softAPIP().toString().c_str());
    } else {
      display.print(maintConnected ? F("HOME WEB") : F("JOINING"));
      display.setTextSize(1);
      display.setCursor(0, infoY);
      if (maintConnected) display.print(WiFi.localIP());
      else                display.print(F("home Wi-Fi..."));
    }
    display.setCursor(0, OLED_TALL ? 40 : 24);
    const uint32_t idle = timeReached(now, maintLastRequestAt) ? now - maintLastRequestAt : 0;
    const uint32_t left = (idle < MAINT_IDLE_MS) ? (MAINT_IDLE_MS - idle) / 60000UL + 1 : 0;
    display.printf("BLE on, back in %lum", static_cast<unsigned long>(left));
  } else {
    display.setTextSize(2);
    display.setCursor(0, 0);
    const uint32_t now = millis();
    // DROP n only while frames were lost in the last 30 s (e.g. a flash
    // write); otherwise back to the live W/B counts.
    static uint32_t dropsSeen = 0, dropAt = 0;
    const uint32_t drops = totalDrops + bleDrops;   // matching Wi-Fi + Bluetooth frames lost
    if (drops != dropsSeen) { dropsSeen = drops; dropAt = now; }
    if (drops > 0 && (now - dropAt) < 30000) {
      display.printf("DROP %lu", static_cast<unsigned long>(drops % 100000UL));
    } else {
      uint16_t wifi = 0, ble = 0;
      countRecentDevices(now, wifi, ble);
      display.printf("W%u B%u", static_cast<unsigned>(wifi), static_cast<unsigned>(ble));
    }
    if (audioMuted) drawMuteIcon(116, 0);
    if (gpsFixFresh(now)) {                  // GPS fix: small G under the mute spot
      display.setTextSize(1);
      display.setCursor(122, 8);
      display.print('G');
      display.setTextSize(2);
    }
    display.setCursor(0, OLED_TALL ? 20 : 16);
    if (WEB_UI && roadWindowOpen(now)) {
      display.print(F("HOLD=WEB"));            // road access offer, first 15 s only
    } else if (ENABLE_MARK_LOG && !markLogReady) {
      display.print(F("LOG FAIL"));
    } else if (ENABLE_MARK_LOG && markLogPercent >= 100) {
      display.print(F("LOG FULL"));
    } else if (lastAlertValid && (now - lastAlertAt) < MARK_HISTORY_MS) {
      // What the last beep was, and how long ago it ended.
      const char* word = (lastAlert.tier == TIER_HIGH) ? "POLICE"
                       : (lastAlert.tier == TIER_LOW)  ? "MAYBE" : "MINOR";
      const uint32_t ago = (now - lastAlertAt) / 1000UL;
      if (ago < 60) display.printf("%s %lus", word, static_cast<unsigned long>(ago));
      else          display.printf("%s %lum", word, static_cast<unsigned long>(ago / 60UL));
    } else if (ENABLE_MARK_LOG && markLogPercent >= LOG_WARN_PERCENT) {
      display.printf("LOG %u%%", static_cast<unsigned>(markLogPercent));   // upload at home soon
    } else {
      display.printf("M%u L%u%%", static_cast<unsigned>(markCount % 1000U),
                     static_cast<unsigned>(markLogPercent));
    }
#if OLED_TALL
    // Two small rows the 128x64 panel has room for: GPS, then marks / log full / channel.
    display.setTextSize(1);
    display.setCursor(0, 40);
    if (gpsFixFresh(now)) display.printf("GPS %u sats  %.0f mph", static_cast<unsigned>(gps.sats),
                                         static_cast<double>(gps.speedMph));
    else                  display.print(F("GPS: no fix yet"));
    display.setCursor(0, 52);
    display.printf("M%u L%u%% ch%u", static_cast<unsigned>(markCount % 1000U),   // <= 15 of 21 columns
                   static_cast<unsigned>(markLogPercent), static_cast<unsigned>(currentChannel));
#if ENABLE_LINK
    // The helper boards, while they are sending (+3 each, 21 columns at most)
    if (linkBt.up) display.print(F(" BT"));
    if (linkC5.up) display.print(F(" 5G"));
#endif
#endif
  }

  display.display();
  updateLed();
}

// ============================================================
// DIAGNOSTICS & SERIAL COMMANDS
// ============================================================

static void printSignatureTelemetry() {
  setSerialBlockingMode(true);
  Console.println(F("\n=== PER-SIGNATURE TELEMETRY ==="));
  Console.println(F("--- MAC Prefixes (Wi-Fi + BLE public addresses) ---"));
  for (size_t i = 0; i < NUM_PREFIX_TARGETS; ++i) {
    if (prefixTargetHits[i] > 0) {
      Console.printf("  [0x%llX/%u] %-18s : %lu hits\n",
                    static_cast<unsigned long long>(prefixTargets[i].prefix),
                    prefixTargets[i].prefixBits,
                    prefixTargets[i].label,
                    static_cast<unsigned long>(prefixTargetHits[i]));
    }
  }
  Console.println(F("--- SSIDs ---"));
  for (size_t i = 0; i < NUM_SSID_TARGETS; ++i) {
    if (ssidTargetHits[i] > 0) {
      Console.printf("  %-20s (%-16s) : %lu hits\n",
                    ssidTargets[i].pattern, ssidTargets[i].label,
                    static_cast<unsigned long>(ssidTargetHits[i]));
    }
  }
  Console.printf("  Suppressed Non-LE Fleets (Fire/EMS/Transit): %lu devices\n",
                static_cast<unsigned long>(suppressedDevicesTotal));
  Console.println(F("--- WPS Descriptors ---"));
  for (size_t i = 0; i < NUM_WPS_TARGETS; ++i) {
    if (wpsTargetHits[i] > 0) {
      Console.printf("  %-20s (%-16s) : %lu hits\n",
                    wpsTargets[i].pattern, wpsTargets[i].label,
                    static_cast<unsigned long>(wpsTargetHits[i]));
    }
  }
  Console.println(F("--- BLE ---"));
  for (size_t i = 0; i < NUM_BLE_COMPANY_TARGETS; ++i) {
    if (bleCompanyTargetHits[i] > 0) {
      Console.printf("  company 0x%04X       (%-16s) : %lu hits\n",
                    bleCompanyTargets[i].companyId, bleCompanyTargets[i].label,
                    static_cast<unsigned long>(bleCompanyTargetHits[i]));
    }
  }
  for (size_t i = 0; i < NUM_BLE_SERVICE_TARGETS; ++i) {
    if (bleServiceTargetHits[i] > 0) {
      Console.printf("  service 0x%04X       (%-16s) : %lu hits\n",
                    bleServiceTargets[i].uuid16, bleServiceTargets[i].label,
                    static_cast<unsigned long>(bleServiceTargetHits[i]));
    }
  }
  if (bleAxonBwcHits)  Console.printf("  BWCDEVICE tag        (%-16s) : %lu adverts\n", AXON_BWC_LABEL,
                                      static_cast<unsigned long>(bleAxonBwcHits));
  if (bleRemoteIdHits) Console.printf("  Remote ID 0xFFFA     (%-16s) : %lu adverts\n", "Drone",
                                      static_cast<unsigned long>(bleRemoteIdHits));
  for (size_t i = 0; i < NUM_BLE_NAME_TARGETS; ++i) {
    if (bleNameTargetHits[i] > 0) {
      Console.printf("  name %-15s (%-16s) : %lu hits\n",
                    bleNameTargets[i].pattern, bleNameTargets[i].label,
                    static_cast<unsigned long>(bleNameTargetHits[i]));
    }
  }

  Console.println(F("\n=== IE LENGTH DISTRIBUTION MATRIX (all frames inspected) ==="));
  Console.println(F("Subtype        <=128  129-160 161-192 193-224 225-255  >255   MaxLen"));

  const char* labels[] = {"Probe Req ", "Probe Resp", "Beacon    "};
  for (size_t i = 0; i < 3; ++i) {
    Console.printf("%-12s: %6lu  %6lu  %6lu  %6lu  %6lu  %6lu   %4u B\n",
                  labels[i],
                  static_cast<unsigned long>(ieDistribution[i][0]),
                  static_cast<unsigned long>(ieDistribution[i][1]),
                  static_cast<unsigned long>(ieDistribution[i][2]),
                  static_cast<unsigned long>(ieDistribution[i][3]),
                  static_cast<unsigned long>(ieDistribution[i][4]),
                  static_cast<unsigned long>(ieDistribution[i][5]),
                  static_cast<unsigned>(maxIeObserved[i]));
  }
  Console.printf("Frames with a WPS IE: %lu | Deepest WPS: start @ %u B, end @ %u B\n",
                static_cast<unsigned long>(wpsHitsCaptured),
                static_cast<unsigned>(maxWpsStartObserved),
                static_cast<unsigned>(maxWpsEndObserved));
  Console.printf("SSID IE seen: %lu | Zero-length SSID: %lu | Wildcard probes: %lu\n",
                static_cast<unsigned long>(ssidIeSeenFrames),
                static_cast<unsigned long>(wildcardSsidFrames),
                static_cast<unsigned long>(wildcardProbeFrames));
  Console.printf("IE parser FCS-trim selections: %lu | Malformed/incomplete parses: %lu\n",
                static_cast<unsigned long>(fcsTrimmedIeFrames),
                static_cast<unsigned long>(malformedIeFrames));
  Console.printf("MAYBE beeps held back while stopped (beeped there already): %lu\n",
                static_cast<unsigned long>(hushedBeeps));
  Console.printf("Queued beacons / probe responses heard off their own channel (DS element): %lu\n",
                static_cast<unsigned long>(dsChannelCorrected));
  Console.println(F("--------------------------------------\n"));
  setSerialBlockingMode(false);
}

static void printTrackedDevices(uint32_t now) {
  setSerialBlockingMode(true);
  Console.println(F("\n=== TRACKED DEVICES ==="));
  size_t shown = 0;
  for (size_t i = 0; i < DEVICE_CACHE_SIZE; ++i) {
    const TrackedDevice& d = deviceCache[i];
    if (!d.valid || (now - d.lastSeen) >= ENCOUNTER_GAP_MS) continue;
    printDeviceLine("[DEV]", d, now);
    ++shown;
  }
  if (shown == 0) Console.println(F("  (none in the last 30 s)"));
  Console.println(F("-----------------------\n"));
  setSerialBlockingMode(false);
}

// One command, from the serial monitor or the web console.
static void runCommand(const char* cmd, bool fromWeb) {
  if (fromWeb) Console.printf("> %s\n", cmd);
  if (strcmp(cmd, "0") == 0) {
    channelHopMs = dwellSharedMs = 150; dwellByHand = true; Console.println(F("[CONF] Dwell: 150 ms (experimental: faster sweep, fewer beacons per stop)"));
  } else if (strcmp(cmd, "1") == 0) {
    channelHopMs = dwellSharedMs = 250; dwellByHand = true; Console.println(F("[CONF] Dwell: 250 ms"));
  } else if (strcmp(cmd, "2") == 0) {
    channelHopMs = dwellSharedMs = 500; dwellByHand = true; Console.println(F("[CONF] Dwell: 500 ms"));
  } else if (strcmp(cmd, "3") == 0) {
    channelHopMs = dwellSharedMs = 1000; dwellByHand = true; Console.println(F("[CONF] Dwell: 1000 ms"));
  } else if (strcasecmp(cmd, "s") == 0) {
    printSignatureTelemetry();
  } else if (strcasecmp(cmd, "d") == 0) {
    printTrackedDevices(millis());
  } else if (strcasecmp(cmd, "t") == 0) {
    telemetryOn = !telemetryOn;
    Console.println(telemetryOn ? F("[CONF] Telemetry on (t to stop)") : F("[CONF] Telemetry off"));
#if ENABLE_MARK_LOG
  } else if (strcasecmp(cmd, "l") == 0) {
    if (fromWeb) Console.println(F("[LOG] The mark log is on the Marks tab (too big for the console)"));
    else         printMarkLog();
  } else if (strcasecmp(cmd, "j") == 0) {
    if (fromWeb) Console.println(F("[LOG] The alert journal is on the Marks tab"));
    else         printJournal();
  } else if (strcmp(cmd, "ERASE") == 0) {
    eraseMarkLog();
  } else if (strcasecmp(cmd, "e") == 0) {
    Console.println(F("[LOG] Type ERASE (all caps) to erase the mark log"));
#endif
#if HOME_SYNC
  } else if (strcasecmp(cmd, "w") == 0) {
    if (!maintActive) maintEnter(millis(), "command");
  } else if (strcasecmp(cmd, "home forget") == 0) {
    homePosForget();
#endif
#if WEB_UI
  } else if (strcasecmp(cmd, "a") == 0) {
    if (!maintActive) roadEnter(millis());
  } else if (strcasecmp(cmd, "x") == 0) {
    if (maintActive) maintExit("command", MAINT_EXIT_LOCK);
#endif
  } else if (strcasecmp(cmd, "r") == 0) {
    printResetLog();
  } else if (strncasecmp(cmd, "dim", 3) == 0 && (cmd[3] == '\0' || cmd[3] == ' ')) {
    const char* a = cmd[3] ? cmd + 4 : "";
    if (strcasecmp(a, "auto") == 0)       dimSetMode(DIM_AUTO);
    else if (strcasecmp(a, "day") == 0)   dimSetMode(DIM_DAY);
    else if (strcasecmp(a, "night") == 0) dimSetMode(DIM_NIGHT);
    else Console.printf("[DIM] now %s, mode %s. Use: dim auto | dim day | dim night\n", nightNow ? "dimmed" : "bright",
                        dimMode == DIM_DAY ? "day" : dimMode == DIM_NIGHT ? "night" : "auto");
    dimTick(millis(), true);
  } else if (strcasecmp(cmd, "drive") == 0 || strncasecmp(cmd, "drive ", 6) == 0) {
    // The drive number by hand (it normally follows the receiver on arrival home).
    const char* a = cmd + 5;
    while (*a == ' ') ++a;
    char* end = nullptr;
    const unsigned long n = *a ? strtoul(a, &end, 10) : 0;
    if (*a && (end == a || *end != '\0' || n == 0 || n > 9999999UL)) {
      Console.println(F("[DRIVE] Use: drive (shows it) | drive <number> (this drive becomes that number)"));
    } else if (*a) {
      const uint32_t was = bootCount;
      if (setDriveNumber(static_cast<uint32_t>(n)))
        Console.printf("[DRIVE] this is drive %lu now (was %lu); the next one is %lu\n", n,
                       static_cast<unsigned long>(was), n + 1);
      else
        Console.println(F("[DRIVE] could not save it (flash storage not ready)"));
    } else {
      Console.printf("[DRIVE] this is drive %lu (it follows the receiver's last drive on arrival home)\n",
                     static_cast<unsigned long>(bootCount));
    }
#if ENABLE_BLE_SCAN
#if ENABLE_LINK
  } else if (strcasecmp(cmd, "link") == 0) {
    linkPrintAll(millis());
  } else if (strncasecmp(cmd, "bt coded", 8) == 0) {
    const char* a = cmd + 8;
    while (*a == ' ') ++a;
    if (strcasecmp(a, "on") == 0 || strcasecmp(a, "off") == 0) {
      btCodedOn = (strcasecmp(a, "on") == 0);
      Preferences p;
      if (p.begin("link", false)) { p.putBool("bt_coded", btCodedOn); p.end(); }
      linkSendConfig();
    }
    Console.printf("[LINK] Bluetooth board long range (Coded PHY) %s: %s. Use: bt coded on | bt coded off\n",
                   btCodedOn ? "ON" : "off",
                   btCodedOn ? "regular and long range, 50 of every 100 ms each"
                             : "regular mode only, full time (the default)");
#endif
  } else if (strncasecmp(cmd, "ble coded", 9) == 0) {
#if AIRWATCH_BLE5
    const char* a = cmd + 9;
    while (*a == ' ') ++a;
    if (strcasecmp(a, "on") == 0 || strcasecmp(a, "off") == 0) {
      bleCodedOn = (strcasecmp(a, "on") == 0);
      Preferences p;
      if (p.begin("ble", false)) { p.putBool("coded", bleCodedOn); p.end(); }
      if (bleReady) {
        NimBLEScan* scan = NimBLEDevice::getScan();
        scan->stop();
        bleApplyPhy(scan);
        bleStartScan();
      }
    }
    Console.printf("[BLE] long range (Coded PHY) %s: %s. Use: ble coded on | ble coded off\n",
                   bleCodedOn ? "ON" : "off",
                   bleCodedOn ? "both radio modes, 45 of every 120 ms (less regular Bluetooth and Wi-Fi time)"
                              : "regular mode only, 30 of every 120 ms");
#if ENABLE_LINK
    Console.println(F("[BLE] (this board's own scan; the Bluetooth board has its own switch: bt coded on/off)"));
#endif
#else
    Console.println(F("[BLE] this build has no BLE 5 (compile with -DMYNEWT_VAL_BLE_EXT_ADV=1 -DCONFIG_BT_NIMBLE_EXT_ADV=1)"));
#endif
#endif
  } else if (strcasecmp(cmd, "led") == 0) {
    ledTestBegin(millis());
  } else if (strcasecmp(cmd, "m") == 0) {
    toggleMute(millis());
  } else if (strcasecmp(cmd, "h") == 0 || strcmp(cmd, "?") == 0) {
    Console.println(F("[HELP] l mark log | j alert journal | ERASE wipe marks+journal | s signatures | d devices | t telemetry on/off | m mute | led LED test | dim auto/day/night | drive [n] drive number | ble coded on/off | bt coded on/off (Bluetooth board) | link helper boards | r restarts | 0/1/2/3 dwell | w home web | a road web | x leave web | home forget (learn the home spot again)"));
  } else {
    Console.printf("[CMD] unknown command \"%s\" (h = help)\n", cmd);
  }
}

static void processSerialCommands() {
  static char cmdBuf[16];
  static size_t cmdLen = 0;

  while (Serial.available() > 0) {
    const char c = static_cast<char>(Serial.read());
    if (c == '\r' || c == '\n') {
      if (cmdLen > 0) {
        cmdBuf[cmdLen] = '\0';
        runCommand(cmdBuf, false);
        cmdLen = 0;
      }
    } else if (cmdLen + 1 < sizeof(cmdBuf)) {
      cmdBuf[cmdLen++] = c;
    }
  }
}

static void outputDiagnostics(uint32_t now) {
  static uint32_t lastStatsTime  = 0;
  static uint32_t lastTotalRx    = 0;
  static uint32_t lastTotalDrops = 0;
  static uint32_t lastMgmtSeen   = 0;
  static uint32_t lastBleSeen    = 0;

  if (!timeReached(now, lastStatsTime + STATS_INTERVAL_MS)) return;

  const uint32_t elapsedMs = now - lastStatsTime;
  lastStatsTime = now;

  const uint32_t rxDelta   = selectedFrames - lastTotalRx;
  const uint32_t dropDelta = totalDrops - lastTotalDrops;
  const uint32_t mgmtDelta = mgmtFramesSeen - lastMgmtSeen;
  const uint32_t bleDelta  = bleAdvertsSeen - lastBleSeen;
  lastTotalRx    = selectedFrames;
  lastTotalDrops = totalDrops;
  lastMgmtSeen   = mgmtFramesSeen;
  lastBleSeen    = bleAdvertsSeen;

  const uint16_t mgmtMark = mgmtQueueWatermarkInterval;
  const uint16_t hdrMark  = headerQueueWatermarkInterval;
  mgmtQueueWatermarkInterval   = 0;
  headerQueueWatermarkInterval = 0;

  // Off unless asked for with 't', so the mark log dump is not buried in it.
  if (!telemetryOn) return;

  const uint32_t pps     = elapsedMs ? (rxDelta * 1000UL) / elapsedMs : 0;
  const uint32_t dpps    = elapsedMs ? (dropDelta * 1000UL) / elapsedMs : 0;
  const uint32_t mgmtPps = elapsedMs ? (mgmtDelta * 1000UL) / elapsedMs : 0;
  const uint32_t blePps  = elapsedMs ? (bleDelta * 1000UL) / elapsedMs : 0;

  size_t activeDevices = 0;
  for (size_t i = 0; i < DEVICE_CACHE_SIZE; ++i) {
    if (deviceCache[i].valid && (now - deviceCache[i].lastSeen) < ENCOUNTER_GAP_MS) {
      ++activeDevices;
    }
  }

  // Blocking writes for this block: with the usual zero timeout, whole lines
  // were dropped whenever the USB buffer was momentarily full.
  setSerialBlockingMode(true);
  Console.println(F("=== SYSTEM PERFORMANCE TELEMETRY ==="));
  Console.printf("Tracking: 2.4 GHz %u, 5 GHz %u (0 = off; visits here %lu)\n", static_cast<unsigned>(trackChannel),
                static_cast<unsigned>(focus5gChannel), static_cast<unsigned long>(trackStops));
  Console.printf("Dwell: %lu ms | Queued: %lu pps | Drops: %lu pps (Tot: %lu)\n",
                static_cast<unsigned long>(channelHopMs),
                static_cast<unsigned long>(pps),
                static_cast<unsigned long>(dpps),
                static_cast<unsigned long>(totalDrops));
  Console.printf("Mgmt inspected: %lu pps | filtered out: %lu of %lu total\n",
                static_cast<unsigned long>(mgmtPps),
                static_cast<unsigned long>(mgmtFramesFiltered),
                static_cast<unsigned long>(mgmtFramesSeen));
  Console.printf("MgmtQ: %u/%u P:%u/%u D:%lu | HeaderQ: %u/%u P:%u/%u D:%lu\n",
                static_cast<unsigned>(uxQueueMessagesWaiting(mgmtIeQueue)),
                static_cast<unsigned>(mgmtIeQueueCap),
                mgmtMark, mgmtQueueWatermarkBoot,
                static_cast<unsigned long>(mgmtIeDrops),
                static_cast<unsigned>(uxQueueMessagesWaiting(headerQueue)),
                static_cast<unsigned>(HEADER_QUEUE_SIZE),
                hdrMark, headerQueueWatermarkBoot,
                static_cast<unsigned long>(headerDrops));
  Console.printf("BLE: %s | adverts: %lu /s (BLE 5 extended %lu, long range %lu) | matches: %lu | drops: %lu\n",
                bleReady ? (bleCodedOn ? "scanning 1M+coded" : "scanning") : "off",
                static_cast<unsigned long>(blePps),
                static_cast<unsigned long>(bleExtAdvertsSeen),
                static_cast<unsigned long>(bleCodedAdvertsSeen),
                static_cast<unsigned long>(bleMatches),
                static_cast<unsigned long>(bleDrops));
  Console.printf("Coalesced (same device just queued): %lu | Watch list: %u addresses, %lu frames let through\n",
                static_cast<unsigned long>(capCoalesced),
                static_cast<unsigned>(watchLists[watchActive & 1].n),
                static_cast<unsigned long>(watchHits));
  Console.printf("Selected MgmtIE/Header: %lu/%lu | Cache: %u/%u (evictions %lu)\n",
                static_cast<unsigned long>(selectedMgmtIeFrames),
                static_cast<unsigned long>(selectedHeaderFrames),
                static_cast<unsigned>(activeDevices),
                static_cast<unsigned>(DEVICE_CACHE_SIZE),
                static_cast<unsigned long>(cacheEvictions));
  Console.printf("Heap: %u bytes | Encounters H/L/E: %lu/%lu/%lu | Heartbeats: %lu\n",
                static_cast<unsigned>(esp_get_free_internal_heap_size()),
                static_cast<unsigned long>(encounterCount[TIER_HIGH]),
                static_cast<unsigned long>(encounterCount[TIER_LOW]),
                static_cast<unsigned long>(encounterCount[TIER_ECHO]),
                static_cast<unsigned long>(heartbeatCount));
  {
    // Headroom: the lowest free memory since start, and each busy task's
    // smallest stack margin so far (bytes never used). A margin heading to a
    // few hundred bytes is the warning before a crash.
    auto margin = [](const char* name) -> long {
      TaskHandle_t t = xTaskGetHandle(name);
      return t ? static_cast<long>(uxTaskGetStackHighWaterMark(t)) : -1L;
    };
    Console.printf("Lowest free heap: %u bytes | stack margins: loop %ld, wifi %ld, bluetooth %ld, link %ld\n",
                   static_cast<unsigned>(esp_get_minimum_free_heap_size()), margin("loopTask"), margin("wifi"),
                   margin("nimble_host"), margin("link"));
  }
  Console.printf("IE over limit: %lu | Channel errors: %lu | Re-arms Wi-Fi/BLE: %lu/%lu\n",
                static_cast<unsigned long>(ieFramesOverCaptureLimit),
                static_cast<unsigned long>(channelErrors),
                static_cast<unsigned long>(wifiRearms),
                static_cast<unsigned long>(bleRestarts));
  Console.printf("Mark log: %s, %u%% full, %u marks this drive | obs dropped: %lu, phones held back: %lu | table: %u in %s\n",
                markLogReady ? "ready" : "off", static_cast<unsigned>(markLogPercent),
                static_cast<unsigned>(markCount), static_cast<unsigned long>(obsDrops),
                static_cast<unsigned long>(phoneShed),
                static_cast<unsigned>(recentCap), recentInPsram ? "PSRAM" : "RAM");
#if HOME_SYNC
  Console.printf("Home Wi-Fi: %s | beacons %lu, last %d dBm%s\n",
                maintActive ? (maintRoad ? "road network up" : maintConnected ? "joined, web page up" : "joining") : "listening",
                static_cast<unsigned long>(homeBeaconCount), static_cast<int>(homeBeaconRssi),
                homeLocked ? " | locked until away 1 min" : "");
#endif
#if ENABLE_GPS
  if (!gpsSeen(now)) {
    Console.println(F("GPS: nothing on D7 (no module, or wiring)"));
  } else {
    char t[24] = "not set";
    if (clockValid()) isoTime(t, sizeof(t), time(nullptr));
    if (gpsFixFresh(now)) {
      Console.printf("GPS: fix, %u sats, hdop %.1f | %.5f,%.5f | %.0f mph | %s\n",
                     gps.sats, gps.hdop, gps.lat, gps.lon, gps.speedMph, t);
    } else if (gps.fix && !gpsHdopOk(now)) {
      Console.printf("GPS: rough fix ignored (hdop %.1f, %u sats) | clock %s\n", gps.hdop, gps.sats, t);
    } else {
      Console.printf("GPS: searching, %u sats | clock %s | bad checksums %lu\n",
                     gps.sats, t, static_cast<unsigned long>(gps.badChecksums));
    }
  }
#endif
  if (alertView.active) {
    Console.printf("In range: %u | Lead: %s \"%s\"\n",
                  static_cast<unsigned>(alertView.count),
                  tierName(alertView.tier), alertView.label);
  }
  Console.println(F("------------------------------------"));
  setSerialBlockingMode(false);
}

// ============================================================
// WEB PAGE: HOME WI-FI MAINTENANCE MODE AND ROAD ACCESS
// ============================================================
#if WEB_UI

WebServer webServer(80);

static const char WEB_UI_HTML[] = R"UIHTML(<!doctype html><html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<meta name="color-scheme" content="light dark">
<title>AirWatch</title>
<style>
:root{--bg:#f6f7f9;--card:#fff;--fg:#1b1f24;--mute:#6a737d;--line:#e1e4e8;--acc:#0b6bcb;--accfg:#fff;
--red:#c62828;--redbg:#fdecea;--amb:#a15c00;--ambbg:#fff4e0;--grn:#1b7a3a;--grnbg:#e7f6ec;--gry:#59636e;--grybg:#eef0f2}
@media (prefers-color-scheme:dark){:root:not([data-theme=light]){--bg:#0f1216;--card:#181c21;--fg:#e6e9ec;--mute:#9aa4ae;--line:#2a3038;
--acc:#5aa9ff;--accfg:#08111c;--red:#ff7b72;--redbg:#3a1714;--amb:#f0b35a;--ambbg:#35260d;--grn:#5fd38a;--grnbg:#12301d;--gry:#a3acb5;--grybg:#22282f}}
:root[data-theme=dark]{--bg:#0f1216;--card:#181c21;--fg:#e6e9ec;--mute:#9aa4ae;--line:#2a3038;
--acc:#5aa9ff;--accfg:#08111c;--red:#ff7b72;--redbg:#3a1714;--amb:#f0b35a;--ambbg:#35260d;--grn:#5fd38a;--grnbg:#12301d;--gry:#a3acb5;--grybg:#22282f}
*{box-sizing:border-box}body{margin:0;overflow-x:hidden;background:var(--bg);color:var(--fg);font:15px/1.45 system-ui,-apple-system,Segoe UI,Roboto,sans-serif}
header{display:flex;flex-wrap:wrap;align-items:center;gap:8px 12px;padding:12px 16px;background:var(--card);border-bottom:1px solid var(--line);position:sticky;top:0;z-index:2}
h1{font-size:18px;margin:0}.pill{white-space:nowrap;font-size:12px;padding:2px 8px;border-radius:99px;background:var(--grybg);color:var(--gry)}
.hb{margin-left:auto;border:1px solid var(--line);background:none;color:var(--mute);border-radius:99px;width:26px;height:24px;font:600 13px system-ui;cursor:pointer}
#theme{border:1px solid var(--line);background:none;color:var(--mute);border-radius:99px;padding:2px 10px;font:12px system-ui;cursor:pointer}
nav{display:flex;gap:2px;width:100%;overflow-x:auto}nav button{flex:1;min-width:0;white-space:nowrap;border:0;background:none;color:var(--mute);padding:6px 10px;border-radius:6px;font:inherit;cursor:pointer}
nav button.on{background:var(--grybg);color:var(--fg);font-weight:600}
@media (max-width:480px){nav button{padding:6px 2px;font-size:14px}}@media (min-width:700px){nav{width:auto;margin-left:8px}nav button{flex:none}}
main{max-width:980px;margin:0 auto;padding:16px}section{display:none}section.on{display:block}
.grid{display:grid;grid-template-columns:repeat(auto-fill,minmax(150px,1fr));gap:10px}
.card{background:var(--card);border:1px solid var(--line);border-radius:10px;padding:12px}
.k{font-size:12px;color:var(--mute)}.card.bad{border-color:var(--red);background:var(--redbg)}.card.bad .v{font-size:14px;color:var(--red)}.v{font-size:20px;font-weight:600;margin-top:2px;word-break:break-word}
.row{display:flex;flex-wrap:wrap;gap:8px;align-items:center;margin:12px 0}
button.b,a.b{border:1px solid var(--line);background:var(--card);color:var(--fg);padding:7px 12px;border-radius:8px;font:inherit;cursor:pointer;text-decoration:none}
button.p{background:var(--acc);border-color:var(--acc);color:var(--accfg)}button.d{color:var(--red);border-color:var(--red)}
button.sm{padding:4px 10px;font-size:13px}button.sel{outline:2px solid var(--acc)}
input[type=text],input[type=search]{font:inherit;padding:7px 10px;border:1px solid var(--line);border-radius:8px;background:var(--card);color:var(--fg);min-width:0;flex:1 1 200px}
details{background:var(--card);border:1px solid var(--line);border-radius:10px;margin:8px 0;overflow:hidden}
summary{padding:10px 12px;cursor:pointer;display:flex;flex-wrap:wrap;gap:6px 10px;align-items:center}
.tag{font-size:12px;font-weight:600;padding:2px 8px;border-radius:6px;white-space:nowrap}
.t-miss{background:var(--redbg);color:var(--red)}.t-false{background:var(--ambbg);color:var(--amb)}
.t-hit{background:var(--grnbg);color:var(--grn)}.t-none{background:var(--grybg);color:var(--gry)}
.meta{color:var(--mute);font-size:13px}.note{font-size:13px;padding:4px 12px;color:var(--fg)}.note b{color:var(--mute);font-weight:500}
.tools{display:flex;flex-wrap:wrap;gap:6px;align-items:center;padding:8px 12px;border-top:1px solid var(--line)}
pre{margin:0;padding:8px 12px;overflow-x:auto;font:12px/1.5 ui-monospace,SFMono-Regular,Menlo,monospace;border-top:1px solid var(--line)}
pre .al{color:var(--red);font-weight:600}pre .ig{color:var(--mute)}pre .ea{color:var(--amb)}pre .hl{background:var(--ambbg)}pre a{color:inherit;text-decoration:underline dotted}
h3{font-size:15px;margin:18px 0 4px}.seg .on{background:var(--grybg);font-weight:600}.mono{font:12px ui-monospace,Menlo,monospace}
.sum{display:flex;flex-wrap:wrap;gap:6px;margin:6px 0 4px}
table{width:100%;border-collapse:collapse;background:var(--card);border:1px solid var(--line);border-radius:10px;overflow:hidden;font-size:13px}
th,td{text-align:left;padding:7px 9px;border-bottom:1px solid var(--line);vertical-align:top}th{color:var(--mute);font-weight:600}
.scroll{overflow-x:auto}pre.console{background:var(--card);border:1px solid var(--line);border-radius:10px;height:55vh;overflow:auto;white-space:pre}.msg{color:var(--mute);margin:10px 0}progress{width:100%;height:10px}code{font-size:12px;word-break:break-all}
</style></head><body>
<header><h1>AirWatch</h1><span class="pill" id="mode">…</span><button id="helpb" class="hb" title="How to use">?</button><button id="theme" title="Theme">Auto</button>
<nav><button data-s="st" class="on">Status</button><button data-s="mk">Marks</button><button data-s="dv">Devices</button><button data-s="cn">Console</button><button data-s="fw">Firmware</button></nav></header>
<main>
<section id="st" class="on">
 <div class="grid" id="cards"></div>
 <div class="row"><button class="b p" id="exit">Exit &amp; resume listening</button><button class="b" id="mute">Mute sounds</button><button class="b" id="reboot">Reboot</button><button class="b" data-c="led" title="Cycles red, green, blue, white, then the alert colours">Test LED</button>
 <select class="b" id="dim" title="Screen and LED brightness"><option value="auto">Brightness: auto (dim after sunset)</option><option value="day">Brightness: always bright</option><option value="night">Brightness: always dim</option></select></div>
 <p class="msg" id="stmsg">While this page is open the board stays here. Wi-Fi detection is paused; Bluetooth detection and the mark button keep working.</p>
</section>
<section id="mk">
 <p class="msg" id="mkRev" hidden>Marks and alerts are sent to your server each time the board gets home, so this page only shows what is new since then. Full history, map and analysis: <a target="_blank" rel="noopener" href="#">review page</a>.</p>
 <div class="row seg"><button class="b sm on" data-v="mkList">All marks</button><button class="b sm" data-v="mkJr">Alert journal</button><button class="b sm" data-v="mkRep">Repeat offenders</button></div>
 <div id="mkList">
 <div class="row"><button class="b" id="reload">Reload</button><a class="b" href="/marks.log?dl=1">Download</a>
 <input type="search" id="q" placeholder="Filter (MAC, name, ALERT, note…)"><button class="b d" id="erase">Erase…</button></div>
 <div class="sum" id="sum"></div><div class="msg" id="mkmsg">Loading…</div><div id="marks"></div>
 </div>
 <div id="mkJr" hidden>
  <div class="row"><button class="b" id="jreload">Reload</button><a class="b" href="/alerts.log?dl=1">Download</a>
  <input type="search" id="jq" placeholder="Filter (name, MAC, tier…)"></div>
  <div class="sum" id="jsum"></div><div class="msg" id="jmsg">Loading…</div>
  <h3>Most frequent</h3><p class="msg">Devices that alerted on the most different drives.</p>
  <div class="scroll"><table><thead><tr><th>Device</th><th>Alerts</th><th>Drives</th><th>Last</th></tr></thead><tbody id="jtop"></tbody></table></div>
  <h3>Every alert, newest first</h3>
  <div class="scroll"><table><thead><tr><th>When</th><th>What</th><th>Signal</th><th>Lasted</th></tr></thead><tbody id="jall"></tbody></table></div>
 </div>
 <div id="mkRep" hidden>
  <h3>Alerted in more than one mark</h3>
  <p class="msg">Each device that was alerting (ALERT / EARLIER lines) in two or more marks, and what you said was there each time. Corrections and notes count.</p>
  <div class="scroll"><table><thead><tr><th>Device</th><th>Marks</th><th>You said</th></tr></thead><tbody id="repA"></tbody></table></div>
  <h3>Heard at police sightings on different drives</h3>
  <p class="msg">Any transmitter, alerting or not, heard in marks where police were there (Missed / Confirmed) on two or more different drives. Ones that are also heard when nothing was there are usually houses along your route. Bluetooth phones change address, so they rarely repeat.</p>
  <div class="scroll"><table><thead><tr><th>Transmitter</th><th>Police drives</th><th>Other drives</th><th>Best signal</th></tr></thead><tbody id="repP"></tbody></table></div>
 </div>
</section>
<section id="dv"><div class="row"><span class="msg" style="margin:0">Devices the detector matched in the last 15 minutes · updates every 5 s</span></div>
 <div class="scroll"><table><thead><tr><th>Tier</th><th>What</th><th>Name</th><th>Signal</th><th>Seen</th><th>Address</th><th>Why</th></tr></thead><tbody id="dvt"></tbody></table></div></section>
<section id="cn">
 <div class="row"><button class="b sm" data-c="t">Telemetry on/off</button><button class="b sm" data-c="d">Tracked devices</button>
 <button class="b sm" data-c="s">Signature hits</button><button class="b sm" data-c="h">Help</button>
 <label class="meta"><input type="checkbox" id="follow" checked> Follow</label><button class="b sm" id="cclear">Clear view</button></div>
 <pre id="con" class="console"></pre>
 <form class="row" id="cform"><input type="text" id="cin" placeholder="Command (h = help)" maxlength="15" autocomplete="off" autocapitalize="off"><button class="b p">Send</button></form>
 <p class="msg">Same output and commands as the USB serial monitor, including detections from before this page opened (the last ~600 lines). The mark log itself is on the Marks tab.</p>
</section>
<section id="hp">
 <div class="card"><h3 style="margin-top:0">The button</h3>
 <table><tbody>
 <tr><td><b>Tap</b></td><td>Mark: <b>police are there</b>. One long beep, about half a second after you let go.</td></tr>
 <tr><td><b>Hold ~1 s</b></td><td>Mark: <b>nothing is there</b>. Two long beeps.</td></tr>
 <tr><td><b>Press again within 10 s</b></td><td>A follow-up mark: everything heard is saved again. Both are kept; on this page you can correct either one.</td></tr>
 <tr><td><b>Three quick taps</b></td><td><b>Mute / unmute</b> alert sounds. Falling beeps = muted, rising = sound on. The screen shows a crossed-out speaker. Stays muted until the power is cut; marks still beep.</td></tr>
 <tr><td><b>Hold 3 s in the first 15 s after power-up</b></td><td>(screen shows HOLD=WEB) Road access: the board makes its own Wi-Fi network for this page. Three rising beeps. Press BOOT only after power is on.</td></tr>
 </tbody></table></div>
 <div class="card" style="margin-top:10px"><h3 style="margin-top:0">What you hear</h3>
 <table><tbody>
 <tr><td>short-short-LONG</td><td>new POLICE target (police-specific signature)</td></tr>
 <tr><td>short-short</td><td>new MAYBE target (vehicle router, broad vendor) · also once at power-on</td></tr>
 <tr><td>single tick</td><td>new MINOR or QUIET target (heard indirectly, or a branch-office router)</td></tr>
 <tr><td>tick-tick … / tick …</td><td>heartbeat while a POLICE / MAYBE target is in range: faster = closer</td></tr>
 </tbody></table></div>
 <div class="card" style="margin-top:10px"><h3 style="margin-top:0">Screen</h3>
 <p class="msg" style="margin:0">Idle: <b>W</b>/<b>B</b> = Wi-Fi / Bluetooth devices heard in the last 30 s; bottom row = last alert and how long ago, or <b>M</b> marks this drive and <b>L</b> storage used. Alerting: POLICE / MAYBE / MINOR and signal in dBm (closer to 0 = nearer, "echo" = heard indirectly), then what matched and how many targets are in range. HOME WEB / ROAD WEB = this page is up; the pin at the top right is the GPS (filled = a fix, hollow = searching, none = no GPS module).</p></div>
 <div class="card" style="margin-top:10px"><h3 style="margin-top:0">Alert journal and GPS</h3>
 <p class="msg" style="margin:0">Every alert is saved on its own when it ends (Marks → Alert journal), no button needed. It keeps about 1,400 alerts and drops the oldest. With a GPS on D7, marks and alerts get the real time and a map link; each alert's map point is where its signal was strongest.</p></div>
 <div class="card" style="margin-top:10px"><h3 style="margin-top:0">Web page</h3>
 <p class="msg" style="margin:0">At home it opens by itself after your Wi-Fi has been in view for a few seconds: http://airwatch.local or the address on the screen. It goes back to listening about 5 s after you drive out of range (at once if the GPS shows you driving), on Exit, or after 15 min idle; after that it stays out of home mode until you have been away 1 min, or the power is cycled. A failed join is retried while parked. Console commands: h help · t telemetry (includes GPS) · r restart / crash history · d devices · s signature hits · m mute · led LED test · 1/2/3 dwell · x leave.</p></div>
</section>
<section id="fw">
 <div class="card"><div class="k">Running build</div><div class="v" id="build">…</div></div>
 <div id="helpers"></div>
 <p class="msg">Make the file on your computer with<br><code>arduino-cli compile --fqbn esp32:esp32:XIAO_ESP32S3:PSRAM=opi --export-binaries ~/airwatch_v2</code><br>
 then pick <code>build/esp32.esp32.XIAO_ESP32S3/airwatch_v2.ino.bin</code> (not the bootloader, partitions or merged file). Download the marks first if you want a copy.</p>
 <div class="row"><input type="file" id="bin" accept=".bin"><button class="b p" id="up">Upload &amp; install</button></div>
 <progress id="prog" max="100" value="0" hidden></progress><div class="msg" id="fwmsg"></div>
</section>
</main>
<script>
const $=s=>document.querySelector(s);
const el=(t,c,x)=>{const e=document.createElement(t);if(c)e.className=c;if(x!=null)e.textContent=x;return e};
const store={get(k){try{return localStorage.getItem(k)}catch(e){return null}},set(k,v){try{localStorage.setItem(k,v)}catch(e){}}};
// ---- theme ----
const TH=['auto','light','dark'];let th=store.get('theme')||'auto';
function applyTheme(){if(th=='auto')document.documentElement.removeAttribute('data-theme');else document.documentElement.dataset.theme=th;
 $('#theme').textContent=th[0].toUpperCase()+th.slice(1)}
$('#theme').onclick=()=>{th=TH[(TH.indexOf(th)+1)%3];store.set('theme',th);applyTheme()};applyTheme();
// ---- tabs ----
let tab='st',dvTimer=null,cnTimer=null;
function show(s){if(!document.getElementById(s))s='st';tab=s;document.querySelectorAll('nav button').forEach(x=>x.classList.toggle('on',x.dataset.s==s));
 document.querySelectorAll('section').forEach(x=>x.classList.toggle('on',x.id==s));store.set('tab',s);
 if(s=='mk'&&!loaded)loadMarks();clearInterval(dvTimer);clearInterval(cnTimer);if(s=='cn'){pollCon();cnTimer=setInterval(pollCon,1500)}if(s=='dv'){loadDev();dvTimer=setInterval(loadDev,5000)}}
document.querySelectorAll('nav button').forEach(b=>b.onclick=()=>show(b.dataset.s));
$('#helpb').onclick=()=>show(tab=='hp'?'st':'hp');
const TZ='America/New_York';   // all times on this page: US Eastern (EST/EDT)
const fmtWhen=iso=>new Date(iso).toLocaleString('en-US', {timeZone:TZ,weekday:'short',month:'short',day:'numeric',hour:'numeric',minute:'2-digit'});
const mapUrl=(la,lo)=>'https://maps.google.com/?q='+la+','+lo;
const fmtS=s=>s<90?s+' s':s<5400?Math.round(s/60)+' min':(s/3600).toFixed(1)+' h';
// ---- status ----
async function status(){try{const j=await (await fetch('/status.json')).json();if(j.review){const e=$('#mkRev');e.hidden=false;e.querySelector('a').href=j.review}
 $('#mode').textContent=j.mode=='road'?'On the road · own network':'Home · Wi-Fi '+j.homeRssi+' dBm';$('#build').textContent=j.build;
 {const hs=$('#helpers');hs.replaceChildren();for(const h of (j.helpers||[])){const c=document.createElement('div');c.className='card';
  const k=document.createElement('div');k.className='k';k.textContent=h.name+(h.chip?' (XIAO '+h.chip.toUpperCase()+')':'');
  const v=document.createElement('div');v.className='v';v.textContent=h.build||'not heard from yet';
  const m=document.createElement('div');m.className='msg';
  m.textContent=(h.up?'connected':'not connected right now')+(h.rolledBack?' · it undid an update that crashed':'')+(h.trial?' · build '+h.trial+' was just sent: it counts once it has run 3 minutes':'')+(h.bad?' · build '+h.bad+' failed on it and is skipped':'')+' · updated by this board at home';
  c.append(k,v,m);hs.append(c)}}
 $('#stmsg').textContent='While this page is open the board stays here. Wi-Fi detection is paused; Bluetooth detection and the mark button keep working. '+
  (j.mode=='road'?'It goes back to listening when you press Exit or after the idle time runs out.':'It goes back to listening a few seconds after you drive out of Wi-Fi range, when you press Exit, or after the idle time runs out.');
 const a=j.alert.active?(j.alert.tier+' · '+j.alert.label+(j.alert.rssi!=null?' · '+j.alert.rssi+' dBm':'')):'none';
 const l=j.last?(j.last.tier+' · '+j.last.label+' · '+fmtS(j.last.ago)+' ago'):'none in 15 min';
 $('#mute').textContent=j.muted?'Turn sound on':'Mute sounds';
 if(j.dim&&document.activeElement!==$('#dim'))$('#dim').value=j.dim;
 const gp=j.gps||{};const gpsTxt=!gp.seen?'Not connected':gp.fix?'Fix · '+gp.sats+' sats'+(gp.spd!=null?' · '+gp.spd+' mph':''):'Searching · '+gp.sats+' sats';
 const c=[['Sound',j.muted?'Muted':'On'],['Brightness',(j.night?'Dimmed':'Full')+' ('+(j.dim||'auto')+')'],['GPS',gpsTxt],['Clock',j.clock?new Date(j.clock).toLocaleString('en-US', {timeZone:TZ,dateStyle:'medium',timeStyle:'short'})+' Eastern':'Not set (needs a GPS fix)'],['Drive','#'+j.drive],['Marks this drive',j.marks],['Mark storage',j.logPct+'% · '+Math.round(j.logBytes/1024)+' KB'],['Full record',(j.seen||0)+' devices this drive'+(j.seenLost?' ('+j.seenLost+' not kept)':'')],
 ['Alert now',a],['Last alert',l],['Heard (30 s)','Wi-Fi '+j.wifi+' · BLE '+j.ble],['Uptime',fmtS(j.uptime)],
 ['Back to listening in',fmtS(j.idleLeft)+' idle'],['Address',j.ip],['Free memory',Math.round(j.heap/1024)+' KB'],
 ['BLE adverts',j.bleAdverts],['Target frames dropped',(j.drops??0)+' Wi-Fi · '+(j.bleDrops??0)+' Bluetooth',(j.drops||j.bleDrops)?1:0],['Obs dropped',j.obsDrops],['Phone adverts held back',j.phoneShed??0],['Last restart',j.lastReset||'?',j.lastResetBad]];
 const g=$('#cards');g.textContent='';c.forEach(([k,v,bad])=>{const d=el('div','card'+(bad?' bad':''));d.append(el('div','k',k),el('div','v',String(v)));g.append(d)});
}catch(e){$('#mode').textContent='offline'}}
status();setInterval(status,3000);
$('#exit').onclick=async()=>{if(!confirm('Leave and go back to listening? The board reboots.'))return;
 await fetch('/exit',{method:'POST',headers:{'X-AirWatch':'1'}});document.body.innerHTML='<main><p>Back to listening. This page will stop responding.</p></main>'};
$('#dim').onchange=e=>sendCmd('dim '+e.target.value);
$('#mute').onclick=async()=>{await fetch('/mute',{method:'POST',headers:{'X-AirWatch':'1'}});status()};
$('#reboot').onclick=async()=>{if(!confirm('Reboot? If you are still home it comes back here in about 15 seconds.'))return;await fetch('/reboot',{method:'POST',headers:{'X-AirWatch':'1'}})};
// ---- marks ----
let loaded=false,MARKS=[],NOTES={};
const KINDS={miss:['Missed','t-miss'],false:['False alarm','t-false'],hit:['Confirmed hit','t-hit'],none:['Nothing, quiet','t-none']};
function kindOf(m){const n=NOTES[m.id]||[];let saw=(m.h.match(/ saw=(\w+)/)||[])[1];const ty=(m.h.match(/ type=(\w+)/)||[])[1];
 n.forEach(x=>{if(x.saw)saw=x.saw});
 if(!saw&&ty=='MISSED')return'miss';if(!saw&&ty=='FALSE_ALARM')return'false';
 const alerting=ty=='DURING_ALERT'||ty=='FALSE_ALARM';
 if(saw=='POLICE')return alerting?'hit':'miss';return alerting?'false':'none'}
async function loadMarks(){loaded=true;$('#mkmsg').textContent='Loading…';
 try{const t=await (await fetch('/marks.log')).text();MARKS=[];NOTES={};let cur=null;
 t.split('\n').forEach(L=>{if(L.startsWith('#MARK')){const g=r=>(L.match(r)||[])[1];cur={h:L,lines:[],id:g(/drive=(\d+)/)+'-'+g(/mark=(\d+)/)};MARKS.push(cur)}
  else if(L.startsWith('#NOTE')){const id=(L.match(/drive=(\d+)/)||[])[1]+'-'+(L.match(/mark=(\d+)/)||[])[1];
   (NOTES[id]=NOTES[id]||[]).push({saw:(L.match(/ saw=(\w+)/)||[])[1],text:(L.match(/ text="(.*)"$/)||[])[1]||''})}
  else if(cur&&L.trim())cur.lines.push(L)});
 if(view=='mkRep')repeats();
 $('#mkmsg').textContent=MARKS.length?MARKS.length+' marks · '+Math.round(t.length/1024)+' KB':'No marks saved.';render()}
 catch(e){$('#mkmsg').textContent='Could not load the log.'}}
function copyText(t){const a=el('textarea');a.value=t;a.style.position='fixed';a.style.opacity='0';document.body.append(a);a.select();
 let ok=false;try{ok=document.execCommand('copy')}catch(e){}a.remove();return ok}
function render(){const q=$('#q').value.trim().toLowerCase(),box=$('#marks');box.textContent='';
 const cnt={miss:0,false:0,hit:0,none:0};MARKS.forEach(m=>cnt[kindOf(m)]++);
 const sm=$('#sum');sm.textContent='';Object.keys(cnt).forEach(k=>{if(cnt[k])sm.append(el('span','tag '+KINDS[k][1],KINDS[k][0]+' '+cnt[k]))});
 MARKS.slice().reverse().forEach(m=>{const g=(re)=>(m.h.match(re)||[])[1];const notes=NOTES[m.id]||[];
  const lines=q?m.lines.filter(x=>x.toLowerCase().includes(q)):m.lines;
  const noteHit=q&&notes.some(n=>n.text.toLowerCase().includes(q));
  if(q&&!lines.length&&!noteHit&&!m.h.toLowerCase().includes(q))return;
  const d=el('details'),s=el('summary'),k=kindOf(m);
  s.append(el('span','tag '+KINDS[k][1],KINDS[k][0]),el('b',null,'Drive '+g(/drive=(\d+)/)+' · mark '+g(/mark=(\d+)/)));
  const lead=g(/ lead="([^"]*)"/)||g(/last_lead="([^"]*)"/);const up=+g(/uptime=(\d+)/);
  const nA=m.lines.filter(x=>x.startsWith('ALERT')&&!x.includes('IGNORED_FLEET')).length;
  const when=g(/ time=(\S+)/);s.append(el('span','meta',(when?fmtWhen(when)+' · ':'')+Math.floor(up/60)+' min into drive · '+g(/heard=(\d+)/)+' heard'+(nA?' · '+nA+' alerting':'')+(lead?' · '+lead:'')+(m.h.includes('followup_of')?' · follow-up':'')));
  d.append(s);notes.forEach(n=>{if(n.text){const p=el('div','note');p.append(el('b',null,'Note: '),document.createTextNode(n.text));d.append(p)}});
  // tools: correct the button, add a note, copy
  const t=el('div','tools');const curSaw=(notes.filter(n=>n.saw).pop()||{}).saw||g(/ saw=(\w+)/);
  const bP=el('button','b sm'+(curSaw=='POLICE'?' sel':''),'Police were there'),bN=el('button','b sm'+(curSaw=='NOTHING'?' sel':''),'Nothing was there');
  const inp=el('input');inp.type='text';inp.placeholder='Add a note (where, what you saw)';inp.maxLength=160;
  const bS=el('button','b sm p','Save note'),bC=el('button','b sm','Copy');
  const post=async(saw,text)=>{const b=new URLSearchParams({drive:g(/drive=(\d+)/),mark:g(/mark=(\d+)/),saw:saw||'',text:text||''});
   const r=await fetch('/note',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded','X-AirWatch':'1'},body:b});
   if(!r.ok)alert(await r.text());else{const open=m.id;await loadMarks();const e=document.querySelector('[data-id="'+open+'"]');if(e)e.open=true}};
  bP.onclick=()=>post('POLICE','');bN.onclick=()=>post('NOTHING','');bS.onclick=()=>{if(inp.value.trim())post('',inp.value.trim())};inp.onkeydown=e=>{if(e.key==='Enter'){e.preventDefault();bS.click()}};
  bC.onclick=()=>{const txt=[m.h,...m.lines].join('\n')+notes.map(n=>'\n#NOTE '+(n.saw?'saw='+n.saw+' ':'')+(n.text?'"'+n.text+'"':'')).join('');
   bC.textContent=copyText(txt)?'Copied':'Copy failed';setTimeout(()=>bC.textContent='Copy',1500)};
  t.append(bP,bN,inp,bS,bC);const la=g(/ lat=(-?[\d.]+)/),lo=g(/ lon=(-?[\d.]+)/);
  if(la&&lo){const a=el('a','b sm','Map');a.href=mapUrl(la,lo);a.target='_blank';a.rel='noopener';t.append(a)}d.append(t);d.dataset.id=m.id;
  // The device lines are only built when a mark is opened (or a filter is on):
  // a big log would otherwise freeze a phone for seconds.
  const fill=()=>{const al=lines.filter(x=>/^(ALERT|EARLIER)/.test(x)),rest=lines.filter(x=>!/^(ALERT|EARLIER)/.test(x));
  const p=el('pre');const add=(x,c)=>{const sp=el('span',c),mm=x.match(/ at=(-?[\d.]+),(-?[\d.]+)/);
   if(!mm){sp.textContent=x+'\n'}else{const i=mm.index+4,a=el('a',null,mm[1]+','+mm[2]);a.href=mapUrl(mm[1],mm[2]);a.target='_blank';a.rel='noopener';
    sp.append(document.createTextNode(x.slice(0,i)),a,document.createTextNode(x.slice(i+mm[0].length-4)+'\n'))}p.append(sp)};add(m.h,'');
  al.forEach(x=>add(x,x.includes('IGNORED_FLEET')?'ig':x.startsWith('ALERT')?'al':'ea'));rest.forEach(x=>add(x,/ alerted=/.test(x)?'hl':''));
  d.append(p)};
  if(q){fill();d.open=true}else d.addEventListener('toggle',()=>{if(d.open&&!d.dataset.f){d.dataset.f=1;fill()}});box.append(d)})}
$('#q').oninput=render;$('#reload').onclick=loadMarks;
$('#erase').onclick=async()=>{const v=prompt('This deletes every saved mark and note. Download first if you want a copy.\nType ERASE to confirm:');
 if(v!=='ERASE')return;const r=await fetch('/erase',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded','X-AirWatch':'1'},body:'confirm=ERASE'});
 alert(r.status==401?'Needs the web password (WEB_USER / WEB_PASSWORD). In road access the sign-in window may not ask for it: open this page in the phone’s browser.':await r.text());loadMarks()};
// ---- alert journal ----
let jLoaded=false,JR=[];
const TIERW={HIGH:['POLICE','t-miss'],LOW:['MAYBE','t-false'],ECHO:['MINOR','t-none'],QUIET:['QUIET','t-none']};
async function loadJournal(){jLoaded=true;$('#jmsg').textContent='Loading…';
 try{const t=await (await fetch('/alerts.log')).text();
 JR=t.split('\n').filter(L=>L.startsWith('A ')).map(L=>{const g=r=>(L.match(r)||[])[1];const at=g(/ at=(-?[\d.]+,-?[\d.]+)/);
  return{L,drive:g(/drive=(\d+)/),up:+g(/ up=(\d+)/),time:g(/ time=(\S+)/),tier:g(/ tier=(\S+)/),src:g(/ src=(\S+)/),mac:g(/ mac=(\S+)/),
  best:g(/ best=(\S+)/),ch:g(/ ch=(\d+)/),dur:+g(/ dur=(\d+)/),label:g(/ label="([^"]*)"/)||'',ssid:g(/ ssid="([^"]*)"/)||'',at,muted:/ muted=yes/.test(L)}});
 $('#jmsg').textContent=JR.length?JR.length+' alerts saved · '+Math.round(t.length/1024)+' KB of 256 KB':'No alerts saved yet.';renderJournal()}
 catch(e){$('#jmsg').textContent='Could not load the journal.'}}
function jWhen(a){return a.time?fmtWhen(a.time):'Drive '+a.drive+' · '+Math.floor(a.up/60)+' min in'}
function jWhat(a){const d=el('td');const tw=TIERW[a.tier]||[a.tier,'t-none'];d.append(el('span','tag '+tw[1],tw[0]),' ',el('span',null,a.label+(a.ssid?' · '+a.ssid:'')));
 const sub=el('div','mono meta',a.src+' '+a.mac+(a.muted?' · muted':''));if(a.at){const m=el('a',null,' · map');m.href=mapUrl(...a.at.split(','));m.target='_blank';m.rel='noopener';sub.append(m)}
 d.append(sub);return d}
function renderJournal(){const q=$('#jq').value.trim().toLowerCase();const rows=q?JR.filter(a=>a.L.toLowerCase().includes(q)):JR;
 const cnt={};rows.forEach(a=>cnt[a.tier]=(cnt[a.tier]||0)+1);const sm=$('#jsum');sm.textContent='';
 Object.keys(cnt).forEach(k=>{const tw=TIERW[k]||[k,'t-none'];sm.append(el('span','tag '+tw[1],tw[0]+' '+cnt[k]))});
 const by={};rows.forEach(a=>{const b=by[a.mac]=by[a.mac]||{a,n:0,drives:new Set()};b.n++;b.drives.add(a.drive);b.a=a});
 const top=Object.values(by).sort((x,y)=>y.drives.size-x.drives.size||y.n-x.n).slice(0,15);const tt=$('#jtop');tt.textContent='';
 top.forEach(b=>{const r=el('tr');r.append(jWhat(b.a),el('td',null,String(b.n)),el('td',null,String(b.drives.size)),el('td',null,jWhen(b.a)));tt.append(r)});
 const ta=$('#jall');ta.textContent='';rows.slice().reverse().slice(0,500).forEach(a=>{const r=el('tr');
  r.append(el('td',null,jWhen(a)),jWhat(a),el('td',null,(a.best=='--'?'echo':a.best+' dBm')+(a.ch?' · ch '+a.ch:'')),el('td',null,fmtS(a.dur)));ta.append(r)})}
$('#jq').oninput=renderJournal;$('#jreload').onclick=loadJournal;
// ---- repeat offenders ----
let view='mkList';
document.querySelectorAll('.seg [data-v]').forEach(b=>b.onclick=()=>{view=b.dataset.v;
 document.querySelectorAll('.seg [data-v]').forEach(x=>x.classList.toggle('on',x==b));
 ['mkList','mkJr','mkRep'].forEach(id=>$('#'+id).hidden=id!=view);
 if(view=='mkRep')repeats();if(view=='mkJr'&&!jLoaded)loadJournal()});
const isPolice=k=>k=='hit'||k=='miss';
function repeats(){const A={},P={};
 MARKS.forEach(m=>{const k=kindOf(m),drive=m.id.split('-')[0];
  m.lines.forEach(L=>{const f=L.split(/\s+/),mac=f[1];if(!mac)return;const g=r=>(L.match(r)||[])[1];
   if(/^(ALERT|EARLIER) /.test(L)){const a=A[mac]=A[mac]||{mac,label:'',ssid:'',tiers:new Set(),marks:new Set(),drives:new Set(),kinds:{}};
    a.label=g(/label="([^"]*)"/)||a.label;a.ssid=g(/ssid="([^"]*)"/)||a.ssid;a.tiers.add(g(/tier=(\S+)/));
    // "nothing there" is about what was alerting at the press, not what had ended (EARLIER)
    if(!a.marks.has(m.id)){a.marks.add(m.id);if(k=='false'&&f[0]=='EARLIER')a.passed=true;else a.kinds[k]=(a.kinds[k]||0)+1}a.drives.add(drive)}
   else if(/^(WIFI|BLE) /.test(L)){const p=P[mac]=P[mac]||{mac,radio:f[0],name:'',pol:new Set(),oth:new Set(),best:-200,alerted:''};
    p.name=g(/(?:ssid|name)="([^"]*)"/)||p.name;const r=+g(/rssi=(-?\d+)/);if(r>p.best)p.best=r;
    p.alerted=g(/alerted=(\S+)/)||p.alerted;(isPolice(k)?p.pol:p.oth).add(drive)}})});
 const ta=$('#repA');ta.textContent='';
 const rows=Object.values(A).filter(a=>a.marks.size>=2).sort((x,y)=>y.drives.size-x.drives.size||y.marks.size-x.marks.size);
 if(!rows.length){const r=el('tr'),c=el('td',null,'Nothing has alerted in more than one mark yet.');c.colSpan=3;r.append(c);ta.append(r)}
 rows.forEach(a=>{const r=el('tr'),d=el('td');d.append(el('div',null,a.label+(a.ssid?' · '+a.ssid:'')),el('div','mono meta',a.mac+' · '+[...a.tiers].join('/')));
  const yk=el('td');Object.keys(a.kinds).forEach(k=>yk.append(el('span','tag '+KINDS[k][1],KINDS[k][0]+' '+a.kinds[k]),' '));
  const pol=(a.kinds.hit||0)+(a.kinds.miss||0),not=(a.kinds.false||0)+(a.kinds.none||0);
  const hint=a.tiers.has('IGNORED_FLEET')?'Silenced fleet':!Object.keys(a.kinds).length?'Had ended before each press.':pol==0?'Never with police: likely fixed. Quiet-list candidate.':not==0&&!a.passed?'Only ever with police: strong lead.':'Mixed.';
  d.append(el('div','meta',hint));r.append(d,el('td',null,a.marks.size+' marks · '+a.drives.size+' drives'),yk);ta.append(r)});
 const tp=$('#repP');tp.textContent='';
 const pr=Object.values(P).filter(p=>p.pol.size>=2).sort((x,y)=>y.pol.size-x.pol.size||x.oth.size-y.oth.size).slice(0,60);
 if(!pr.length){const r=el('tr'),c=el('td',null,'Needs police sightings (Missed / Confirmed marks) on at least two drives.');c.colSpan=4;r.append(c);tp.append(r)}
 pr.forEach(p=>{const r=el('tr'),d=el('td');d.append(el('div',null,(p.name||'(no name)')+(p.alerted?' · alerted '+p.alerted:'')),el('div','mono meta',p.radio+' '+p.mac));
  r.append(d,el('td',null,String(p.pol.size)),el('td',null,String(p.oth.size)),el('td',null,p.best+' dBm'));tp.append(r)})}
// ---- devices ----
async function loadDev(){try{const j=await (await fetch('/devices.json')).json();const t=$('#dvt');t.textContent='';
 if(!j.length){const r=el('tr');const c=el('td',null,'Nothing matched in the last 15 minutes.');c.colSpan=7;r.append(c);t.append(r)}
 j.sort((a,b)=>a.ago-b.ago).forEach(d=>{const r=el('tr');[d.tier,d.label,d.ssid,(d.rssi==null?'echo':d.rssi+' dBm')+(d.src=='WIFI'?' · ch '+d.ch:' · BLE'),
  fmtS(d.ago)+' ago · '+d.seen+'×',d.mac,d.why].forEach(v=>r.append(el('td',null,v)));t.append(r)})}catch(e){}}
// ---- console ----
let conNext=null;
async function pollCon(){try{const r=await fetch('/console'+(conNext!=null?'?since='+conNext:''));const t=await r.text();
 conNext=+r.headers.get('X-Next');if(!t)return;const c=$('#con');c.append(document.createTextNode(t));
 while(c.textContent.length>200000)c.removeChild(c.firstChild);if($('#follow').checked)c.scrollTop=c.scrollHeight}catch(e){}}
async function sendCmd(x){const r=await fetch('/cmd',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded','X-AirWatch':'1'},body:'c='+encodeURIComponent(x)});if(r.status==401)alert('Needs the web password (WEB_USER / WEB_PASSWORD). In road access the sign-in window may not ask for it: open this page in the phone’s browser.');setTimeout(pollCon,300)}
document.querySelectorAll('[data-c]').forEach(b=>b.onclick=()=>sendCmd(b.dataset.c));
$('#cform').onsubmit=e=>{e.preventDefault();const v=$('#cin').value.trim();if(!v)return;
 if(v=='ERASE'&&!confirm('Erase every saved mark?'))return;sendCmd(v);$('#cin').value=''};
$('#cclear').onclick=()=>{$('#con').textContent=''};
// ---- firmware ----
$('#up').onclick=()=>{const f=$('#bin').files[0];if(!f)return alert('Pick the .bin file first.');
 if(!/\.bin$/.test(f.name)||/bootloader|partitions|merged/.test(f.name))return alert('Pick airwatch_v2.ino.bin, not the bootloader, partitions or merged file.');
 const fd=new FormData();fd.append('firmware',f,f.name);const x=new XMLHttpRequest();const pr=$('#prog');pr.hidden=false;
 x.upload.onprogress=e=>{if(e.lengthComputable)pr.value=100*e.loaded/e.total};
 x.onload=()=>{$('#fwmsg').textContent=x.status==200?'Installed. Rebooting… reload this page in about a minute.':x.status==401?'Needs the web password (WEB_USER / WEB_PASSWORD). In road access the sign-in window may not ask for it: open this page in the phone’s browser.':'Failed: '+x.responseText};
 x.onerror=()=>{$('#fwmsg').textContent='Upload interrupted.'};x.open('POST','/update');x.setRequestHeader('X-AirWatch','1');x.send(fd);$('#fwmsg').textContent='Uploading…'};
show(store.get('tab')||'st');
</script></body></html>
)UIHTML";

static void jsonStr(String& out, const char* s) {
  out += '"';
  for (; s && *s; ++s) {
    const char c = *s;
    if (c == '"' || c == '\\') { out += '\\'; out += c; }
    else if (static_cast<unsigned char>(c) < 0x20) out += ' ';
    else out += c;
  }
  out += '"';
}

// Logs page requests: every one for the first few, then a count every 30 s.
static void webLogRequest(bool ok) {
  ++webRequests;
  if (!ok) ++webAuthFails;
  static uint32_t lastSummaryAt = 0, sinceSummary = 0;
  ++sinceSummary;
  const uint32_t now = millis();
  if (webRequests <= 6 || !ok) {
    Console.printf("[WEB] %s %s from %s%s\n", webServer.method() == HTTP_POST ? "POST" : "GET",
                   webServer.uri().c_str(), webServer.client().remoteIP().toString().c_str(),
                   ok ? "" : " - asked for the web login");
  } else if ((now - lastSummaryAt) >= 30000) {
    Console.printf("[WEB] %lu page requests in the last 30 s (total %lu)\n",
                   static_cast<unsigned long>(sinceSummary), static_cast<unsigned long>(webRequests));
    lastSummaryAt = now;
    sinceSummary = 0;
  }
}

// Every POST must carry X-AirWatch: 1. The page's own requests do; a form or
// script on some other website cannot add it without the board's say-so, so
// a cached login cannot be used to erase or reboot from another tab.
static bool webPostAllowed() {
  if (webServer.method() != HTTP_POST || webServer.header("X-AirWatch") == "1") return true;
  webLogRequest(false);
  webServer.send(403, "text/plain", "Use the AirWatch page.");
  return false;
}

static bool webAuth() {
  if (!webPostAllowed()) return false;
  // On the road the board's own WPA2 network already keeps strangers out, and
  // Android's sign-in window does not cope well with a login prompt.
  if (maintRoad || webServer.authenticate(WEB_USER, WEB_PASSWORD)) {
    maintLastRequestAt = millis();     // only a logged-in page keeps it here
    webLogRequest(true);
    return true;
  }
  webLogRequest(false);
  webServer.requestAuthentication(BASIC_AUTH, "AirWatch");
  return false;
}

// Erase, commands and firmware: the web password always, in road access too
// (there the board's Wi-Fi password alone opens the rest of the page).
static bool webAuthAdmin() {
  if (!webPostAllowed()) return false;
  if (webServer.authenticate(WEB_USER, WEB_PASSWORD)) {
    maintLastRequestAt = millis();
    webLogRequest(true);
    return true;
  }
  webLogRequest(false);
  webServer.requestAuthentication(BASIC_AUTH, "AirWatch");
  return false;
}

static const char* tierWord(uint8_t tier) {
  return (tier == TIER_HIGH) ? "POLICE" : (tier == TIER_LOW) ? "MAYBE" : "MINOR";
}

static void webStatus() {
  if (!webAuth()) return;
  const uint32_t now = millis();
  uint16_t wifi = 0, ble = 0;
  countRecentDevices(now, wifi, ble);
  size_t logBytes = 0;
#if ENABLE_MARK_LOG
  if (markLogReady) logBytes = logFileSize(MARK_LOG_PATH) + logFileSize(MARKS_Z_PATH) +   // as stored
                               logFileSize(MARKS_PENDING_PATH) + logFileSize(MARKS_Z_PENDING_PATH);   // not sent yet
#endif
  const uint32_t idle = timeReached(now, maintLastRequestAt) ? now - maintLastRequestAt : 0;
  String j;
  j.reserve(720);
  j += "{\"mode\":"; jsonStr(j, maintRoad ? "road" : "home");
#if AUTO_UPLOAD
  {   // the review page on the log server: UPLOAD_URL without "/upload"
    String r = UPLOAD_URL;
    const int cut = r.lastIndexOf("/upload");
    if (cut > 0) r = r.substring(0, cut);
    j += ",\"review\":"; jsonStr(j, (r + "/").c_str());
  }
#endif
  j += ",\"muted\":"; j += audioMuted ? "true" : "false";
  j += ",\"dim\":\""; j += dimMode == DIM_DAY ? "day" : dimMode == DIM_NIGHT ? "night" : "auto";
  j += "\",\"night\":"; j += nightNow ? "true" : "false";
  j += ",\"gps\":{\"seen\":"; j += gpsSeen(now) ? "true" : "false";
  j += ",\"fix\":"; j += gpsFixFresh(now) ? "true" : "false";
  j += ",\"sats\":"; j += static_cast<int>(gps.sats);
  if (gpsFixFresh(now)) {
    char ll[48];
    snprintf(ll, sizeof(ll), ",\"lat\":%.5f,\"lon\":%.5f,\"spd\":%.0f", gps.lat, gps.lon, gps.speedMph);
    j += ll;
  }
  j += "},\"lastReset\":"; jsonStr(j, lastResetText);
  j += ",\"lastResetBad\":"; j += lastResetBad ? "true" : "false";
  j += ",\"clock\":";
  if (clockValid()) { char t[24]; isoTime(t, sizeof(t), time(nullptr)); jsonStr(j, t); } else j += "null";
  j += ",\"homeRssi\":"; j += maintRoad ? 0 : static_cast<int>(WiFi.RSSI());
  j += ",\"ip\":"; jsonStr(j, (maintRoad ? WiFi.softAPIP() : WiFi.localIP()).toString().c_str());
  j += ",\"build\":"; jsonStr(j, AIRWATCH_BUILD " (" __DATE__ " " __TIME__ ")");
#if ENABLE_LINK
  // The three-board build's helpers, for the Firmware tab: what each said in
  // its last HELLO, and whether it is talking now.
  j += ",\"helpers\":[";
  bool firstHelper = true;
  for (LinkPeer* p : {&linkBt, &linkC5}) {
    LinkHello h;
    portENTER_CRITICAL(&linkMux);
    h = p->hello;
    portEXIT_CRITICAL(&linkMux);
    h.build[sizeof(h.build) - 1] = '\0';
    if (!firstHelper) j += ",";
    firstHelper = false;
    j += "{\"name\":"; jsonStr(j, p->role == LINK_ROLE_BT ? "Bluetooth board" : "5 GHz board");
    j += ",\"chip\":"; jsonStr(j, linkChipName(h.chip));
    j += ",\"build\":"; jsonStr(j, h.build);
    j += ",\"up\":"; j += p->up ? "true" : "false";
    j += ",\"rolledBack\":"; j += h.rolledBack ? "true" : "false";
    j += ",\"bad\":"; jsonStr(j, p->bad);
    j += ",\"trial\":"; jsonStr(j, p->trial);
    j += "}";
  }
  j += "]";
#endif
  j += ",\"drive\":"; j += bootCount;
  j += ",\"marks\":"; j += static_cast<int>(markCount);
  j += ",\"logPct\":"; j += static_cast<int>(markLogPercent);
  j += ",\"logBytes\":"; j += static_cast<unsigned long>(logBytes);
  j += ",\"car\":"; jsonStr(j, CAR_NAME);
  j += ",\"seen\":"; j += static_cast<unsigned long>(seenLinesTotal);        // full record: devices this drive
  j += ",\"seenLost\":"; j += static_cast<unsigned long>(seenLinesLost);
  j += ",\"uptime\":"; j += now / 1000UL;
  j += ",\"idleLeft\":"; j += (idle < MAINT_IDLE_MS) ? (MAINT_IDLE_MS - idle) / 1000UL : 0;
  j += ",\"wifi\":"; j += static_cast<int>(wifi);
  j += ",\"ble\":"; j += static_cast<int>(ble);
  j += ",\"heap\":"; j += static_cast<unsigned long>(esp_get_free_internal_heap_size());
  j += ",\"bleAdverts\":"; j += static_cast<unsigned long>(bleAdvertsSeen);
  j += ",\"obsDrops\":"; j += static_cast<unsigned long>(obsDrops);
  j += ",\"phoneShed\":"; j += static_cast<unsigned long>(phoneShed);
  j += ",\"drops\":"; j += static_cast<unsigned long>(totalDrops);
  j += ",\"bleDrops\":"; j += static_cast<unsigned long>(bleDrops);
  j += ",\"alert\":{\"active\":"; j += alertView.active ? "true" : "false";
  if (alertView.active) {
    j += ",\"tier\":"; jsonStr(j, alertView.quiet ? "QUIET" : tierWord(alertView.tier));
    j += ",\"label\":"; jsonStr(j, alertView.label);
    j += ",\"rssi\":"; if (alertView.hasRssi && !alertView.echoOnly) j += static_cast<int>(alertView.rssi); else j += "null";
  }
  j += "},\"last\":";
  if (lastAlertValid && (now - lastAlertAt) < MARK_HISTORY_MS) {
    j += "{\"tier\":"; jsonStr(j, lastAlert.quiet ? "QUIET" : tierWord(lastAlert.tier));
    j += ",\"label\":"; jsonStr(j, lastAlert.label);
    j += ",\"ago\":"; j += (now - lastAlertAt) / 1000UL; j += "}";
  } else {
    j += "null";
  }
  j += "}";
  webServer.send(200, "application/json", j);
}

static void webDevices() {
  if (!webAuth()) return;
  const uint32_t now = millis();
  String j = "[";
  bool first = true;
  for (size_t k = 0; k < DEVICE_CACHE_SIZE; ++k) {
    const TrackedDevice& d = deviceCache[k];
    if (!d.valid || (now - d.lastSeen) >= MARK_HISTORY_MS) continue;
    char mac[18], why[112];
    snprintf(mac, sizeof(mac), "%02X:%02X:%02X:%02X:%02X:%02X",
             d.mac[0], d.mac[1], d.mac[2], d.mac[3], d.mac[4], d.mac[5]);
    formatReasonCodes(d.reasonMask, why, sizeof(why));
    if (!first) j += ',';
    first = false;
    j += "{\"mac\":"; jsonStr(j, mac);
    j += ",\"tier\":"; jsonStr(j, d.suppressed ? "IGNORED_FLEET" : shownTierName(d.tier, d.quietCap));
    j += ",\"src\":"; jsonStr(j, d.src == SRC_BLE ? "BLE" : "WIFI");
    j += ",\"rssi\":"; if (d.hasRssi) j += static_cast<int>(fp8ToRssi(d.smoothedRssiFp8)); else j += "null";
    j += ",\"ch\":"; j += static_cast<int>(d.channel);
    j += ",\"ago\":"; j += (now - d.lastSeen) / 1000UL;
    j += ",\"seen\":"; j += static_cast<int>(d.sightings);
    j += ",\"label\":"; jsonStr(j, d.label ? d.label : "");
    j += ",\"ssid\":"; jsonStr(j, d.ssid);
    j += ",\"why\":"; jsonStr(j, why);
    j += "}";
  }
  j += "]";
  webServer.send(200, "application/json", j);
}

// Uploads (web page and ArduinoOTA) block loop() for their whole length:
// stop the BLE scan meanwhile so flash writes don't share the radio.
// A good upload reboots; a failed one restarts the scan.
static void uploadPause() {
  audioStop();
#if ENABLE_BLE_SCAN
  if (bleReady) {                        // whatever the flag says: it must not be scanning now
    NimBLEScan* scan = NimBLEDevice::getScan();
    if (scan && scan->isScanning()) scan->stop();
  }
#endif
  uploadPaused = true;
}
static void uploadResume() {   // also called for errors before any start (e.g. OTA wrong password)
  if (!uploadPaused) return;
  uploadPaused = false;                // before bleStartScan(), which does nothing while paused
#if ENABLE_BLE_SCAN
  if (bleReady) bleStartScan();
#endif
}

static void webMarkLog() {
  if (!webAuth()) return;
  audioStop();
#if ENABLE_MARK_LOG
  if (markLogReady) {
    if (webServer.hasArg("dl")) {
      char cd[80];
      snprintf(cd, sizeof(cd), "attachment; filename=\"airwatch-marks-drive%lu.log\"",
               static_cast<unsigned long>(bootCount));
      webServer.sendHeader("Content-Disposition", cd);
    }
    webServer.setContentLength(CONTENT_LENGTH_UNKNOWN);   // unpacked as it goes: length not known
    webServer.send(200, "text/plain; charset=utf-8", "");
    // First the copy an upload set aside and could not send (uploadLog): those
    // marks are still on the board, but the Marks tab showed none of them until
    // the next arrival got them through.
    readLogText(MARKS_PENDING_PATH, MARKS_Z_PENDING_PATH, [](void*, const uint8_t* p, size_t n) -> bool {
      webServer.sendContent(reinterpret_cast<const char*>(p), n);
      return webServer.client().connected();
    }, nullptr);
    readLogText(MARK_LOG_PATH, MARKS_Z_PATH, [](void*, const uint8_t* p, size_t n) -> bool {
      webServer.sendContent(reinterpret_cast<const char*>(p), n);
      return webServer.client().connected();
    }, nullptr);
    webServer.sendContent("");
    return;
  }
#endif
  webServer.send(200, "text/plain", "");
}

// Both journal files, oldest first, as one download.
static void webJournal() {
  if (!webAuth()) return;
  audioStop();
  if (webServer.hasArg("dl")) {
    char cd[80];
    snprintf(cd, sizeof(cd), "attachment; filename=\"airwatch-alerts-drive%lu.log\"",
             static_cast<unsigned long>(bootCount));
    webServer.sendHeader("Content-Disposition", cd);
  }
  webServer.setContentLength(CONTENT_LENGTH_UNKNOWN);
  webServer.send(200, "text/plain; charset=utf-8", "");
#if ENABLE_MARK_LOG
  if (markLogReady) {
    static char chunk[1024];
    // the copies an upload set aside and could not send are older: first
    for (const char* path : {ALERTS_PENDING_OLD_PATH, ALERTS_PENDING_PATH, JOURNAL_OLD_PATH, JOURNAL_PATH}) {
      File f = LittleFS.open(path, FILE_READ);
      if (!f) continue;
      while (f.available()) {
        const size_t n = f.read(reinterpret_cast<uint8_t*>(chunk), sizeof(chunk));
        if (n == 0) break;
        webServer.sendContent(chunk, n);
      }
      f.close();
    }
  }
#endif
  webServer.sendContent("");
}

static void webErase() {
  if (!webAuthAdmin()) return;
#if ENABLE_MARK_LOG
  if (webServer.arg("confirm") == "ERASE") {
    eraseMarkLog();
    webServer.send(200, "text/plain", "Mark log erased.");
    return;
  }
#endif
  webServer.send(400, "text/plain", "Not erased: confirmation missing.");
}

static bool allDigits(const String& v) {
  if (v.length() == 0 || v.length() > 9) return false;
  for (size_t i = 0; i < v.length(); ++i) if (!isdigit(static_cast<unsigned char>(v[i]))) return false;
  return true;
}

// Adds a note to a mark, or corrects what you saw:
//   #NOTE drive=25 mark=1 saw=POLICE text="Henrico cruiser, traffic stop"
// Appended to the log, so nothing already saved is changed.
static void webNote() {
  if (!webAuth()) return;
#if ENABLE_MARK_LOG
  const String drive = webServer.arg("drive"), mark = webServer.arg("mark");
  const String saw = webServer.arg("saw");
  String text = webServer.arg("text");
  if (!allDigits(drive) || !allDigits(mark)) { webServer.send(400, "text/plain", "Bad mark number."); return; }
  if (saw.length() && saw != "POLICE" && saw != "NOTHING") { webServer.send(400, "text/plain", "Bad choice."); return; }
  if (text.length() > 160) text = text.substring(0, 160);
  char clean[161];
  size_t n = 0;
  for (size_t i = 0; i < text.length() && n < sizeof(clean) - 1; ++i) {
    const char c = text[i];
    clean[n++] = (c == '"') ? '\'' : (c >= 0x20 && c < 0x7F) ? c : ' ';
  }
  clean[n] = '\0';
  if (!saw.length() && n == 0) { webServer.send(400, "text/plain", "Nothing to save."); return; }
  if (!markLogReady || markLogFreeBytes() <= MARK_LOG_RESERVE_BYTES) {
    webServer.send(507, "text/plain", "Mark storage is full.");
    return;
  }
  LogWriter f(MARK_LOG_PATH, MARKS_Z_PATH);
  if (!f.ok()) { webServer.send(500, "text/plain", "Could not open the log."); return; }
  f.printf("#NOTE drive=%s mark=%s", drive.c_str(), mark.c_str());
  if (saw.length()) f.printf(" saw=%s", saw.c_str());
  if (n)            f.printf(" text=\"%s\"", clean);
  f.print("\n");
  if (!f.close()) { webServer.send(507, "text/plain", "Mark storage is full."); return; }
  markLogRefreshUsage();
  webServer.send(200, "text/plain", "Saved.");
#else
  webServer.send(404, "text/plain", "No mark log in this build.");
#endif
}

// Console tab: GET /console?since=N returns what was printed after byte N
// (X-Next = the N to ask for next). POST /cmd runs one command.
static void webConsole() {
  if (!webAuth()) return;
  if (!consoleRing) { webServer.sendHeader("X-Next", "0"); webServer.send(200, "text/plain", ""); return; }
  const uint32_t total = consoleWritten;
  uint32_t since = webServer.hasArg("since") ? strtoul(webServer.arg("since").c_str(), nullptr, 10) : 0;
  if (since > total) since = total < consoleRingSize ? 0 : total - consoleRingSize;   // device rebooted
  if (total - since > consoleRingSize) since = total - consoleRingSize;                // fell behind
  uint32_t n = total - since;
  if (n > 16384) n = 16384;                                                            // one chunk per poll
  // Straight out of the ring, in at most two slices: no copy, no big heap block.
  const uint32_t start = since % consoleRingSize;
  const uint32_t first = std::min<uint32_t>(n, consoleRingSize - start);
  webServer.sendHeader("X-Next", String(since + n));
  webServer.sendHeader("Cache-Control", "no-store");
  webServer.setContentLength(n);
  webServer.send(200, "text/plain; charset=utf-8", "");
  if (first > 0) webServer.sendContent(consoleRing + start, first);
  if (n > first) webServer.sendContent(consoleRing, n - first);
}
static void webCmd() {
  if (!webAuthAdmin()) return;
  String c = webServer.arg("c");
  c.trim();
  if (c.length() == 0 || c.length() > 15) { webServer.send(400, "text/plain", "Bad command"); return; }
  webServer.send(200, "text/plain", "OK");   // reply first: x / w may reboot or switch networks
  runCommand(c.c_str(), true);
}

// Firmware upload: application slot only (the mark log storage is untouched).
// Only this board's firmware: a helper board's build, or any other sketch for
// the same chip, used to be installed and started, and without a web page or
// an update check of its own only USB got the board back. The file is
// searched for this firmware's own text while it is written (airwatch_guard.h)
// and dropped before the last step if it has none.
static bool uploadAuthed = false;
static bool uploadNotOurs = false;
static MarkScan uploadMark(FW_MARK), uploadMarkOld(FW_MARK_OLD);
static void webUpdateChunk() {
  HTTPUpload& up = webServer.upload();
  if (up.status == UPLOAD_FILE_START) {
    uploadNotOurs = false;
    uploadMark.reset();
    uploadMarkOld.reset();
    uploadAuthed = webServer.header("X-AirWatch") == "1" &&
                   webServer.authenticate(WEB_USER, WEB_PASSWORD);     // in road access too
    if (!uploadAuthed) return;
    maintLastRequestAt = millis();
    Console.printf("[WEB] firmware upload: %s\n", up.filename.c_str());
    uploadPause();
    if (!Update.begin(UPDATE_SIZE_UNKNOWN, U_FLASH)) {
      Update.printError(Console);
      uploadResume();                      // nothing will be written: Bluetooth back now, not at the end
    }
  } else if (!uploadAuthed) {
    return;
  } else if (up.status == UPLOAD_FILE_WRITE) {
    maintLastRequestAt = millis();
    if (!Update.isRunning()) return;       // it never started (or already failed): the reply says why
    uploadMark.feed(up.buf, up.currentSize);
    uploadMarkOld.feed(up.buf, up.currentSize);
    if (Update.write(up.buf, up.currentSize) != up.currentSize) Update.printError(Console);
  } else if (up.status == UPLOAD_FILE_END) {
    if (Update.isRunning() && !uploadMark.found() && !uploadMarkOld.found()) {
      uploadNotOurs = true;
      Update.abort();
      uploadResume();
      Console.printf("[WEB] %s is not this board's firmware (a helper board's file, or another sketch?) - "
                     "not installed\n", up.filename.c_str());
    } else {
      // "on trial" is noted before the step that makes the new build the one to
      // start, and taken back if that step fails (see markUpdatePending)
      if (Update.isRunning()) markUpdatePending();
      if (!Update.end(true)) { unmarkUpdatePending(); Update.printError(Console); uploadResume(); }
    }
  } else if (up.status == UPLOAD_FILE_ABORTED) {
    Update.abort();
    uploadResume();
  }
}
static void webUpdateDone() {
  const bool authed = uploadAuthed;
  uploadAuthed = false;                    // never carried over to the next request
  if (!webPostAllowed()) return;           // 403, not a login prompt, without the page's header
  if (!authed) {
    // logged in but no file came with it: a bad request, not a login prompt
    if (webServer.authenticate(WEB_USER, WEB_PASSWORD)) webServer.send(400, "text/plain", "No firmware file");
    else webServer.requestAuthentication(BASIC_AUTH, "AirWatch");
    return;
  }
  if (uploadNotOurs) {
    uploadNotOurs = false;
    webServer.send(400, "text/plain", "Not installed: that file is not the AirWatch main board's firmware "
                                      "(a helper board's file, or another sketch?). Nothing was changed.");
    return;
  }
  if (Update.hasError() || !Update.isFinished()) {
    webServer.send(500, "text/plain", String("Update failed: ") + Update.errorString());
    return;
  }
  webServer.send(200, "text/plain", "OK");
  Console.println(F("[WEB] firmware installed, rebooting"));   // FW_MARK_OLD (airwatch_guard.h): keep the wording
  webActiveMagic = 0;
  delay(500);
#if ENABLE_MARK_LOG
  journalFlushOngoing();
#endif
  ESP.restart();   // not locked: if still at home it comes back to the page
}

DNSServer dnsServer;

// Wi-Fi events, noted in the Wi-Fi event task and printed from loop().
// Registered before joining / opening the network, so a failed home join
// shows its reason at once instead of only timing out.
static void maintRegisterEvents() {
  static bool registered = false;
  if (registered) return;
  registered = true;
  WiFi.onEvent([](arduino_event_id_t e, arduino_event_info_t info) {
    switch (e) {
      case ARDUINO_EVENT_WIFI_AP_STACONNECTED:
        for (int i = 0; i < 6; ++i) webEvtMac[i] = info.wifi_ap_staconnected.mac[i];
        __atomic_fetch_or(&webEvtFlags, 1U, __ATOMIC_RELAXED); break;
      case ARDUINO_EVENT_WIFI_AP_STAIPASSIGNED:
        webEvtIp = info.wifi_ap_staipassigned.ip.addr;
        __atomic_fetch_or(&webEvtFlags, 2U, __ATOMIC_RELAXED); break;
      case ARDUINO_EVENT_WIFI_AP_STADISCONNECTED:
        __atomic_fetch_or(&webEvtFlags, 4U, __ATOMIC_RELAXED); break;
      case ARDUINO_EVENT_WIFI_STA_CONNECTED:            // associated; the address comes next
        maintAssocAt = millis();
        break;
      case ARDUINO_EVENT_WIFI_STA_DISCONNECTED:
        maintAssocAt = 0;
        webEvtReason = info.wifi_sta_disconnected.reason;
        __atomic_fetch_or(&webEvtFlags, 8U, __ATOMIC_RELAXED); break;
      default: break;
    }
  });
}

static void maintStartServices() {
  if (maintRoad) {
    // Captive portal: every name resolves to the board, and the "is there
    // internet?" checks of Android / iOS / Windows get sent to the page, so
    // the phone offers "Sign in to network" and opens it there.
    dnsServer.start(53, "*", WiFi.softAPIP());
    for (const char* path : {"/generate_204", "/gen_204", "/hotspot-detect.html", "/library/test/success.html",
                             "/connecttest.txt", "/ncsi.txt", "/redirect", "/canonical.html"}) {
      webServer.on(path, []() {
        webServer.sendHeader("Location", "http://192.168.4.1/", true);
        webServer.send(302, "text/plain", "");
      });
    }
  }
  ArduinoOTA.setHostname(DEVICE_HOSTNAME);
  ArduinoOTA.setPassword(WEB_PASSWORD);
  // "On trial" is noted at the start and taken back on any error: the library
  // makes the new build the one to start, and only then calls onEnd, so a
  // note written there could be missed by a power cut (see markUpdatePending).
  // (The library hands the file over only as a whole: what arrives this way
  // cannot be checked for being this board's firmware, as the web page's is.)
  ArduinoOTA.onStart([]() { Console.println(F("[OTA] wireless upload starting")); uploadPause(); markUpdatePending(); });
  ArduinoOTA.onError([](ota_error_t e) {
    Console.printf("[OTA] error %u\n", static_cast<unsigned>(e));
    unmarkUpdatePending();
    uploadResume();
  });
  ArduinoOTA.begin();                     // also starts mDNS: http://airwatch.local
  MDNS.addService("http", "tcp", 80);

  // Sent straight from flash (no 37 KB copy in RAM).
  webServer.on("/", HTTP_GET, []() {
    if (webAuth()) webServer.send_P(200, "text/html", WEB_UI_HTML, sizeof(WEB_UI_HTML) - 1);
  });
  webServer.on("/status.json", HTTP_GET, webStatus);
  webServer.on("/devices.json", HTTP_GET, webDevices);
  webServer.on("/marks.log", HTTP_GET, webMarkLog);
  webServer.on("/alerts.log", HTTP_GET, webJournal);
  webServer.on("/erase", HTTP_POST, webErase);
  webServer.on("/note", HTTP_POST, webNote);
  webServer.on("/console", HTTP_GET, webConsole);
  webServer.on("/mute", HTTP_POST, []() {
    if (!webAuth()) return;
    toggleMute(millis());
    webServer.send(200, "text/plain", audioMuted ? "muted" : "sound on");
  });
  webServer.on("/cmd", HTTP_POST, webCmd);
  webServer.on("/update", HTTP_POST, webUpdateDone, webUpdateChunk);
  webServer.on("/exit", HTTP_POST, []() {
    if (!webAuth()) return;
    webServer.send(200, "text/plain", "OK");
    delay(300);
    maintExit("web page", MAINT_EXIT_LOCK);
  });
  webServer.on("/reboot", HTTP_POST, []() {
    if (!webAuth()) return;
    webServer.send(200, "text/plain", "OK");
    webActiveMagic = 0;
    delay(300);
#if ENABLE_MARK_LOG
    journalFlushOngoing();
#endif
    ESP.restart();
  });
  webServer.onNotFound([]() {
    if (maintRoad) {                       // any other address on the road: the page
      webServer.sendHeader("Location", "http://192.168.4.1/", true);
      webServer.send(302, "text/plain", "");
      return;
    }
    webServer.send(404, "text/plain", "Not found");
  });
  static const char* headerKeys[] = {"X-AirWatch"};
  webServer.collectHeaders(headerKeys, 1);
  webServer.begin();
}

// Leaving is a reboot: the cleanest way back to a sniffer that is exactly
// as it was at power-on. lock = do not come back until away from home.
// LOCK  (Exit, idle, command): not again until away HOME_RELEASE_MS.
// LEAVE (drove off): the same, or sooner once home is strong and steady again.
// RETRY (join failed): try again while parked, 20 s, 40 s, 80 s ... 5 min.
static void maintExit(const char* why, uint8_t how) {
  Console.printf("[WEB] leaving web mode (%s), rebooting into listening\n", why);
#if HOME_SYNC
  if (!maintRoad) homeLog(millis(), "left: %s", why);
#endif
  webActiveMagic = 0;
  maintLockMagic = (how == MAINT_EXIT_LOCK) ? MAINT_LOCK_MAGIC
                 : (how == MAINT_EXIT_LEAVE) ? MAINT_LEAVE_MAGIC : 0;
  if (how == MAINT_EXIT_RETRY) {
    if (maintRetryMagic != MAINT_RETRY_MAGIC) { maintRetryCount = 0; homeJoinTurn = 0; }
    maintRetryMagic = MAINT_RETRY_MAGIC;
    if (maintRetryCount < 16) ++maintRetryCount;
    ++homeJoinTurn;
  } else {
    maintRetryMagic = 0;
  }
  delay(100);
#if ENABLE_MARK_LOG
  journalFlushOngoing();
#endif
  ESP.restart();
}

// Road access: the board's own password-protected Wi-Fi network.
static void roadEnter(uint32_t now) {
  if (strlen(ROAD_AP_PASSWORD) < 8) {
    Console.println(F("[WEB] road access needs ROAD_AP_PASSWORD (or WEB_PASSWORD) of 8+ characters"));
    showNotice("NO ROAD WEB", "password < 8 chars", now);
    return;
  }
  // The example file's password, which anyone can read in the repository: the
  // network is not opened with it (it leads to the page, and the page to
  // installing firmware).
  if (secretIsExample(ROAD_AP_PASSWORD)) {
    Console.println(F("[WEB] road access is OFF: its password is still the one from secrets.example.h - "
                      "set your own ROAD_AP_PASSWORD (or WEB_PASSWORD) in secrets.h"));
    showNotice("NO ROAD WEB", "example password", now);
    return;
  }
  loopWatchdog(LOOP_WDT_WEB_MS);
#if ENABLE_MARK_LOG
  seenFlushEntering(now, "road access");
#endif
  Console.printf("[WEB] road access: join Wi-Fi \"%s\" (password = ROAD_AP_PASSWORD), then tap \"Sign in\" or open http://192.168.4.1\n", ROAD_AP_SSID);
  webActiveMagic = WEB_ACTIVE_MAGIC;
  esp_wifi_set_promiscuous(false);
  maintRegisterEvents();
  WiFi.mode(WIFI_AP);
  WiFi.softAP(ROAD_AP_SSID, ROAD_AP_PASSWORD, 6, 0, 2);   // channel 6, visible, max 2 phones
  WiFi.setTxPower(WEB_TX_POWER_ROAD);
  Console.printf("[WEB] network \"%s\" is up on %s, channel 6\n", ROAD_AP_SSID, WiFi.softAPIP().toString().c_str());
  maintActive        = true;
  maintRoad          = true;
  maintConnected     = true;
  maintStartedAt     = now;
  maintLastRequestAt = now;
  maintStartServices();
  audioPlay(JINGLE_ROAD, sizeof(JINGLE_ROAD) / sizeof(Note), AUDIO_PRIO_BOOT, now);
  lastRenderedState = DisplaySnapshot{};
}

#if HOME_SYNC
// Stop passive Wi-Fi listening and join the home network. Bluetooth
// detection, alerts and the mark button carry on.
// Join home Wi-Fi without knowing the channel. With HOME_WIFI_BSSID set, only
// those access points are ever tried, one at a time: the one heard most
// recently (its beacons pass the same list), else the listed ones in turn. Even
// trying to log in to a look-alike network with your name would hand it a WPA2
// handshake that can be cracked offline, so the name alone is never enough.
// Returns false when there is nothing it may join (a HOME_WIFI_BSSID it could
// not read): then it does not try at all.
// Which listed access point to join (index into homeBssidList). The first
// try goes to the one heard most recently (it is beaconing), and so does that
// try's fallback (on every channel: usually only the channel was off). Each
// failed try after that moves one further down the list from it, wrapping
// round: heard, heard + 1, heard + 2 ... so every listed one gets its turn
// (one that is heard from the driveway but will not take us, one out of reach).
static int homeListedIndex(const uint8_t* b) {
  for (uint8_t i = 0; i < homeBssidCount; ++i)
    if (memcmp(homeBssidList[i], b, 6) == 0) return i;
  return -1;
}
static uint8_t homeJoinPick(const uint8_t* heardBssid) {
  const uint32_t turn = (maintRetryMagic == MAINT_RETRY_MAGIC) ? homeJoinTurn : 0;
  const int heard = homeListedIndex(heardBssid);
  return static_cast<uint8_t>((static_cast<uint32_t>(heard >= 0 ? heard : 0) + turn) % homeBssidCount);
}

static bool homeJoinAnyChannel() {
  WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);   // finds it on whatever channel it is on
  if (!homeBssidFilter) {
    WiFi.begin(HOME_WIFI_SSID, HOME_WIFI_PASSWORD);   // no list: the strongest with this name
    return true;
  }
  if (homeBssidCount == 0) {                   // a list was given but none of it could be read
    Console.println(F("[HOME] HOME_WIFI_BSSID has no address it could read: not joining by name alone"));
    return false;
  }
  uint8_t bssid[6];
  portENTER_CRITICAL(&homeBestMux);
  memcpy(bssid, const_cast<const uint8_t*>(homeBestBssid), 6);
  portEXIT_CRITICAL(&homeBestMux);
  const uint8_t pick = homeJoinPick(bssid);
  memcpy(bssid, homeBssidList[pick], 6);
  Console.printf("[HOME] joining listed access point %u of %u (%02X:%02X:%02X:%02X:%02X:%02X)\n",
                 static_cast<unsigned>(pick + 1), static_cast<unsigned>(homeBssidCount),
                 bssid[0], bssid[1], bssid[2], bssid[3], bssid[4], bssid[5]);
  WiFi.begin(HOME_WIFI_SSID, HOME_WIFI_PASSWORD, 0, bssid);
  return true;
}

// Joined: is it really one of the listed access points? (Checked before the
// web page, the upload token or anything else goes out.)
static bool homeJoinedListedAp() {
  if (!homeBssidFilter) return true;
  const uint8_t* b = WiFi.BSSID();
  if (!b) return false;
  for (uint8_t i = 0; i < homeBssidCount; ++i)
    if (memcmp(homeBssidList[i], b, 6) == 0) return true;
  return false;
}

static void maintEnter(uint32_t now, const char* why) {
#if HOME_SYNC
  // A HOME_WIFI_BSSID with nothing readable: there is nothing it may join, so
  // home mode never starts (no Wi-Fi or Bluetooth stopped for a join that
  // cannot happen). Said once; fix secrets.h.
  if (homeBssidFilter && homeBssidCount == 0) {
    static bool said = false;
    if (!said) {
      said = true;
      Console.println(F("[HOME] HOME_WIFI_BSSID has no address it could read: home Wi-Fi is off until it is fixed"));
    }
    return;
  }
#endif
  loopWatchdog(LOOP_WDT_WEB_MS);         // uploads / updates can legitimately take a while
#if ENABLE_MARK_LOG
  if (!maintActive) seenFlushEntering(now, "home");   // before the upload: everything still open goes in
#endif
  homeGuardArrival();                    // an unproven new build: one more arrival (may go back)
#if HOME_SYNC
  {
    const HomeArea area = homeArea(now);
    strncpy(arrivalArea, area == AREA_INSIDE ? "inside" : area == AREA_NEAR ? "near" : "nofix", sizeof(arrivalArea) - 1);
    arrivalHomeM = (homePosKnown && gpsFixFresh(now))
        ? static_cast<int>(metersBetween(static_cast<float>(gps.lat), static_cast<float>(gps.lon), homeLat, homeLon)) : -1;
  }
  homeLog(now, "joining \"%s\" (%s)", HOME_WIFI_SSID, why);
#else
  Console.printf("[HOME] entering maintenance (%s): joining \"%s\"\n", why, HOME_WIFI_SSID);
#endif
  webActiveMagic = WEB_ACTIVE_MAGIC;
  esp_wifi_set_promiscuous(false);
  WiFi.setHostname(DEVICE_HOSTNAME);
  WiFi.setAutoReconnect(true);
  // Mesh (UniFi etc.): look on every channel and join the strongest access
  // point with this name, not the first one heard. (Not for the fast join
  // below, which goes straight to the one just heard.)
  WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
  WiFi.setSortMethod(WIFI_CONNECT_AP_BY_SIGNAL);
  WiFi.setTxPower(WEB_TX_POWER_HOME);
  esp_wifi_set_inactive_time(WIFI_IF_STA, 3);   // notice a vanished router in 3 s, not ~6
  maintRegisterEvents();
  // Straight to the strongest access point just heard: no all-channel scan.
  // Falls back to a full scan after MAINT_FAST_JOIN_MS (maintTick).
  maintAssocAt = 0;
#ifdef HOME_STATIC_IP
  // A fixed address (reserved for the board in the router) skips asking for
  // one - usually the slowest part of joining.
  {
    IPAddress ip, gw, mask(255, 255, 255, 0), dns;
    bool ok = ip.fromString(HOME_STATIC_IP);
#ifdef HOME_GATEWAY
    ok = gw.fromString(HOME_GATEWAY) && ok;
#else
    gw = IPAddress(ip[0], ip[1], ip[2], 1);
#endif
#ifdef HOME_SUBNET
    ok = mask.fromString(HOME_SUBNET) && ok;
#endif
#ifdef HOME_DNS
    ok = dns.fromString(HOME_DNS) && ok;
#else
    dns = gw;
#endif
    // A typo must not leave a broken route: then the router gives the address.
    if (!ok) Console.println(F("[HOME] HOME_STATIC_IP / GATEWAY / SUBNET / DNS in secrets.h is not an address - asking the router instead"));
    else if (!WiFi.config(ip, gw, mask, dns)) Console.println(F("[HOME] HOME_STATIC_IP not accepted - asking the router instead"));
  }
#endif
  uint8_t bssid[6];
  portENTER_CRITICAL(&homeBestMux);
  memcpy(bssid, const_cast<const uint8_t*>(homeBestBssid), 6);
  const uint8_t ch = homeBestChannel;
  const uint32_t bestAt = homeBestAt;
  const int8_t bestRssi = homeBestRssi;
  portEXIT_CRITICAL(&homeBestMux);
  maintFastJoin = (ch >= 1 && ch <= 14 && (millis() - bestAt) < 10000UL);
  if (maintFastJoin && homeBssidFilter && homeBssidCount > 1 && homeListedIndex(bssid) >= 0 &&
      homeJoinPick(bssid) != homeListedIndex(bssid))
    maintFastJoin = false;                     // this try's turn is another listed one: by scan
  // Parked at home: Bluetooth scanning shares the one radio with Wi-Fi, so it
  // pauses from the start of joining (it used to pause only once joined, for
  // the upload). Every way out of home mode reboots, which restarts it.
  uploadPause();
  if (maintFastJoin) {
    Console.printf("[HOME] fast join: %02X:%02X:%02X:%02X:%02X:%02X on channel %u (%d dBm)\n",
                   bssid[0], bssid[1], bssid[2], bssid[3], bssid[4], bssid[5],
                   static_cast<unsigned>(ch), static_cast<int>(bestRssi));
    // That exact access point on that channel: no scan. With the all-channel
    // scan method the channel is only where the scan STARTS - it still swept
    // every channel first, which took ~5 s of every arrival (assoc_ms).
    WiFi.setScanMethod(WIFI_FAST_SCAN);
    WiFi.begin(HOME_WIFI_SSID, HOME_WIFI_PASSWORD, ch, bssid);
  } else {
    homeJoinAnyChannel();
  }
  maintActive        = true;
  maintRoad          = false;
  maintConnected     = false;
  maintStartedAt     = now;
  arrivalStartAt     = now;
  arrivalAssocMs     = 0;
  arrivalWasFast     = maintFastJoin;
  maintLastRequestAt = now;
  lastRenderedState  = DisplaySnapshot{};
}
#endif

static void webPrintEvents(uint32_t now) {
  const uint32_t f = __atomic_exchange_n(&webEvtFlags, 0U, __ATOMIC_RELAXED);   // read + clear in one step
  if (f) {
    if (f & 1) Console.printf("[WEB] phone joined the network (%02X:%02X:%02X:%02X:%02X:%02X)\n",
                              webEvtMac[0], webEvtMac[1], webEvtMac[2], webEvtMac[3], webEvtMac[4], webEvtMac[5]);
    if (f & 2) Console.printf("[WEB] phone got address %s - it can open the page now\n",
                              IPAddress(webEvtIp).toString().c_str());
    if (f & 4) Console.println(F("[WEB] phone left the network"));
    if (f & 8) {
      const uint16_t r = webEvtReason;
      if (maintConnected) {
        Console.printf("[HOME] lost the home Wi-Fi link (reason %u %s)\n", static_cast<unsigned>(r),
                       WiFi.disconnectReasonName(static_cast<wifi_err_reason_t>(r)));
      } else {                               // still joining: say each new reason once
        static uint16_t lastJoinReason = 0;
        if (r != lastJoinReason) {
          lastJoinReason = r;
          Console.printf("[HOME] join attempt failed (reason %u %s)%s\n", static_cast<unsigned>(r),
                         WiFi.disconnectReasonName(static_cast<wifi_err_reason_t>(r)),
                         (r == 15 || r == 202 || r == 204) ? " - check HOME_WIFI_PASSWORD"
                         : (r == 201) ? " - network name not found: check HOME_WIFI_SSID" : "");
        }
      }
    }
  }
  // Every 60 s while nobody uses the page: say so (and why it may be).
  static uint32_t lastNote = 0;
  now = millis();
  const uint32_t idleMs = timeReached(now, maintLastRequestAt) ? now - maintLastRequestAt : 0;
  if (idleMs >= 60000 && (now - lastNote) >= 60000) {
    lastNote = now;
    if (maintRoad) {
      Console.printf("[WEB] no page requests yet - %u phone(s) on \"%s\". If Chrome hangs, Android is using "
                     "mobile data: tap \"Stay connected\" or turn mobile data off\n",
                     static_cast<unsigned>(WiFi.softAPgetStationNum()), ROAD_AP_SSID);
    } else {
      Console.printf("[WEB] no page requests reached the board for %lu min (home %d dBm, %s). Is the phone on a "
                     "network that can reach it?\n", static_cast<unsigned long>(idleMs / 60000UL),
                     static_cast<int>(WiFi.RSSI()), WiFi.localIP().toString().c_str());
    }
  }
}

#if AUTO_UPLOAD
// ------------------------------------------------------------
// Upload on arrival
// ------------------------------------------------------------
// Each log is first renamed to a ".pending" file, so marks saved while it is
// being sent go to a fresh log. The receiver answers "OK <bytes> <crc32>";
// only an exact match deletes the pending file. Anything not confirmed stays
// and is sent first on the next arrival.

static uint32_t crc32Update(uint32_t crc, const uint8_t* p, size_t n) {   // zlib-compatible
  crc = ~crc;
  while (n--) {
    crc ^= *p++;
    for (int k = 0; k < 8; ++k) crc = (crc >> 1) ^ (0xEDB88320UL & (0U - (crc & 1U)));
  }
  return ~crc;
}

static bool fileCrc(const char* path, size_t& size, uint32_t& crc) {
  File f = LittleFS.open(path, FILE_READ);
  if (!f) return false;
  static uint8_t buf[1024];
  size = 0;
  crc  = 0;
  while (f.available()) {
    const size_t n = f.read(buf, sizeof(buf));
    if (n == 0) break;
    crc = crc32Update(crc, buf, n);
    size += n;
    feedLoopWatchdog();                // megabytes of full record: not part of the freeze limit
  }
  f.close();
  return true;
}

// Sends one file; true only when the receiver confirmed an identical copy.
// Compression (zlib format, the chip's ROM deflate) when the receiver says it
// understands it (GET /healthz answers "ok zlib"). Logs are text and shrink
// to a fraction, which is most of the upload time on a driveway link. The
// receiver unpacks and confirms the ORIGINAL size and CRC, so nothing is
// deleted on the board unless the exact log arrived.
static String serverUrl(const char* path);
static bool uploadCompress = false;
static bool uploadZblocks  = false;   // the receiver unpacks the stored compressed logs (airwatch_zlog.h)
static bool uploadSeen     = false;   // ... and takes the full record (kind=seen)
// No connection to the receiver this arrival (the PC is off, or the car has
// pulled away): every later step is skipped. Each used to run to its own
// timeout, one after the other, with the detector and the button waiting.
static bool receiverGone   = false;
static void receiverAnswer(int code) { if (code < 0) receiverGone = true; }
static bool receiverReachable() { return !receiverGone && WiFi.status() == WL_CONNECTED; }
static bool uploadProbed   = false;   // it answered at all: only then is "no" an answer
constexpr size_t COMPRESS_MIN_BYTES = 2048;

static void uploadProbeCompression() {
  uploadCompress = false;
  uploadZblocks  = false;
  uploadSeen     = false;
  uploadProbed   = false;
  HTTPClient http;
  http.setTimeout(5000);
  if (!http.begin(serverUrl("/healthz"))) return;
  const int code = http.GET();
  const String reply = (code == 200) ? http.getString() : String();
  http.end();
  receiverAnswer(code);
  uploadProbed   = code > 0;           // any answer: a receiver without /healthz is an old one
  uploadCompress = psramFound() && reply.indexOf("zlib") >= 0;   // the compressor needs ~170 KB
  uploadZblocks  = reply.indexOf("zblocks") >= 0;
  uploadSeen     = reply.indexOf("seen") >= 0;
}

// The whole file, deflated into a PSRAM buffer; nullptr on any trouble (the
// caller then sends it plain).
static uint8_t* deflateFile(const char* path, size_t size, size_t& outLen) {
  tdefl_compressor* c = static_cast<tdefl_compressor*>(ps_malloc(sizeof(tdefl_compressor)));
  size_t cap = size / 3 + 65536;
  uint8_t* out = static_cast<uint8_t*>(ps_malloc(cap));
  File f = LittleFS.open(path, FILE_READ);
  bool good = c && out && f &&
              tdefl_init(c, nullptr, nullptr, TDEFL_WRITE_ZLIB_HEADER | 64) == TDEFL_STATUS_OKAY;
  static uint8_t in[4096];
  outLen = 0;
  size_t readTotal = 0;
  while (good) {
    size_t n = f.read(in, sizeof(in));
    readTotal += n;
    const bool last = (n == 0) || readTotal >= size;
    const uint8_t* p = in;
    size_t left = n;
    uint32_t spins = 0;
    for (;;) {
      if (cap - outLen < 32768) {                // room for a whole output block
        uint8_t* bigger = static_cast<uint8_t*>(ps_realloc(out, cap * 2));
        if (!bigger) { good = false; break; }
        out = bigger;
        cap *= 2;
      }
      size_t inBytes = left, outBytes = cap - outLen;
      const tdefl_status st = tdefl_compress(c, p, &inBytes, out + outLen, &outBytes,
                                             last ? TDEFL_FINISH : TDEFL_NO_FLUSH);
      p += inBytes;
      left -= inBytes;
      outLen += outBytes;
      if (st == TDEFL_STATUS_DONE) break;
      if (st != TDEFL_STATUS_OKAY) { good = false; break; }
      if (left == 0 && !last) break;             // need more input
      if (++spins > 100000) { good = false; break; }   // never: the compressor stopped making progress
    }
    feedLoopWatchdog();
    if (!good || last) break;
  }
  if (f) f.close();
  free(c);
  if (!good || readTotal != size) { free(out); return nullptr; }
  return out;
}

// What an upload sends (a file, or a compressed copy in memory), handed to the
// HTTP client piece by piece. The freeze watchdog was fed only before and
// after a file, so one that took longer than its 5 minutes to send (the full
// record is megabytes, the driveway link can be slow) restarted the board as
// "frozen" in the middle, on every arrival, and that file never got through.
// Now each piece that goes out feeds it: an upload that is moving is not a
// freeze. One that stops moving still ends by the HTTP timeout (10 s), a
// loop() that really hangs is still restarted, and no file gets more than
// UPLOAD_FILE_MAX_MS: after that it hands out nothing more, so the send ends
// as failed and the file is kept for the next arrival.
constexpr uint32_t UPLOAD_FILE_MAX_MS = 15UL * 60UL * 1000UL;
class UploadSource : public Stream {
 public:
  UploadSource(File* f, const uint8_t* mem, size_t len) : f_(f), mem_(mem), left_(len), t0_(millis()) {}
  int available() override {
    if (millis() - t0_ > UPLOAD_FILE_MAX_MS) return 0;
    feedLoopWatchdog();
    if (f_) return f_->available();
    return left_ > 0x7FFFFFFFUL ? 0x7FFFFFFF : static_cast<int>(left_);
  }
  int read() override {
    uint8_t b = 0;
    return take(&b, 1) == 1 ? b : -1;
  }
  int peek() override {
    if (f_) return f_->peek();
    return left_ ? *mem_ : -1;
  }
  // not marked "override": whether the base class lets these be replaced has changed between core versions
  size_t readBytes(char* buf, size_t n) { return take(reinterpret_cast<uint8_t*>(buf), n); }
  size_t readBytes(uint8_t* buf, size_t n) { return take(buf, n); }
  size_t write(uint8_t) override { return 0; }
  void flush() {}

 private:
  size_t take(uint8_t* buf, size_t n) {
    if (f_) return f_->read(buf, n);
    if (n > left_) n = left_;
    memcpy(buf, mem_, n);
    mem_ += n;
    left_ -= n;
    return n;
  }
  File*          f_;
  const uint8_t* mem_;
  size_t         left_;
  uint32_t       t0_;
};

// Sends one file; true only when the receiver confirmed an identical copy.
// zblocks: a stored compressed log, sent as it is; the receiver confirms
// those exact bytes, then unpacks them.
static bool uploadFile(const char* path, const char* kind, bool zblocks = false) {
  size_t size = 0;
  uint32_t crc = 0;
  if (!fileCrc(path, size, crc)) return false;
  if (size == 0) return true;                       // nothing to keep
  if (zblocks && !uploadZblocks) {
    Console.printf("[UPLOAD] %s: the receiver is too old to unpack compressed logs - kept on the board; "
                   "update the receiver\n", kind);
    return false;
  }

  size_t zLen = 0;
  uint8_t* z = (!zblocks && uploadCompress && size >= COMPRESS_MIN_BYTES) ? deflateFile(path, size, zLen) : nullptr;
  File f;
  if (!z) {
    f = LittleFS.open(path, FILE_READ);
    if (!f) return false;
  }
  char url[240];
  int urlLen = snprintf(url, sizeof(url), "%s?kind=%s&drive=%lu&mac=%s&car=%s", UPLOAD_URL, kind,
                        static_cast<unsigned long>(bootCount), WiFi.macAddress().c_str(), CAR_NAME);
  // records in this file written before the drive number changed: the receiver renumbers them
  if (driveMapWas && urlLen > 0 && static_cast<size_t>(urlLen) < sizeof(url))
    urlLen += snprintf(url + urlLen, sizeof(url) - urlLen, "&was=%lu&now=%lu",
                       static_cast<unsigned long>(driveMapWas), static_cast<unsigned long>(driveMapNow));
  // ... and the drives before it, back to this one (a receiver from before this leaves them as they are)
  if (driveMapWas && driveMapLow && driveMapLow < driveMapWas && urlLen > 0 && static_cast<size_t>(urlLen) < sizeof(url))
    snprintf(url + urlLen, sizeof(url) - urlLen, "&low=%lu", static_cast<unsigned long>(driveMapLow));
  HTTPClient http;
  http.setTimeout(10000);     // 10 s with nothing moving: give up (the files are kept for next time)
  if (!http.begin(url)) { if (f) f.close(); free(z); return false; }
  http.addHeader("Content-Type", "text/plain; charset=utf-8");
  http.addHeader("X-AirWatch-Token", UPLOAD_TOKEN);
  if (z)       http.addHeader("X-AirWatch-Encoding", "zlib");
  if (zblocks) http.addHeader("X-AirWatch-Encoding", "zblocks");
  UploadSource src(z ? nullptr : &f, z, z ? zLen : size);
  const int code = http.sendRequest("POST", &src, z ? zLen : size);
  const String reply = (code > 0) ? http.getString() : String();
  http.end();
  receiverAnswer(code);
  if (f) f.close();
  free(z);

  unsigned long gotBytes = 0, gotCrc = 0;
  const bool ok = (code == 200) &&
                  sscanf(reply.c_str(), "OK %lu %lx", &gotBytes, &gotCrc) == 2 &&
                  gotBytes == size && static_cast<uint32_t>(gotCrc) == crc;
  if (ok) {
    homeContactOk();                   // the receiver answered this build
    if (z) Console.printf("[UPLOAD] %s: %u bytes confirmed (sent %u compressed, %u%%)\n", kind,
                          static_cast<unsigned>(size), static_cast<unsigned>(zLen),
                          static_cast<unsigned>(zLen * 100 / size));
    else   Console.printf("[UPLOAD] %s: %u bytes confirmed%s\n", kind, static_cast<unsigned>(size),
                          zblocks ? " (stored compressed)" : "");
  } else if (code < 0) {
    // Never reached the receiver: wrong address, receiver not running, or a
    // firewall between networks (e.g. an IoT VLAN that may not reach the LAN).
    Console.printf("[UPLOAD] %s: could not connect to the receiver (%s) - kept on the board\n",
                   kind, HTTPClient::errorToString(code).c_str());
  } else {
    Console.printf("[UPLOAD] %s: receiver did not confirm a matching copy (HTTP %d, reply \"%s\") "
                   "- kept on the board\n", kind, code, reply.substring(0, 60).c_str());
    if (z) {                                         // compressed went wrong: this time, plain
      uploadCompress = false;
      return uploadFile(path, kind);
    }
  }
  if (ok) uploadBytesSent += z ? zLen : size;
  return ok;
}

// Moves a log aside (unless an earlier pending copy is still waiting), sends
// it, and deletes it once confirmed.
static bool uploadLog(const char* livePath, const char* pendingPath, const char* kind, bool zblocks = false) {
  if (!LittleFS.exists(pendingPath)) {
    if (!LittleFS.exists(livePath)) return true;
    // A receiver too old for compressed logs was found out only after the log
    // had been set aside, where it then stayed for good. Now it stays in place.
    if (zblocks && !uploadZblocks && logFileSize(livePath) > 0) {
      Console.printf("[UPLOAD] %s: the receiver is too old to unpack compressed logs - kept on the board; "
                     "update the receiver\n", kind);
      return false;
    }
    if (!LittleFS.rename(livePath, pendingPath)) return false;
  }
  feedLoopWatchdog();          // each file is its own wait: they must not add up to the freeze limit
  const bool sent = uploadFile(pendingPath, kind, zblocks);
  feedLoopWatchdog();
  if (!sent) return false;
  LittleFS.remove(pendingPath);
  return true;
}

// Anything to send? Marks, alerts, samples, the full record, crash history - or
// a copy an earlier upload left. The home log alone is not news: it goes along
// with the next upload, so starting the car at home sends nothing.
static bool uploadHasNews() {
  static const char* const paths[] = {
    MARK_LOG_PATH, MARKS_PENDING_PATH, MARKS_Z_PATH, MARKS_Z_PENDING_PATH,
    JOURNAL_OLD_PATH, ALERTS_PENDING_OLD_PATH, JOURNAL_PATH, ALERTS_PENDING_PATH,
    SAMPLES_PATH, SAMPLES_PENDING_PATH, SAMPLES_Z_PATH, SAMPLES_Z_PENDING_PATH,
    SEEN_Z_PATH, SEEN_Z_PENDING_PATH, RESET_LOG_PATH, RESETS_PENDING_PATH};
  for (const char* p : paths)
    if (logFileSize(p) > 0) return true;
  return false;
}

// Returns whether it tried (false: nothing new, nothing sent).
static bool uploadOnArrival(uint32_t now) {
  if (!markLogReady) return false;
  if (!uploadHasNews()) {
    Console.println(F("[UPLOAD] nothing new since the last upload - nothing sent"));
    return false;
  }
  audioStop();
  receiverGone = false;                  // the probe decides, not the one question before it
  uploadProbeCompression();
  if (!uploadProbed) {                   // once more: one lost answer used to cost the whole upload,
    feedLoopWatchdog();                  // and said the receiver was "too old"
    receiverGone = false;
    uploadProbeCompression();
  }
  if (!uploadProbed) {
    receiverGone = true;
    Console.println(F("[UPLOAD] no answer from the receiver - everything is kept for next time"));
    showNotice("UPLOAD FAIL", "no receiver, kept", millis());
    audioPlay(JINGLE_MARK_NOTHING, sizeof(JINGLE_MARK_NOTHING) / sizeof(Note), AUDIO_PRIO_BOOT, millis());
    return false;
  }
  Console.printf("[UPLOAD] sending logs to %s%s\n", UPLOAD_URL, uploadCompress ? " (compressed)" : "");
  showNotice("UPLOADING", "marks, alerts, samples", now);
  refreshDisplay(true);
  bool ok = true;
  // Twice: a copy left from a failed earlier attempt goes first, then
  // whatever was saved since.
  for (int pass = 0; pass < 2 && ok; ++pass) {
    ok = uploadLog(MARK_LOG_PATH, MARKS_PENDING_PATH, "marks") &&
         uploadLog(MARKS_Z_PATH, MARKS_Z_PENDING_PATH, "marks", true) &&
         uploadLog(JOURNAL_OLD_PATH, ALERTS_PENDING_OLD_PATH, "alerts") &&
         uploadLog(JOURNAL_PATH, ALERTS_PENDING_PATH, "alerts") &&
         uploadLog(SAMPLES_PATH, SAMPLES_PENDING_PATH, "samples") &&
         uploadLog(SAMPLES_Z_PATH, SAMPLES_Z_PENDING_PATH, "samples", true);
  }
  // The full record: on its own, so a receiver too old for it never makes the
  // main upload look failed. It stays on the board until one takes it.
  // Twice, like the others: it is the biggest and goes last, so it is the one an
  // arrival cut short leaves behind, and this drive's must not wait for the next.
  auto seenOnBoard = [] { return LittleFS.exists(SEEN_Z_PATH) || LittleFS.exists(SEEN_Z_PENDING_PATH); };
  if (ok && !uploadProbed && seenOnBoard()) {   // no answer at the start: ask again before leaving it behind
    feedLoopWatchdog();
    uploadProbeCompression();
    if (!uploadProbed) {
      Console.println(F("[UPLOAD] seen: no answer from the receiver - kept on the board"));
      ok = false;
    }
  }
  for (int pass = 0; pass < 2 && ok && uploadSeen; ++pass)
    ok = uploadLog(SEEN_Z_PATH, SEEN_Z_PENDING_PATH, "seen", true);
  const bool seenLeft = seenOnBoard();
  if (ok && !uploadSeen && seenLeft)
    Console.println(F("[UPLOAD] seen: the receiver is too old for the full record - kept on the board; update the receiver"));
  // Crash / brownout history: on its own, so a receiver too old to accept it
  // never makes the main upload look failed. Its lines can still hold the old
  // drive number, so one that does not go keeps the renumbering (driveAllSent).
  bool sideFailed = false;
  for (int pass = 0; pass < 2 && ok; ++pass)
    if (!uploadLog(RESET_LOG_PATH, RESETS_PENDING_PATH, "resets")) { sideFailed = true; break; }
  for (int pass = 0; pass < 2 && ok; ++pass)
    if (!uploadLog(HOME_LOG_PATH, HOME_LOG_PENDING_PATH, "homelog")) { sideFailed = true; break; }
  // Not the live home log: new lines, under the new number, can land at any time.
  if (driveAllSent(ok, seenLeft, sideFailed,
                   LittleFS.exists(RESETS_PENDING_PATH) || LittleFS.exists(HOME_LOG_PENDING_PATH))) {
    driveMapClear();          // nothing under the old drive number is left on the board
    driveLowSet(bootCount);   // ... or from any drive before this one
  }
  markLogRefreshUsage();
  showNotice(ok ? "UPLOADED" : "UPLOAD FAIL",
             !ok ? "kept, retry next time" : seenLeft ? "full record kept" : "logs cleared", millis());
  if (!ok) audioPlay(JINGLE_MARK_NOTHING, sizeof(JINGLE_MARK_NOTHING) / sizeof(Note),
                     AUDIO_PRIO_BOOT, millis());   // two long beeps: not sent, still on the board
  return true;
}

// <receiver>/<path>: UPLOAD_URL without its "/upload".
static String serverUrl(const char* path) {
  String url = UPLOAD_URL;
  const int cut = url.lastIndexOf("/upload");
  if (cut > 0) url = url.substring(0, cut);
  url += path;
  return url;
}

// The drive number (airwatch_drive.h): before the uploads, so this drive's
// files go up under the right number. A new board, or one whose storage was
// erased, carries on after the receiver's last drive.
static void syncDriveNumber() {
  if (!markLogReady) return;
  HTTPClient http;
  http.setTimeout(5000);
  if (!http.begin(serverUrl("/drive?car=" CAR_NAME))) return;   // this car's drives
  http.addHeader("X-AirWatch-Token", UPLOAD_TOKEN);
  const int code = http.GET();
  const String body = (code == 200) ? http.getString() : String();
  http.end();
  receiverAnswer(code);
  // The receiver answered this build (see homeProofAsk). Only an upload or an
  // update check used to count, and a start at home has nothing to upload.
  if (entryAnswerProvesHome(code)) homeContactOk();
  uint32_t last = 0, at = 0;
  if (code != 200 || !parseDriveReply(body.c_str(), last, at)) {
    if (code != 404) Console.printf("[DRIVE] could not ask the receiver for its last drive (HTTP %d)\n", code);
    return;                               // an older receiver (404): nothing to do
  }
  const uint32_t bootAt = clockValid() ? static_cast<uint32_t>(time(nullptr) - static_cast<time_t>(millis() / 1000UL)) : 0;
  const uint32_t next = driveNumberAfter(bootCount, last, at, bootAt);
  if (!next) return;
  const uint32_t was = bootCount;
  // Drives before this one that still have records here get the numbers from
  // "next" on, so this drive's own number is that much higher (airwatch_drive.h).
  const uint32_t low = driveRangeLow(driveLow, was);
  const uint32_t now = driveRangeNow(next, was, low);
  if (setDriveNumber(now)) {
    driveMapSet(was, now, low);         // what is already written says low..was: the uploads say so
    Console.printf("[DRIVE] the receiver already has drive %lu: this is drive %lu now (this board had counted %lu)\n",
                   static_cast<unsigned long>(last), static_cast<unsigned long>(now), static_cast<unsigned long>(was));
    if (low < was)
      Console.printf("[DRIVE] its drives %lu to %lu, not uploaded yet, become %lu to %lu\n",
                     static_cast<unsigned long>(low), static_cast<unsigned long>(was - 1),
                     static_cast<unsigned long>(next), static_cast<unsigned long>(now - 1));
  }
}

// The review page's Quiet list: saved on the board when it changed, used at once.
static void fetchQuietList() {
  if (!markLogReady) return;             // nowhere to keep it
  if (!receiverReachable()) return;
  HTTPClient http;
  http.setTimeout(10000);
  if (!http.begin(serverUrl("/quiet"))) return;
  http.addHeader("X-AirWatch-Token", UPLOAD_TOKEN);
  const int code = http.GET();
  const int whole = (code == 200) ? http.getSize() : -1;      // Content-Length; -1 when the server gave none
  const String body = (code == 200) ? http.getString() : String();
  http.end();
  receiverAnswer(code);
  if (entryAnswerProvesHome(code)) homeContactOk();   // as in syncDriveNumber
  if (code != 200) {
    if (code != 404) Console.printf("[QUIET] could not get the review page's quiet list (HTTP %d)\n", code);
    return;
  }
  // Cut off on the way (the car pulling out): the server puts the quiet entries
  // last, so a short list saved as the new one made reviewed routers beep again.
  if (whole >= 0 && body.length() != static_cast<size_t>(whole)) {
    Console.printf("[QUIET] list cut off (%u of %d bytes) - the saved one is kept\n",
                   static_cast<unsigned>(body.length()), whole);
    return;
  }
  File f = LittleFS.open(QUIET_FILE_PATH, FILE_READ);
  const String old = f ? f.readString() : String();
  if (f) f.close();
  if (old == body) return;
  f = LittleFS.open("/quiet.tmp", FILE_WRITE);
  if (!f) return;
  const bool wrote = f.print(body) == body.length();
  f.close();
  if (!wrote) { LittleFS.remove("/quiet.tmp"); return; }
  // Renamed over the old one (as the drive counter is): a power cut leaves the
  // old list or the new, never none. Removing first only if that is refused.
  if (!LittleFS.rename("/quiet.tmp", QUIET_FILE_PATH)) {
    LittleFS.remove(QUIET_FILE_PATH);
    if (!LittleFS.rename("/quiet.tmp", QUIET_FILE_PATH)) return;
  }
  loadQuietRouters(true);
  Console.println(F("[QUIET] review page quiet list updated"));
}

// One line about this arrival, so slow syncs can be traced to a stage:
// heard -> started joining -> joined -> uploads done, and the previous
// arrival's update download (the board restarts after one, so it comes now).
static void sendArrivalReport(uint32_t uploadMs) {
  File f = LittleFS.open("/arrival.txt", FILE_WRITE);
  if (!f) return;
  char when[24] = "";
  if (clockValid()) isoTime(when, sizeof(when), time(nullptr));
  f.printf("drive=%lu%s%s heard_to_join_start=%lu join=%lu assoc=%lu fast=%d rssi=%d ch=%d upload=%lu bytes=%lu",
           static_cast<unsigned long>(bootCount), when[0] ? " time=" : "", when,
           static_cast<unsigned long>(arrivalHeardAt && arrivalStartAt >= arrivalHeardAt
                                      ? arrivalStartAt - arrivalHeardAt : 0),
           static_cast<unsigned long>(arrivalJoinMs), static_cast<unsigned long>(arrivalAssocMs),
           arrivalWasFast ? 1 : 0,
           static_cast<int>(WiFi.RSSI()), static_cast<int>(WiFi.channel()),
           static_cast<unsigned long>(uploadMs), static_cast<unsigned long>(uploadBytesSent));
  if (arrivalArea[0]) f.printf(" area=%s", arrivalArea);
  if (arrivalHomeM >= 0) f.printf(" home_m=%d", arrivalHomeM);
  // Lowest free stack since start, now that the way in and the uploads are done:
  // marks only see the drive, and going in is where it once ran out.
  f.printf(" loop_stack=%u", static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr)));
  if (lastUpdateMagic == LAST_UPDATE_MAGIC)
    f.printf(" last_update=%lu last_update_bytes=%lu", static_cast<unsigned long>(lastUpdateMs),
             static_cast<unsigned long>(lastUpdateBytes));
  f.print("\n");
  f.close();
  lastUpdateMagic = 0;
  Console.printf("[HOME] arrival: joined in %.1f s (%s), uploaded %lu KB in %.1f s\n", arrivalJoinMs / 1000.0f,
                 arrivalWasFast ? "direct" : "full scan", static_cast<unsigned long>(uploadBytesSent / 1024),
                 uploadMs / 1000.0f);
  uploadFile("/arrival.txt", "arrival");   // best effort: an older receiver just refuses it
  LittleFS.remove("/arrival.txt");
}

#if AUTO_UPDATE
// The receiver's signature covers what the build is for as well as its bytes
// (airwatch_guard.h): the board, its chip, the car, a number made up for this
// one request (sent as n=) and the build's name. It was over the bytes alone,
// so a helper board's build, an older build or another car's, recorded once,
// could be handed back in answer to any later check. updateSigNonce() makes
// the number; updateSigBegin() starts the sum with that line, before the image.
static void updateSigNonce(char out[17]) {
  fwNonceText(out, esp_random(), esp_random());
}
static void updateSigBegin(FwMac& mac, const char* board, const char* chip, const char* car, const char* nonce,
                           const char* build) {
  char what[FW_SIG_WHAT_MAX];
  if (!fwSigWhat(what, sizeof(what), board, chip, car, nonce, build)) return;   // too long: no sum, so not "good"
  mac.begin(UPDATE_KEY);
  mac.add(reinterpret_cast<const uint8_t*>(what), strlen(what));
}

// The receiver's signature on a build (airwatch_guard.h): true = install it.
// mac has been given the line from updateSigBegin and every byte of the image.
static bool updateSigOk(FwMac& mac, const String& sent, const char* build) {
  uint8_t sum[32];
  const bool have = mac.end(sum);
  const FwSig s = fwSigCheck(have ? sum : nullptr, sent.c_str());
  if (s == FW_SIG_WRONG) {
    Console.printf("[UPDATE] build %s: the signature that came with it is wrong - not installed (%s on the receiver "
                   "is not what this board was built with, or the file is not the receiver's answer to this "
                   "request)\n", build,
                   UPDATE_SIG_REQUIRED ? "AIRWATCH_UPDATE_KEY" : "AIRWATCH_TOKEN");
  } else if (s == FW_SIG_NOT_SENT) {
    if (UPDATE_SIG_REQUIRED)
      Console.printf("[UPDATE] build %s: it came without a signature and UPDATE_KEY is set - not installed "
                     "(update the receiver and give it AIRWATCH_UPDATE_KEY)\n", build);
    else
      Console.printf("[UPDATE] build %s: it came without a signature (a receiver from before they were added): "
                     "taken on its checksum alone\n", build);
  }
  return fwSigAccept(s, UPDATE_SIG_REQUIRED != 0);
}

// Asks <server>/firmware for the newest build. 204 = this one is current.
// 200 = a different build: it streams straight into the spare app slot,
// is checked against the MD5 the server sent, and the board reboots into
// it. Any failure leaves this firmware running untouched.
static void checkForUpdate(uint32_t now) {
  if (!receiverReachable()) return;
  String url = serverUrl("/firmware?have=");
  url += AIRWATCH_BUILD;
  url += "&car="; url += CAR_NAME;   // this car's build only
  char nonce[17];
  updateSigNonce(nonce);
  url += "&n="; url += nonce;        // signed into the answer: an older answer does not fit
  if (updateBadBuild[0]) {           // shown on the review page, with why
    url += "&bad="; url += updateBadBuild;
    url += "&bad_why="; url += updateBadWhy[0] ? updateBadWhy : "crashed";
  }
  HTTPClient http;
  http.setTimeout(20000);
  if (!http.begin(url)) return;
  http.addHeader("X-AirWatch-Token", UPLOAD_TOKEN);
  const char* keys[] = {"X-Build", "X-MD5", UPDATE_SIG_HEADER};
  http.collectHeaders(keys, 3);
  const int code = http.GET();
  receiverAnswer(code);
  if (code == 200 || code == 204 || code == 404) homeContactOk();   // the receiver answered this build
  if (code == 204) {
    Console.printf("[UPDATE] firmware %s is the newest\n", AIRWATCH_BUILD);
    http.end();
    return;
  }
  if (code != 200) {
    if (code != 404) Console.printf("[UPDATE] no update check (HTTP %d)\n", code);   // 404: no build yet
    http.end();
    return;
  }
  const int len = http.getSize();
  const String build = http.header("X-Build");
  const String md5 = http.header("X-MD5");
  const String sig = http.header(UPDATE_SIG_HEADER);
  if (updateBadBuild[0] && build == updateBadBuild) {
    Console.printf("[UPDATE] skipping build %s: it crashed here before (waiting for a newer one)\n", build.c_str());
    http.end();
    return;
  }
  if (len <= 0 || md5.length() != 32 || build.length() == 0) {
    Console.println(F("[UPDATE] server reply incomplete - skipped"));
    http.end();
    return;
  }
  Console.printf("[UPDATE] installing %s over %s (%d bytes)\n", build.c_str(), AIRWATCH_BUILD, len);
  showNotice("UPDATING", build.c_str(), now);
  refreshDisplay(true);
  uploadPause();
  Update.onProgress([](size_t, size_t) { feedLoopWatchdog(); });
  const uint32_t dlStart = millis();
  bool ok = Update.begin(static_cast<size_t>(len), U_FLASH);
  bool sigRefused = false, notOurs = false;
  if (ok) {
    Update.setMD5(md5.c_str());
    // Read here piece by piece (it was Update.writeStream()), so the receiver's
    // signature is worked out over the bytes as they are written.
    FwMac mac;
    updateSigBegin(mac, "main", "s3", CAR_NAME, nonce, build.c_str());
    // ... and the file is searched for this firmware's own text, as the web
    // page's upload is: only that one was, and a helper board's build that
    // came this way (the same chip) would have been installed and started.
    MarkScan ours(FW_MARK), oursOld(FW_MARK_OLD);
    static uint8_t piece[2048];
    WiFiClient* st = http.getStreamPtr();
    const size_t want = static_cast<size_t>(len);
    size_t got = 0;
    uint32_t lastData = millis();
    while (st && got < want && millis() - lastData < 15000) {
      const size_t a = st->available();
      if (a) {
        const int r = st->read(piece, std::min(std::min(a, sizeof(piece)), want - got));
        if (r > 0) {
          const size_t n = static_cast<size_t>(r);
          mac.add(piece, n);
          ours.feed(piece, n);
          oursOld.feed(piece, n);
          if (Update.write(piece, n) != n) break;
          got += n;
          lastData = millis();
        }
      } else {
        if (!http.connected()) break;
        delay(2);
      }
      feedLoopWatchdog();
    }
    ok = (got == want);
    if (!ok) {
      mac.drop();
    } else if (!ours.found() && !oursOld.found()) {
      mac.drop();
      ok = false;
      notOurs = true;
      Console.printf("[UPDATE] build %s is not this board's firmware (a helper board's file, or another sketch?) - "
                     "not installed\n", build.c_str());
    } else if (!updateSigOk(mac, sig, build.c_str())) {
      ok = false;
      sigRefused = true;
    }
    // "on trial" is noted before the step that makes it the build to start,
    // and taken back if that step fails (see markUpdatePending)
    if (ok) {
      markUpdatePending();
      ok = Update.end();
      if (!ok) unmarkUpdatePending();
    }
  }
  http.end();
  if (!ok) {
    if (!sigRefused && !notOurs) Update.printError(Console);
    Update.abort();
    uploadResume();
    showNotice("UPDATE FAIL", sigRefused ? "signature wrong" : notOurs ? "not this board's" : "kept old firmware",
               millis());
    return;
  }
  lastUpdateMs    = millis() - dlStart;
  lastUpdateBytes = static_cast<uint32_t>(len);
  lastUpdateMagic = LAST_UPDATE_MAGIC;
  Console.printf("[UPDATE] %s installed in %.1f s, rebooting\n", build.c_str(), lastUpdateMs / 1000.0f);
  showNotice("UPDATED", build.c_str(), millis());
  refreshDisplay(true);
  webActiveMagic = 0;
  delay(800);
#if ENABLE_MARK_LOG
  journalFlushOngoing();
#endif
  ESP.restart();   // not locked: still at home, it rejoins (and finds it is current)
}

#if ENABLE_LINK
// ---- updates for the helper boards, passed on over the link ----
// loop() does not run while a helper is updated (minutes, with the download
// and the restart), so nothing sent the settings: the OTHER helper, and the
// one just updated once it had restarted, went without. A helper that has
// just been updated keeps its new build only once it has heard them, and
// goes back to the old one after 3 minutes without: with the second helper's
// update right behind the first, that could undo the first. Sent from the
// waits of the update instead, every 5 s as loop() does.
static void linkConfigKeepUp() {
  static uint32_t lastAt = 0;
  const uint32_t now = millis();
  if (lastAt && now - lastAt < 5000) return;
  lastAt = now ? now : 1;
  linkSendConfig();
}

// The helper replies to every update frame with how far it has got, so a
// lost or broken frame is simply sent again from there.
// seq: the answers counted when the frame went out; on return, when this one came
// (so the caller can wait for the next, if this was a late answer to something earlier).
static bool linkWaitReply(uint8_t role, uint32_t& seq, uint32_t ms, LinkUpdReply& out) {
  const uint32_t t0 = millis();
  while (millis() - t0 < ms) {
    bool got = false;
    portENTER_CRITICAL(&linkMux);             // sequence, sender and reply read together
    if (linkReplySeq != seq) {
      seq = linkReplySeq;
      if (linkReplyFrom == role) { out = linkReply; got = true; }
    }
    portEXIT_CRITICAL(&linkMux);
    if (got) return true;
    feedLoopWatchdog();
    linkConfigKeepUp();
    delay(1);
  }
  return false;
}

// 0 = installed and it restarted into it (on trial from here: linkTrialSays);
// 1 = not sent / not taken (try again next time);
// 2 = installed but it did not come back with it (skip this build).
static int linkPushImage(LinkPeer& peer, const uint8_t* img, size_t len, const char* md5, const char* build) {
  LinkUpdBegin b{};
  b.size = static_cast<uint32_t>(len);
  strlcpy(b.md5, md5, sizeof(b.md5));
  strlcpy(b.build, build, sizeof(b.build));
  LinkUpdReply r{};
  uint32_t seq = linkReplySeq;
  linkSend(peer.role, LINK_UPD_BEGIN, &b, sizeof(b));
  // "ready", not a late answer to a piece of an earlier try (linkBeginSays)
  LinkSays began = LINK_SAYS_WAIT;
  for (const uint32_t tb = millis(); began == LINK_SAYS_WAIT && millis() - tb < 10000;) {
    if (linkWaitReply(peer.role, seq, 250, r)) began = linkBeginSays(r);
  }
  if (began != LINK_SAYS_GO) {
    Console.printf("[LINK] %s board did not start the update\n", peer.name);
    linkSend(peer.role, LINK_UPD_ABORT, nullptr, 0);
    return 1;
  }
  const uint32_t t0 = millis();
  size_t off = 0;
  int fails = 0, lastTenth = -1;
  uint32_t timeouts = 0, stalls = 0;           // for the report if it stops
  uint32_t backs = 0;                          // answers that went back to an earlier piece
  bool     timedOut = false;
  bool answered = false;
  LinkUpdReply last{};
  while (off < len) {
    if ((millis() - t0) > LINK_UPD_MAX_MS) { timedOut = true; break; }
    const size_t n = std::min(LINK_UPD_CHUNK, len - off);
    LinkUpdData h{static_cast<uint32_t>(off)};
    seq = linkReplySeq;
    linkSend(peer.role, LINK_UPD_DATA, &h, sizeof(h), img + off, n);
    if (!linkWaitReply(peer.role, seq, 3000, r)) {
      ++timeouts;
      if (++fails > 8) break;
      continue;
    }
    answered = true;
    last = r;
    const LinkSays says = linkDataSays(r, static_cast<uint32_t>(off), static_cast<uint32_t>(n));
    if (says == LINK_SAYS_STOP) break;
    if (says == LINK_SAYS_WAIT) {              // more than it was ever sent: not believed, the piece goes again
      if (++fails > 8) break;
      continue;
    }
    if (r.offset == off) ++stalls;
    // A helper asks for an earlier piece again by answering with its offset:
    // allowed, but a helper that keeps going back (or never gets anywhere)
    // stops the push, and so does LINK_UPD_MAX_MS overall.
    if (r.offset < off && ++backs > 16) break;
    fails = (r.offset <= off) ? fails + 1 : 0;
    if (fails > 8) break;
    off = r.offset;
    const int tenth = static_cast<int>(off * 10 / len);
    if (tenth != lastTenth) {
      lastTenth = tenth;
      Console.printf("[LINK] %s board update: %d%%\n", peer.name, tenth * 10);
    }
  }
  if (off < len) {
    // What the helper said last: an error (it is no longer updating, or its
    // flash write failed), "still at <offset>" (it did not take the piece), or nothing.
    char said[64];
    if (timedOut)                       snprintf(said, sizeof(said), "too slowly (over %lu s)",
                                                 static_cast<unsigned long>(LINK_UPD_MAX_MS / 1000UL));
    else if (backs > 16)                snprintf(said, sizeof(said), "going back too often (%lu times)",
                                                 static_cast<unsigned long>(backs));
    else if (!answered)                 snprintf(said, sizeof(said), "no answer");
    else if (last.code != LINK_UPD_OK)  snprintf(said, sizeof(said), "error %u at %lu", static_cast<unsigned>(last.code),
                                                 static_cast<unsigned long>(last.offset));
    else                                snprintf(said, sizeof(said), "still at %lu", static_cast<unsigned long>(last.offset));
    Console.printf("[LINK] %s board update stopped at %u of %u bytes: it answered %s (%lu without an answer, "
                   "%lu not taken), %.1f s\n", peer.name, static_cast<unsigned>(off), static_cast<unsigned>(len), said,
                   static_cast<unsigned long>(timeouts), static_cast<unsigned long>(stalls), (millis() - t0) / 1000.0f);
    linkSend(peer.role, LINK_UPD_ABORT, nullptr, 0);
    return 1;
  }
  // END: the helper checks what it has, installs it and restarts. Three things
  // can come back: its answer, nothing, or (the answer lost) only its HELLO
  // after the restart. END went out once and anything but "installed" within
  // 20 s was "not accepted": a lost END left the helper waiting until it gave
  // up, a late answer to the last piece read as a refusal, and a lost
  // "installed" as a failure although the helper had restarted into the build.
  // Now a late answer is passed over, END is sent once more when nothing came
  // back, and the HELLO after the restart counts whether "installed" arrived
  // or not: a new one (helloSeq), with an uptime shorter than the time since
  // the END (an older HELLO still on the wire, or one the old firmware sent
  // just before restarting, is skipped).
  seq = linkReplySeq;
  uint32_t helloSeen = peer.helloSeq;
  const uint32_t tEnd = millis();
  linkSend(peer.role, LINK_UPD_END, nullptr, 0);
  bool installed = false, again = false, restarted = false, undone = false, running = false;
  while (millis() - tEnd < 45000) {
    if (peer.helloSeq != helloSeen) {           // first: a restarted helper says HELLO before it answers anything
      helloSeen = peer.helloSeq;
      LinkHello h;
      portENTER_CRITICAL(&linkMux);
      h = peer.hello;
      portEXIT_CRITICAL(&linkMux);
      if (h.uptimeMs <= millis() - tEnd + 500) {              // from after the restart
        restarted = true;
        if (strcmp(h.build, build) == 0) {
          running = !h.rolledBack;
          undone  = h.rolledBack;
          break;
        }
        if (h.rolledBack) { undone = true; break; }           // installed, crashed, put back
        if (h.uptimeMs > 10000UL) break;                      // still the old build 10 s on
      }
    }
    if (!installed && !restarted) {
      if (linkWaitReply(peer.role, seq, 20, r)) {
        const LinkSays says = linkEndSays(r, static_cast<uint32_t>(len));
        if (says == LINK_SAYS_STOP) {
          Console.printf("[LINK] %s board did not accept the update (%s)\n", peer.name,
                         r.code == LINK_UPD_BADMD5 ? "checksum wrong" : "it had stopped or is incomplete");
          return 1;
        }
        if (says == LINK_SAYS_GO) {
          installed = true;
          Console.printf("[LINK] %s board: %u bytes sent in %.1f s, it is restarting into %s\n", peer.name,
                         static_cast<unsigned>(len), (millis() - t0) / 1000.0f, build);
        }
      } else if (!again && millis() - tEnd >= LINK_END_AGAIN_MS) {
        again = true;
        linkSend(peer.role, LINK_UPD_END, nullptr, 0);
      } else if (millis() - tEnd >= 20000) {
        break;                                  // neither an answer nor a restart
      }
    } else {
      feedLoopWatchdog();
      linkConfigKeepUp();
      delay(20);
    }
  }
  if (running) {
    if (!installed) Console.printf("[LINK] %s board restarted into %s (its \"installed\" was not heard)\n", peer.name, build);
    return 0;
  }
  if (installed || undone) return 2;            // it took the build and does not run it
  if (restarted) {
    Console.printf("[LINK] %s board restarted without installing the update\n", peer.name);
  } else {
    Console.printf("[LINK] %s board did not answer the end of the update\n", peer.name);
    linkSend(peer.role, LINK_UPD_ABORT, nullptr, 0);
  }
  return 1;
}

static void linkUpdateOne(LinkPeer& peer, const char* board) {
  if (!receiverReachable()) return;
  if (!peer.lastAt || static_cast<int32_t>(millis() - peer.lastAt) > static_cast<int32_t>(LINK_DOWN_MS)) return;
  char have[24];
  LinkHello said;
  portENTER_CRITICAL(&linkMux);
  said = peer.hello;
  portEXIT_CRITICAL(&linkMux);
  strlcpy(have, said.build, sizeof(have));
  const uint8_t proto = said.proto;
  const uint8_t chip = said.chip;
  if (!have[0]) return;                         // no hello yet
  // A trial this HELLO already settles is settled before the receiver is
  // asked: the loop has not run since the join, and a helper back on its old
  // build would be sent the build it just dropped (linkTrialSettle).
  linkTrialSettleOne(peer, said, millis());
  (void)proto;                                  // an older link version is exactly what an update fixes
  peer.tell = false;                            // this check says what it runs and what it would not keep
  String url = serverUrl("/firmware?board=");
  url += board;
  url += "&have=";
  url += have;
  if (linkChipName(chip)[0]) { url += "&chip="; url += linkChipName(chip); }   // which Bluetooth board build
  if (peer.bad[0]) { url += "&bad="; url += peer.bad; }
  char nonce[17];
  updateSigNonce(nonce);
  url += "&n="; url += nonce;                   // signed into the answer (see updateSigBegin)
  HTTPClient http;
  http.setTimeout(20000);
  if (!http.begin(url)) return;
  http.addHeader("X-AirWatch-Token", UPLOAD_TOKEN);
  const char* keys[] = {"X-Build", "X-MD5", UPDATE_SIG_HEADER};
  http.collectHeaders(keys, 3);
  const int code = http.GET();
  receiverAnswer(code);
  if (code != 200) {
    if (code == 204) Console.printf("[LINK] %s board build %s is the newest\n", peer.name, have);
    else if (code != 404) Console.printf("[LINK] no update check for the %s board (HTTP %d)\n", peer.name, code);
    http.end();
    return;
  }
  const int len = http.getSize();
  const String build = http.header("X-Build");
  const String md5 = http.header("X-MD5");
  const String sig = http.header(UPDATE_SIG_HEADER);
  if (peer.bad[0] && build == peer.bad) {
    Console.printf("[LINK] skipping build %s for the %s board: it failed there before\n", build.c_str(), peer.name);
    http.end();
    return;
  }
  // the helper's update slot: 3.2 MB on the S3 and C5 (8 MB flash), 1.25 MB on the C3 / C6 (4 MB)
  // and on a chip it did not name (the smaller one: a too-big build is refused here, not half-written there)
  const int slot = (chip == 9 || chip == 23) ? 0x330000 : 0x140000;   // 9 = S3, 23 = C5 (linkChipName)
  if (len <= 0 || len > slot || md5.length() != 32 || build.length() == 0 || build.length() >= 24) {
    Console.printf("[LINK] %s board update: server reply incomplete - skipped\n", peer.name);
    http.end();
    return;
  }
  uint8_t* img = static_cast<uint8_t*>(heap_caps_malloc(static_cast<size_t>(len), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (!img) {
    Console.printf("[LINK] %s board update: no room for %d bytes - skipped\n", peer.name, len);
    http.end();
    return;
  }
  Console.printf("[LINK] %s board: fetching %s (%d bytes, it has %s)\n", peer.name, build.c_str(), len, have);
  WiFiClient* st = http.getStreamPtr();
  size_t got = 0;
  uint32_t lastData = millis();
  while (got < static_cast<size_t>(len) && millis() - lastData < 15000) {
    const size_t a = st->available();
    if (a) {
      const int r = st->read(img + got, std::min(a, static_cast<size_t>(len) - got));
      if (r > 0) { got += static_cast<size_t>(r); lastData = millis(); }
    } else {
      if (!http.connected()) break;
      delay(2);
    }
    feedLoopWatchdog();
    linkConfigKeepUp();
  }
  http.end();
  MD5Builder m;
  m.begin();
  m.add(img, got);
  m.calculate();
  if (got != static_cast<size_t>(len) || !m.toString().equalsIgnoreCase(md5)) {
    Console.printf("[LINK] %s board update: download incomplete or damaged - skipped\n", peer.name);
    free(img);
    return;
  }
  {
    // The receiver's signature, as for this board's own builds: for this board
    // and chip. A helper that did not say its chip gets the build the receiver
    // gives when none is named (the S3's for the Bluetooth board).
    const char* sigChip = linkChipName(chip)[0] ? linkChipName(chip) : (peer.role == LINK_ROLE_BT ? "s3" : "c5");
    FwMac mac;
    updateSigBegin(mac, board, sigChip, "", nonce, build.c_str());
    mac.add(img, got);
    if (!updateSigOk(mac, sig, build.c_str())) {
      free(img);
      return;
    }
  }
  char note[22];
  snprintf(note, sizeof(note), "%s board", peer.role == LINK_ROLE_BT ? "BT" : "5G");
  showNotice("UPDATING", note, millis());
  refreshDisplay(true);
  linkUpdating = true;
  const int result = linkPushImage(peer, img, static_cast<size_t>(len), md5.c_str(), build.c_str());
  linkUpdating = false;
  free(img);
  if (result == 1) {
    Console.printf("[LINK] %s board update did not go through: trying again next time home\n", peer.name);
    showNotice("UPDATE FAIL", note, millis());
  } else if (result == 0) {
    // It came back saying this build, which it does before any of its radio
    // code has run: not yet "installed". loop() decides from the HELLOs that
    // follow (linkTick), and tells the receiver then or on the next arrival.
    strlcpy(peer.trial, build.c_str(), sizeof(peer.trial));
    linkSaveTrial(peer);
    Console.printf("[LINK] %s board restarted into %s: it counts as installed once it has run %lu s with it\n",
                   peer.name, build.c_str(), static_cast<unsigned long>(LINK_TRIAL_KEPT_MS / 1000UL));
    showNotice("UPDATE SENT", note, millis());
  } else {
    strlcpy(peer.bad, build.c_str(), sizeof(peer.bad));
    linkSaveBad(peer);
    if (peer.trial[0]) { peer.trial[0] = '\0'; linkSaveTrial(peer); }
    Console.printf("[LINK] %s board kept its old firmware; build %s is skipped until a newer one\n",
                   peer.name, build.c_str());
    showNotice("UPDATE FAIL", note, millis());
  }
  refreshDisplay(true);
}

// A helper says which build it runs in its HELLO, every 10 s. Right after a
// start (the board powered up at home) it may not have said yet, and an
// update check then would pass it by: wait up to LINK_HELLO_WAIT_MS for each
// one that is talking (or, in the first 30 s, may still be starting) to say it.
constexpr uint32_t LINK_HELLO_WAIT_MS = 12000;
static void linkUpdateHelpers() {
  if (!receiverReachable()) return;      // nothing to fetch their builds from
  const uint32_t t0 = millis();
  while (millis() - t0 < LINK_HELLO_WAIT_MS) {
    bool waiting = false;
    for (LinkPeer* p : {&linkBt, &linkC5}) {
      portENTER_CRITICAL(&linkMux);
      const bool said = p->hello.build[0] != '\0';
      portEXIT_CRITICAL(&linkMux);
      if (!said && (p->lastAt || millis() < 30000UL)) waiting = true;
    }
    if (!waiting) break;
    feedLoopWatchdog();
    delay(50);
  }
  linkUpdateOne(linkBt, "bt");
  linkUpdateOne(linkC5, "c5");
}

// A helper's trial ended (linkTick) while this board is still at home: the
// receiver is asked again, which tells it what the helper runs now and which
// build it would not keep, so the review page does not show a build as
// running that was put back. Away from home this waits for the next arrival,
// whose own check says the same.
static void linkTellTrials() {
  if (!linkBt.tell && !linkC5.tell) return;
  if (!receiverReachable()) return;
  if (linkBt.tell) linkUpdateOne(linkBt, "bt");
  if (linkC5.tell) linkUpdateOne(linkC5, "c5");
  linkBt.tell = linkC5.tell = false;     // a helper not talking just now is asked about on the next arrival
}
#endif  // ENABLE_LINK
#endif  // AUTO_UPDATE
#endif  // AUTO_UPLOAD

// Runs every loop() while a web mode is up.
static void maintTick(uint32_t now) {
  if (!maintActive) return;
  webPrintEvents(now);
#if HOME_SYNC
  if (!maintRoad) {
    const bool up = (WiFi.status() == WL_CONNECTED);
    static uint32_t lostMs    = 0;     // time without a usable link in this episode
    static uint32_t goodSince = 0;
    static uint32_t lastTick  = now;
    // Capped: after a long blocking job (upload on arrival, a big log
    // download) one weak reading must not count as seconds of being gone.
    const uint32_t step = std::min<uint32_t>(now - lastTick, 1000UL);
    lastTick = now;
    // GPS says we are driving: leave at once, joined or still joining - but
    // only without a known home spot. With one, distance decides (beyond
    // HOME_AREA_OUT_M, below): rolling up the street or the driveway at 10+
    // mph right after joining started used to count as driving away, reboot
    // the board (HOLD=WEB on the screen) and lock it out until the car left.
    if (homeDriving(now) && homeArea(now) == AREA_UNKNOWN) {
      Console.println(F("[HOME] GPS shows driving: back to listening"));
      maintExit("driving away", MAINT_EXIT_LEAVE);
    }
    if (!maintConnected) {
      if (up && !homeJoinedListedAp()) {
        Console.printf("[HOME] joined %s, which is not in HOME_WIFI_BSSID: leaving at once\n", WiFi.BSSIDstr().c_str());
        WiFi.disconnect(false, false);
        maintExit("joined an access point not in HOME_WIFI_BSSID", MAINT_EXIT_RETRY);
        return;
      }
      if (up) {
        maintConnected     = true;
        arrivalJoinMs      = now - arrivalStartAt;
        {
          const uint32_t at = maintAssocAt;
          arrivalAssocMs = (at && at >= arrivalStartAt) ? at - arrivalStartAt : 0;
        }
        arrivalWasFast     = maintFastJoin;       // still set = the direct join worked
        maintRetryMagic    = 0;                   // joined: no more back-off
        maintRetryCount    = 0;
        maintLastRequestAt = now;
        lostMs             = 0;
        goodSince          = now;
        WiFi.setTxPower(WEB_TX_POWER_HOME);       // some drivers reset it on connect
        // Weak at the parking spot: the upload crawls at 13 dBm. A bit more
        // power for the transfer (watch the Overview's power-dip card).
        if (WiFi.RSSI() < HOME_WEAK_RSSI && !homeNoTxBoost) {
          WiFi.setTxPower(WEB_TX_POWER_HOME_WEAK);
          Console.printf("[HOME] weak home signal (%d dBm): transmit power raised for the upload\n",
                         static_cast<int>(WiFi.RSSI()));
        }
        Console.printf("[HOME] joined %s (%d dBm, channel %d)\n",
                       WiFi.BSSIDstr().c_str(), static_cast<int>(WiFi.RSSI()), static_cast<int>(WiFi.channel()));
        maintStartServices();
        Console.printf("[HOME] joined, web page at http://%s (or http://%s.local)\n",
                      WiFi.localIP().toString().c_str(), DEVICE_HOSTNAME);
        Console.println(F("[HOME] the phone must be on a network that can reach this address "
                          "(same network, no client isolation / IoT firewall)"));
        lastRenderedState = DisplaySnapshot{};
#if AUTO_UPLOAD
        // Parked at home: Bluetooth scanning shares the radio with Wi-Fi and
        // slows every transfer, so it pauses until uploads and updates are done.
        uploadPause();
        const uint32_t upStart = millis();
        uploadBytesSent = 0;
        receiverGone = false;
        syncDriveNumber();              // a new or erased board: carry on after the receiver's last drive
        const bool uploaded = uploadOnArrival(now);
        const uint32_t upMs = millis() - upStart;
        fetchQuietList();
        if (uploaded && receiverReachable()) sendArrivalReport(upMs);   // nothing sent: no arrival to report
#if !AUTO_UPDATE
        homeProofAsk();                 // no update check to prove a new build: one question instead
#endif
#if AUTO_UPDATE
        checkForUpdate(millis());       // restarts if there was one: the helpers follow next time
#if ENABLE_LINK
        linkUpdateHelpers();
#endif
#endif
        maintLastRequestAt = millis();
#endif
        uploadResume();                 // Bluetooth back on (paused since the join started)
      } else if (maintFastJoin && maintAssocAt == 0 && (now - maintStartedAt) >= MAINT_FAST_JOIN_MS) {
        // Not even associated: that AP did not take us, scan every channel.
        // (Associated and only waiting for an address is left alone: giving
        // up then threw away a join that was about to finish.)
        maintFastJoin = false;
        Console.println(F("[HOME] fast join did not connect: scanning all channels"));
        WiFi.disconnect(false, false);
        homeJoinAnyChannel();
      } else if ((now - maintStartedAt) >= MAINT_JOIN_TIMEOUT_MS) {
        maintExit("could not join home Wi-Fi in 20 s (out of range, or check secrets.h) - will retry", MAINT_EXIT_RETRY);
      }
      return;
    }
    // Drove off: router gone, or so weak you are clearly leaving. Time
    // without a usable link adds up across drop-outs (the edge of its range,
    // around a corner); only MAINT_RECOVER_MS of steady link clears it.
    // Leaving locks home mode until you have been away HOME_RELEASE_MS, so
    // it does not grab your Wi-Fi again at the end of the street.
    const bool leaving = !up || (WiFi.RSSI() <= HOME_LEAVE_RSSI);
    // Parked (GPS shows you stopped) with a poor link is not driving away:
    // keep trying to reconnect, and after a while back off and retry
    // instead of locking home mode (which needed a power cycle to undo).
    static uint32_t parkedLostMs = 0;
    static uint32_t lastReconnect = 0;
    const HomeArea area = homeArea(now);
    if (area == AREA_OUTSIDE) maintExit("left the home area (GPS)", MAINT_EXIT_LEAVE);
    homePosLearn(now, up ? WiFi.RSSI() : homeBeaconRssi);   // joining or joined
    // In the home area, or stopped: a poor link is never "leaving".
    const bool parked = area == AREA_INSIDE || area == AREA_NEAR ||
                        (gpsFixFresh(now) && gps.speedMph < HOME_STOPPED_MPH);
    if (leaving && parked) {
      goodSince = 0;
      lostMs = 0;
      parkedLostMs += step;
      if (!up && (now - lastReconnect) >= MAINT_PARKED_RETRY_MS) {
        lastReconnect = now;
        Console.println(F("[HOME] parked, home Wi-Fi link lost: reconnecting"));
        WiFi.reconnect();
      }
      if (parkedLostMs >= MAINT_PARKED_GIVEUP_MS)
        maintExit("home Wi-Fi too weak where parked - will retry", MAINT_EXIT_RETRY);
    } else if (leaving) {
      parkedLostMs = 0;
      goodSince = 0;
      lostMs += step;
      if (lostMs >= MAINT_LOST_MS) {
        Console.printf("[HOME] home Wi-Fi %s: back to listening\n", up ? "very weak" : "gone");
        maintExit("home Wi-Fi out of reach", MAINT_EXIT_LEAVE);
      }
    } else {
      parkedLostMs = 0;
      if (goodSince == 0) goodSince = now;
      if (lostMs != 0 && (now - goodSince) >= MAINT_RECOVER_MS) lostMs = 0;
    }
  }
#endif
#if AUTO_UPLOAD && AUTO_UPDATE && ENABLE_LINK
  if (!maintRoad && maintConnected) linkTellTrials();
#endif
  if (maintRoad) dnsServer.processNextRequest();   // captive portal answers
  webServer.handleClient();
  ArduinoOTA.handle();
  // Fresh millis(): handleClient() above may just have moved maintLastRequestAt
  // past `now`, and an unsigned now - later underflows to ~4 billion ms.
  if (timeReached(millis(), maintLastRequestAt + MAINT_IDLE_MS)) maintExit("idle timeout", MAINT_EXIT_LOCK);
}

#endif  // WEB_UI

#if HOME_SYNC
// Passive mode: has the home network been in steady view long enough?
static void homeTick(uint32_t now) {
  static uint32_t lastCount   = 0;
  static uint32_t lastSeen    = 0;
  static bool     haveSeen    = false;
  static uint32_t streakStart = 0;
  static bool     streak      = false;
  if (maintActive) return;

  const uint32_t count = homeBeaconCount;
  if (count != lastCount) {
    lastCount = count;
    if (!streak) { streak = true; streakStart = now; }
    haveSeen = true;
    lastSeen = now;
    homeHeardAt = now;
  } else if (streak && (now - lastSeen) >= HOME_GAP_MS) {
    streak = false;
  }

  static uint32_t stoppedSince = 0;      // GPS fresh and under HOME_STOPPED_MPH since
  const bool stoppedNow = gpsFixFresh(now) && gps.speedMph < HOME_STOPPED_MPH;
  if (!stoppedNow) stoppedSince = 0;
  else if (stoppedSince == 0) stoppedSince = now;
  const bool heardNow = haveSeen && (now - lastSeen) < HOME_GAP_MS;
  const uint32_t settleMs = (now < HOME_BOOT_JOIN_MS && homeBeaconRssi >= HOME_JOIN_RSSI) ? 0 : HOME_SETTLE_MS;
  const bool settled  = streak && (now - streakStart) >= settleMs;
  homePosLearn(now, heardNow ? homeBeaconRssi : -127);   // parked next to your Wi-Fi: this is home

  // Why it is not joining, written to the home log once each time the reason
  // changes - only while the home Wi-Fi is in view (not all over town).
  static uint8_t lastHold = 0;
  auto hold = [&](uint8_t id, const char* why) {
    if (!settled) { lastHold = 0; return; }
    if (id != lastHold) { lastHold = id; homeLog(now, "home Wi-Fi in view, not joining: %s", why); }
  };

  // With a GPS fix and a known home spot, the home area decides: join within
  // HOME_AREA_IN_M, back to listening beyond HOME_AREA_OUT_M. In between
  // (GPS drift, or parked away from the learned spot) it joins once stopped.
  // No fix or no spot yet: the Wi-Fi signal decides, as before.
  const HomeArea area = homeArea(now);
  if (!driveLeftHome && (area == AREA_OUTSIDE || homeDriving(now) ||
                         (haveSeen ? now - lastSeen : now) >= HOME_RELEASE_MS)) {
    driveLeftHome = true;
    Console.println(F("[LOG] away from home: this drive's full record is kept"));
  }
  // Home again after driving off without a restart: a new arrival. What an
  // earlier one left behind (a save to leave out, its back-off) is over.
  static EntryAway entryAway;
  const EntryPlace place = area == AREA_OUTSIDE ? ENTRY_OUTSIDE
                         : (area == AREA_INSIDE || area == AREA_NEAR || heardNow) ? ENTRY_HOME : ENTRY_UNSURE;
  if (entryAway.back(place, haveSeen ? now - lastSeen : now, now)) {
    skipEntrySave   = false;
    crashedInSave   = false;
    saveSkipMagic   = 0;
    maintRetryMagic = 0;
    maintRetryCount = 0;
    homeJoinTurn    = 0;
    homeRetryAt     = 0;
  }
  if (area == AREA_OUTSIDE) {               // away: listening, and ready for the next arrival
    if (homeLocked) {
      homeLocked = false;
      homeLockLeave = false;
      homeLog(now, "outside the home area: re-armed");
    }
    homeRetryAt = 0;
    // Parked beside the home Wi-Fi, yet outside the stored home area: the
    // stored spot is wrong (home moved, or it was learned or typed in wrong).
    // The board stays in listening mode here, and used to say nothing at all
    // about why. One line, with the way out. It does not join here, so the
    // line is read on the console (USB, or the page in road access); the
    // receiver's Home Wi-Fi log gets it with the next join. What it advises
    // follows the rules of homePosLearn (entrySpotAdvice).
    if (settled && homeBeaconRssi >= HOME_JOIN_RSSI && stoppedSince != 0 &&
        (now - stoppedSince) >= HOME_NEAR_STOPPED_MS) {
      const float off = metersBetween(static_cast<float>(gps.lat), static_cast<float>(gps.lon), homeLat, homeLon);
      char why[128];
      snprintf(why, sizeof(why), "parked %.0f m from the stored home spot (%s)", static_cast<double>(off),
               entrySpotAdviceText(entrySpotAdvice(off, 2 * HOME_AREA_OUT_M, homeBeaconRssi, HOME_LEARN_RSSI)));
      hold(8, why);
    } else if (!settled || lastHold != 8) {
      lastHold = 0;
    }
    return;
  }

  if (homeLocked) {
    const uint32_t away = haveSeen ? (now - lastSeen) : now;   // since boot if never heard
    // A drive-away lock that was wrong (you pulled in after all): parked with
    // the home Wi-Fi in view clears it - also in the home area, where it used
    // to hold until you drove off again (only a power cycle got it back).
    static uint32_t strongSince = 0;
    const bool strong = streak && homeBeaconRssi >= HOME_PARKED_RSSI && !homeDriving(now);
    if (!strong) strongSince = 0;
    else if (strongSince == 0) strongSince = now;
    const bool parkedHere = (strongSince != 0 && (now - strongSince) >= HOME_PARKED_MS) ||
                            (stoppedSince != 0 && (now - stoppedSince) >= HOME_PARKED_REARM_MS && heardNow) ||
                            (streak && (now - streakStart) >= HOME_REARM_STEADY_MS && !homeDriving(now));
    if (area != AREA_INSIDE && away >= HOME_RELEASE_MS) {
      homeLocked = false;
      homeLockLeave = false;
      homeLog(now, "away from home long enough: re-armed");
    } else if (homeLockLeave && parkedHere) {
      homeLocked = false;
      homeLockLeave = false;
      homeLog(now, "parked at home after all: re-armed");
    } else {
      hold(1, homeLockLeave ? "drove-off lock (clears once parked here)"
                            : "already synced this visit (Exit / idle) - re-arms when you drive off");
      return;
    }
  }
  if (homeRetryAt != 0) {                // a join failed: wait a little before the next try
    if (!timeReached(now, homeRetryAt)) { hold(2, "waiting to retry after a failed join"); return; }
    homeRetryAt = 0;
  }
  if (homeDriving(now)) { hold(3, "driving (GPS 10+ mph)"); return; }

  if (area == AREA_INSIDE) {
    const bool policeMoving = alertView.active && alertView.tier == TIER_HIGH && !alertView.quiet && !stoppedNow;
    if (policeMoving) { hold(4, "POLICE alert while moving"); return; }
    arrivalHeardAt = heardNow ? streakStart : now;
    maintEnter(now, "in the home area (GPS)");
    return;
  }
  if (area == AREA_NEAR) {
    if (!settled) return;
    if (stoppedSince == 0 || (now - stoppedSince) < HOME_NEAR_STOPPED_MS) {
      hold(5, "75-150 m from the home spot, not stopped yet");
      return;
    }
    arrivalHeardAt = streakStart;
    maintEnter(now, "stopped near the home spot (GPS)");
    return;
  }

  // No GPS fix (or no home spot yet). Only a POLICE alert while moving holds
  // home mode back (it would stop Wi-Fi listening mid-encounter).
  const bool holdForAlert = alertView.active && alertView.tier == TIER_HIGH && !alertView.quiet && !stoppedNow &&
                            (now - streakStart) < HOME_STEADY_MS;   // not forever: a neighbour's gear
  // Not from the street: a decent signal, or stopped a while (a stop sign
  // down the road is only a few seconds), or heard for a while.
  const bool stoppedLong = stoppedSince != 0 && (now - stoppedSince) >= HOME_NEAR_STOPPED_MS;
  const bool joinable = homeBeaconRssi >= HOME_JOIN_RSSI || stoppedLong ||
                        (now - streakStart) >= HOME_JOIN_ANYWAY_MS;
  if (!settled) return;
  if (holdForAlert) { hold(4, "POLICE alert while moving"); return; }
  if (!joinable) {
    if (gpsFixFresh(now)) hold(6, "home spot not learned yet, home Wi-Fi still weak and not parked");
    else                  hold(7, "no GPS fix, home Wi-Fi still weak and not parked");
    return;
  }
  arrivalHeardAt = streakStart;
  maintEnter(now, "home Wi-Fi in view");
}
#endif  // HOME_SYNC

// ============================================================
// UPDATE PROBATION: going back after a bad update
// ============================================================
// The firmware that installs an update (automatic, web page or ArduinoOTA)
// marks it "pending". The new build counts its own crash restarts until it
// has run UPDATE_PROVEN_MS in one go; after UPDATE_MAX_CRASHES it switches
// back to the previous firmware, still in the other slot, and records its
// own name as bad so it is never installed again (a new commit gets a new
// name). Brownouts don't count: that is the car supply, not the firmware.
constexpr uint8_t  UPDATE_MAX_CRASHES = 3;
constexpr uint32_t UPDATE_PROVEN_MS   = 5UL * 60UL * 1000UL;
static bool updateProbation = false;

// Called BEFORE the step that makes the new build the one to start
// (Update.end()), and unmarkUpdatePending() if that step fails. It was called
// after: power going between the two left the new build running with no crash
// guard and no "must reach home" check, and a build that crashed at every
// start then stayed. The note says who wrote it ("from", airwatch_guard.h),
// so if the power goes before the new build is in place, this build does not
// put itself on trial at its next start (updateGuardBoot drops the note).
// "img" is the note of which image the trial notes belong to, where a build
// keeps one: it is put back with the rest, or a failed install would leave a
// trial with no owner for the next image started (one flashed over USB) to inherit.
// "was": this build's own trial notes as they were, kept in the notes too when
// it is on trial itself, for the start after a power cut (updateGuardBoot):
// what is kept in memory here is gone by then.
static struct { bool pending, unproven, hadImg; uint8_t crashes, arrivals; uint16_t boots; char img[24]; } updWas;
static bool updMarked = false;

// The chip's two counters of "which slot starts" (the first four bytes of each
// half of its otadata, 4 KB apart): one goes up whenever another slot is made
// the one to start, by any build. Only read here. known = false when they
// cannot be read: the note then never counts as "nothing was switched".
static UpdateSwitches updateSwitchesNow() {
  UpdateSwitches sw;
  const esp_partition_t* od =
      esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_OTA, nullptr);
  sw.known = od && od->size >= 0x1004 &&
             esp_partition_read(od, 0, &sw.a, sizeof(sw.a)) == ESP_OK &&
             esp_partition_read(od, 0x1000, &sw.b, sizeof(sw.b)) == ESP_OK;
  return sw;
}

// The text for an image in a slot, as the notes hold it ("" when it cannot be
// read). out: ENTRY_IMAGE_TEXT characters.
static void updateImageOf(const esp_partition_t* part, char* out) {
  out[0] = '\0';
  esp_app_desc_t desc;
  if (part && esp_ota_get_partition_description(part, &desc) == ESP_OK)
    entryImageText(out, desc.app_elf_sha256, sizeof(desc.app_elf_sha256));
}

// Going back, when what lies in the other slot is not the previous firmware
// but an update whose install was cut off before it ever started ("untried",
// airwatch_guard.h). It was started like the previous firmware, with nothing
// on trial, and a build that had never run was then never undone. It gets the
// notes an update starts with instead, so this build stays its way back.
// Called with this build's own trial notes already cleared and "img" removed.
// true: it is such a build, and the notes are written. The switch failing
// after that needs updateGoBackStayed().
static bool updateGoBackToUntried(Preferences& p, const esp_partition_t* other) {
  char target[ENTRY_IMAGE_TEXT] = "";
  updateImageOf(other, target);
  const String noted = p.isKey("untried") ? p.getString("untried", "") : String();
  const UpdateTrialWas t = updateGoBackStartsWith(updateOtherIsUntried(noted.c_str(), target), AUTO_UPLOAD != 0);
  if (!t.pending) return false;
  p.putBool("pending", true);
  p.putUChar("crashes", t.crashes);
  p.putBool("unproven", t.unproven);
  p.putUChar("arrivals", t.arrivals);
  p.putUShort("boots", t.boots);
  return true;
}
// The switch to it failed (an image that is not whole): this build stays, and
// the notes written for the other one must not put this one on trial again.
static void updateGoBackStayed() {
  Preferences p;
  if (!p.begin("upd", false)) return;
  p.putBool("pending", false);
  p.putBool("unproven", false);
  p.end();
}

[[maybe_unused]] static void markUpdatePending() {
  Preferences p;
  if (!p.begin("upd", false)) return;
  if (!updMarked) {                      // as it was, for unmarkUpdatePending()
    updWas.pending  = p.getBool("pending", false);
    updWas.crashes  = p.getUChar("crashes", 0);
    updWas.unproven = p.getBool("unproven", false);
    updWas.arrivals = p.getUChar("arrivals", 0);
    updWas.boots    = p.getUShort("boots", 0);
    updWas.hadImg   = p.isKey("img");
    updWas.img[0]   = '\0';
    if (updWas.hadImg) p.getString("img", updWas.img, sizeof(updWas.img));
    UpdateTrialWas was;
    was.pending  = updWas.pending;
    was.crashes  = updWas.crashes;
    was.unproven = updWas.unproven;
    was.arrivals = updWas.arrivals;
    was.boots    = updWas.boots;
    char wasText[UPDATE_WAS_TEXT];
    if (updateWasText(wasText, sizeof(wasText), updWas.img, was)) p.putString("was", wasText);
    else if (p.isKey("was")) p.remove("was");
    updMarked = true;
  }
  p.putBool("pending", true);
  p.putUChar("crashes", 0);
  const esp_partition_t* running = esp_ota_get_running_partition();
  char from[96];
  updateFromTag(from, sizeof(from), AIRWATCH_BUILD, running ? running->address : 0, updateSwitchesNow());
  p.putString("from", from);
#if AUTO_UPLOAD
  // ... and it must reach the receiver at home (see homeGuardBoot)
  p.putBool("unproven", true);
  p.putUChar("arrivals", 0);
  p.putUShort("boots", 0);
#endif
  p.remove("img");                    // whose notes these are: the build that starts next says (updateGuardOwner)
  p.end();
}

// The install failed after all: this build's own state is put back.
[[maybe_unused]] static void unmarkUpdatePending() {
  if (!updMarked) return;                // nothing was noted (an error before the upload began)
  updMarked = false;
  Preferences p;
  if (!p.begin("upd", false)) return;
  p.putBool("pending", updWas.pending);
  p.putUChar("crashes", updWas.crashes);
  p.remove("from");
  if (p.isKey("was")) p.remove("was");
  if (updWas.hadImg && updWas.img[0]) p.putString("img", updWas.img);
#if AUTO_UPLOAD
  p.putBool("unproven", updWas.unproven);
  p.putUChar("arrivals", updWas.arrivals);
  p.putUShort("boots", updWas.boots);
#endif
  p.end();
}

// ============================================================
// A NEW BUILD MUST ALSO REACH HOME
// ============================================================
// A build that runs without crashing but can no longer join home Wi-Fi or
// reach the receiver would stay installed, and only USB could fix it: it is
// the one thing an update cannot repair. So a new build is "unproven" until
// the receiver answers it once (an update check or an upload). If it starts
// HOME_PROOF_ARRIVALS separate arrivals home (retries within one arrival count
// once), or HOME_PROOF_BOOTS starts, without getting through, it goes back to
// the previous build (still in the other slot). When that build gets through
// on its first arrival, the network was fine and the new build was at fault:
// a strike against it. One strike: it is offered again (an outage that ended
// just then looks the same). Two strikes (two installs that never got home):
// it is marked bad and skipped until a newer build. If the previous build
// does not get through either, the network was the problem: no strike.
constexpr uint8_t  HOME_PROOF_ARRIVALS = 3;
constexpr uint16_t HOME_PROOF_BOOTS    = 30;
static bool homeUnproven = false;

// blame: it tried to reach home and failed (so the previous build may mark it bad
// if IT gets through on its first arrival); not after a trip that never came home.
[[maybe_unused]] static void homeRollback(const char* why, bool blame) {
  const esp_partition_t* other = esp_ota_get_next_update_partition(nullptr);
  esp_app_desc_t desc;
  Preferences p;
  if (!p.begin("upd", false)) return;
  p.putBool("unproven", false);       // either way: never try this twice
  homeUnproven = false;
  p.putBool("pending", false);        // and nothing of this build's trial is left for the
  p.putUChar("crashes", 0);           // previous one to take for its own (updateGuardOwner)
  p.remove("img");
  if (!other || esp_ota_get_partition_description(other, &desc) != ESP_OK) {
    p.end();
    Console.printf("[UPDATE] build %s %s, but there is no previous firmware to go back to\n", AIRWATCH_BUILD, why);
    return;
  }
  // An update that was cut off and never ran lies there: it starts on trial,
  // and is no "previous build" whose first arrival could say this one was at fault.
  const bool untried = updateGoBackToUntried(p, other);
  if (blame && !untried) {
    p.putString("rb_from", AIRWATCH_BUILD);   // the previous build confirms (or not) on its first arrival
    p.putUChar("rb_arr", 0);
  }
  p.end();
  if (untried)
    Console.printf("[UPDATE] build %s %s: starting the update that was cut off before (%s), on trial\n",
                   AIRWATCH_BUILD, why, desc.version);
  else
    Console.printf("[UPDATE] build %s %s: going back to the previous firmware (%s)\n", AIRWATCH_BUILD, why, desc.version);
  if (esp_ota_set_boot_partition(other) == ESP_OK) {
    delay(300);
    esp_restart();
  }
  if (untried) updateGoBackStayed();
  Console.println(F("[UPDATE] could not switch back - staying on this build"));
}

// setup(), after updateGuardBoot: count this start of an unproven build.
static void homeGuardBoot() {
#if AUTO_UPLOAD
  Preferences p;
  if (!p.begin("upd", false)) return;
  homeUnproven = p.getBool("unproven", false);
  if (!homeUnproven) { p.end(); return; }
  const uint16_t boots = p.getUShort("boots", 0) + 1;
  p.putUShort("boots", boots);
  const uint8_t arrivals = p.getUChar("arrivals", 0);
  p.end();
  Console.printf("[UPDATE] new build %s: kept once it reaches the receiver at home (start %u, arrivals %u)\n",
                 AIRWATCH_BUILD, static_cast<unsigned>(boots), static_cast<unsigned>(arrivals));
  if (boots > HOME_PROOF_BOOTS)
    homeRollback("never reached the receiver in 30 starts", /*blame=*/arrivals > 0);
#endif
}

// maintEnter() (home Wi-Fi): one more arrival for an unproven build. On the
// previous build after going back: only its FIRST arrival decides; if that
// fails too, the network was the problem, so nothing is marked bad and the
// new build is offered again later.
[[maybe_unused]] static void homeGuardArrival() {
#if AUTO_UPLOAD
  // retries of one arrival count once
  if (!entryIsNewArrival(maintRetryMagic == MAINT_RETRY_MAGIC, maintRetryCount, crashedInSave)) return;
  Preferences p;
  if (!p.begin("upd", false)) return;
  if (p.getString("rb_from", "").length()) {
    if (p.getUChar("rb_arr", 0) >= 1) {
      Console.printf("[UPDATE] this build did not reach home on its first arrival either: the network was the "
                     "problem, so build %s is not marked bad\n", p.getString("rb_from", "").c_str());
      p.remove("rb_from");
      p.remove("rb_arr");
    } else {
      p.putUChar("rb_arr", 1);
    }
  }
  if (!homeUnproven) { p.end(); return; }
  const uint8_t arrivals = p.getUChar("arrivals", 0);
  if (arrivals >= HOME_PROOF_ARRIVALS) {
    p.end();
    homeRollback("did not reach the receiver on 3 arrivals home", /*blame=*/true);
    return;
  }
  p.putUChar("arrivals", arrivals + 1);
  p.end();
#endif
}

// The receiver answered (update check or upload): this build reaches home.
[[maybe_unused]] static void homeContactOk() {
#if AUTO_UPLOAD
  static bool done = false;
  if (done) return;
  done = true;
  Preferences p;
  if (!p.begin("upd", false)) return;
  if (homeUnproven) {
    p.putBool("unproven", false);
    homeUnproven = false;
    p.remove("strike_b");             // it got home: any strike was an outage
    p.remove("strikes");
    Console.printf("[UPDATE] build %s reached the receiver: kept\n", AIRWATCH_BUILD);
    if (!updateProbation) {            // and it has run its crash check: the server moved past any bad one
      p.remove("bad");
      p.remove("bad_why");
      updateBadBuild[0] = '\0';
      p.remove("img");                 // the trial is over, so is its note of the image (updateGuardOwner)
    }
  }
  const String from = p.getString("rb_from", "");
  if (from.length() && from != AIRWATCH_BUILD) {
    // this (previous) build gets through where the new one did not: a strike against it
    const uint8_t strikes = (p.getString("strike_b", "") == from) ? p.getUChar("strikes", 0) + 1 : 1;
    p.putString("strike_b", from);
    p.putUChar("strikes", strikes);
    if (strikes >= 2) {
      p.putString("bad", from);
      p.putString("bad_why", "no_home");
      strlcpy(updateBadBuild, from.c_str(), sizeof(updateBadBuild));
      strlcpy(updateBadWhy, "no_home", sizeof(updateBadWhy));
      Console.printf("[UPDATE] build %s never reached home here, twice; it will not be installed again "
                     "(a newer one will be)\n", from.c_str());
    } else {
      Console.printf("[UPDATE] build %s did not reach home here; it is tried once more\n", from.c_str());
    }
  }
  if (from.length()) { p.remove("rb_from"); p.remove("rb_arr"); }
  p.end();
#endif
}

// A new build still unproven after the arrival's own requests asks the
// receiver one question, so its answer can count. With AUTO_UPDATE 0 (testing
// your own builds) there is no update check, and a start at home with nothing
// new to upload sent nothing that counted: a build put on from the web page
// was taken off again on its 4th arrival, though the receiver had answered
// every time. An answer from the receiver's program counts (200, or 404 from
// one too old for the question); no answer, or a refused token (403), does
// not, so a wrong address or token still sends the build back.
[[maybe_unused]] static void homeProofAsk() {
#if AUTO_UPLOAD
  if (!homeUnproven || !receiverReachable()) return;
  HTTPClient http;
  http.setTimeout(5000);
  if (!http.begin(serverUrl("/drive?car=" CAR_NAME))) return;
  http.addHeader("X-AirWatch-Token", UPLOAD_TOKEN);
  const int code = http.GET();
  http.end();
  receiverAnswer(code);
  if (entryAnswerProvesHome(code)) homeContactOk();
#endif
}

static bool resetWasCrash(esp_reset_reason_t r) {
  return r == ESP_RST_PANIC || r == ESP_RST_INT_WDT || r == ESP_RST_TASK_WDT || r == ESP_RST_WDT;
}

// Whose trial is it? The notes of a build on trial (pending, crashes, unproven,
// arrivals, boots) said nothing about which firmware they were for, and
// flashing over USB leaves them where they are. A build put on by USB took
// over the counts of the build before it: with three arrivals already counted
// it was switched to the other slot on its first arrival home, before it had
// tried anything, or after a single crash. The first start of a new build now
// writes down which image it is (the checksum in its header, different for
// every compile); a start that finds another image's notes drops them.
// The running image's text for that note ("" when it cannot be read).
// out: ENTRY_IMAGE_TEXT characters.
static void updateImageMine(char* out) {
  updateImageOf(esp_ota_get_running_partition(), out);
}

// Called first thing in setup(), before the two guards read the notes.
static void updateGuardOwner() {
  char mine[ENTRY_IMAGE_TEXT] = "";
  updateImageMine(mine);
  Preferences p;
  if (!p.begin("upd", false)) return;
  const bool pending  = p.getBool("pending", false);
  const bool unproven = p.getBool("unproven", false);
  const bool onTrial  = pending || unproven;
  // Notes just as an install leaves them are this build's own even beside
  // another image's note: a build from before the note installed it, and left
  // lying what a trial it took over by USB had written (airwatch_entry.h).
  const bool fresh = entryTrialFresh(pending, p.getUChar("crashes", 0), unproven,
                                     p.getUChar("arrivals", 0), p.getUShort("boots", 0));
  const String noted = p.isKey("img") ? p.getString("img", "") : String();
  switch (entryTrialNotes(onTrial, noted.c_str(), mine, fresh)) {
    case TRIAL_NOTES_NEW:
      p.putString("img", mine);
      break;
    case TRIAL_NOTES_DONE:                // left by a build whose trial ended before this was removed there
      p.remove("img");
      break;
    case TRIAL_NOTES_OTHERS:
      p.putBool("pending", false);
      p.putUChar("crashes", 0);
      p.putBool("unproven", false);
      p.putUChar("arrivals", 0);
      p.putUShort("boots", 0);
      p.remove("img");
      Console.printf("[UPDATE] build %s was not installed as an update (USB?): the trial notes of the build "
                     "before it are dropped\n", AIRWATCH_BUILD);
      break;
    default:
      break;
  }
  p.end();
}

// In setup(), after updateGuardOwner and before anything that could be what crashes.
static void updateGuardBoot() {
  Preferences p;
  if (!p.begin("upd", false)) return;
  strncpy(updateBadBuild, p.getString("bad", "").c_str(), sizeof(updateBadBuild) - 1);
  strncpy(updateBadWhy, p.getString("bad_why", "crashed").c_str(), sizeof(updateBadWhy) - 1);
  {
    // A note this very build wrote while installing an update that never became
    // the build to start (power went just before the last step): this is not a
    // new build, so nothing is on trial. Any note is read once and removed.
    // "Never became" is read from the chip's own counters of slot changes, not
    // only from the build's name and slot: the same build installed again into
    // the same slot, by a build from before this that left an old note lying,
    // took itself off trial (airwatch_guard.h).
    // "Nothing on trial" was written whatever this build had been: one that was
    // on trial itself when it began the install (inside its crash check, or not
    // yet through to the receiver) lost both checks for good. Its notes as they
    // were are kept in "was" for this start, and go back if they are this
    // image's (updateCutOffPutsBack). Read once and removed, like the note.
    // The other slot then holds the update that was cut off, not the firmware
    // from before this build: which image that is goes into "untried", so going
    // back to it later starts it on trial (updateGoBackToUntried). An image that
    // finds its own text there is running now, so it is untried no longer.
    char mine[ENTRY_IMAGE_TEXT] = "";
    updateImageMine(mine);
    if (p.isKey("untried") && p.getString("untried", "") == mine) p.remove("untried");
    const String from = p.getString("from", "");
    const String wasText = p.isKey("was") ? p.getString("was", "") : String();
    if (from.length()) {
      const esp_partition_t* running = esp_ota_get_running_partition();
      if (p.getBool("pending", false) &&
          updateNeverSwitched(from.c_str(), AIRWATCH_BUILD, running ? running->address : 0, updateSwitchesNow())) {
        const UpdateTrialWas was = updateCutOffPutsBack(wasText.c_str(), mine);
        p.putBool("pending", was.pending);
        p.putUChar("crashes", was.crashes);
        p.putBool("unproven", was.unproven);
        if (was.pending || was.unproven) {
          p.putUChar("arrivals", was.arrivals);
          p.putUShort("boots", was.boots);
        }
        char cutOff[ENTRY_IMAGE_TEXT] = "";
        updateImageOf(esp_ota_get_next_update_partition(nullptr), cutOff);
        if (cutOff[0]) p.putString("untried", cutOff);
        Console.printf("[UPDATE] an update was cut off just before it was in place (power?): still build %s, %s\n",
                       AIRWATCH_BUILD, (was.pending || was.unproven) ? "on trial as it was before" : "nothing on trial");
      }
      p.remove("from");
    }
    if (p.isKey("was")) p.remove("was");
  }
  if (p.getBool("pending", false)) {
    uint8_t crashes = p.getUChar("crashes", 0);
    if (resetWasCrash(esp_reset_reason())) p.putUChar("crashes", ++crashes);
    const esp_partition_t* other = esp_ota_get_next_update_partition(nullptr);
    esp_app_desc_t desc;
    const bool canGoBack = other && esp_ota_get_partition_description(other, &desc) == ESP_OK;
    // Before going back too: the previous firmware tries the save itself.
    if (entryProbationSaves(true, canGoBack, resetWasCrash(esp_reset_reason()))) {
      skipEntrySave = false;
      saveSkipMagic = 0;
    }
    if (crashes >= UPDATE_MAX_CRASHES && canGoBack) {
      p.putString("bad", AIRWATCH_BUILD);
      p.putString("bad_why", "crashed");
      p.putBool("pending", false);
      p.putUChar("crashes", 0);
      p.putBool("unproven", false);       // the crash guard decided: nothing left to prove
      p.remove("img");                    // this build's trial is over (updateGuardOwner)
      // an update that was cut off and never ran lies there: it starts on trial
      const bool untried = updateGoBackToUntried(p, other);
      p.end();
      if (untried)
        Console.printf("[UPDATE] build %s crashed %u times since it was installed: starting the update that "
                       "was cut off before (%s), on trial\n", AIRWATCH_BUILD, static_cast<unsigned>(crashes), desc.version);
      else
        Console.printf("[UPDATE] build %s crashed %u times since it was installed: going back to the "
                       "previous firmware (%s)\n", AIRWATCH_BUILD, static_cast<unsigned>(crashes), desc.version);
      if (esp_ota_set_boot_partition(other) == ESP_OK) {
        delay(300);
        esp_restart();
      }
      if (untried) updateGoBackStayed();
      Console.println(F("[UPDATE] could not switch back - staying on this build"));
      return;
    }
    if (crashes >= UPDATE_MAX_CRASHES) {
      p.putBool("pending", false);         // nothing valid to go back to
    } else {
      updateProbation = true;
      Console.printf("[UPDATE] new build %s: kept once it runs %lu min without a crash (%u so far)\n",
                     AIRWATCH_BUILD, static_cast<unsigned long>(UPDATE_PROVEN_MS / 60000UL),
                     static_cast<unsigned>(crashes));
    }
  }
  p.end();
  if (updateBadBuild[0])
    Console.printf("[UPDATE] will not install build %s again (%s)\n", updateBadBuild,
                   strcmp(updateBadWhy, "no_home") == 0 ? "it never reached home here" : "it crashed here");
}

static void updateGuardTick(uint32_t now) {
  if (!updateProbation || now < UPDATE_PROVEN_MS) return;
  updateProbation = false;
  Preferences p;
  if (p.begin("upd", false)) {
    p.putBool("pending", false);
    p.putUChar("crashes", 0);
    if (!homeUnproven) {                 // a newer build works: the server has moved past the bad one
      p.remove("bad");
      p.remove("bad_why");
      p.remove("img");                   // the trial is over, so is its note of the image (updateGuardOwner)
    }
    p.end();
  }
  if (!homeUnproven) updateBadBuild[0] = '\0';
  Console.printf("[UPDATE] build %s ran %lu min without a crash: kept\n", AIRWATCH_BUILD,
                 static_cast<unsigned long>(UPDATE_PROVEN_MS / 60000UL));
}

// ============================================================
// WHY DID IT LAST RESTART?
// ============================================================
static const char* resetReasonText(esp_reset_reason_t r) {
  switch (r) {
    case ESP_RST_POWERON:   return "power on";
    case ESP_RST_SW:        return "its own reboot";
    case ESP_RST_PANIC:     return "CRASH (software error)";
    case ESP_RST_INT_WDT:   return "FROZE (interrupt watchdog)";
    case ESP_RST_TASK_WDT:  return "FROZE (task watchdog)";
    case ESP_RST_WDT:       return "FROZE (watchdog)";
    case ESP_RST_BROWNOUT:  return "POWER DIPPED (brownout: supply too weak)";
    case ESP_RST_EXT:       return "reset pin";
    case ESP_RST_USB:       return "USB reset (flashing / monitor)";
    case ESP_RST_DEEPSLEEP: return "deep sleep wake";
    default:                return "unknown";
  }
}

// Runs early in setup(). Reads why the chip restarted and, after a crash,
// the saved core dump summary (where in the code it happened).
static void resetReportBegin() {
  const esp_reset_reason_t r = esp_reset_reason();
  lastResetBad = (r == ESP_RST_PANIC || r == ESP_RST_INT_WDT || r == ESP_RST_TASK_WDT ||
                  r == ESP_RST_WDT || r == ESP_RST_BROWNOUT);
  const EntryRestart entry = entryRestart(lastResetBad, r == ESP_RST_SW, webActiveMagic,
                                          maintRetryMagic == MAINT_RETRY_MAGIC, saveSkipMagic);
  crashedInWeb   = entry.inWeb;
  crashedInSave  = entry.inSave;
  skipEntrySave  = entry.skipSave;
  saveSkipMagic  = skipEntrySave ? SAVE_SKIP_MAGIC : 0;
  webActiveMagic = 0;
  size_t n = snprintf(lastResetText, sizeof(lastResetText), "%s%s", resetReasonText(r),
                      crashedInSave ? " while closing the full record" : crashedInWeb ? " while the web page was up" : "");
  if (r == ESP_RST_PANIC) {
    esp_core_dump_summary_t* sum = static_cast<esp_core_dump_summary_t*>(malloc(sizeof(esp_core_dump_summary_t)));
    if (sum && esp_core_dump_get_summary(sum) == ESP_OK) {
      n = std::min(n, sizeof(lastResetText) - 1);    // snprintf returns the untruncated length
      n += snprintf(lastResetText + n, sizeof(lastResetText) - n, " | task=%s pc=0x%08lx cause=%lu bt=",
                    sum->exc_task, static_cast<unsigned long>(sum->exc_pc),
                    static_cast<unsigned long>(sum->ex_info.exc_cause));
      n = std::min(n, sizeof(lastResetText) - 1);
      for (uint32_t i = 0; i < sum->exc_bt_info.depth && i < 8 && n < sizeof(lastResetText) - 12; ++i) {
        n += snprintf(lastResetText + n, sizeof(lastResetText) - n, "%s%08lx", i ? "," : "",
                      static_cast<unsigned long>(sum->exc_bt_info.bt[i]));
      }
      esp_core_dump_image_erase();          // report each crash once
    }
    free(sum);
  }
}

// Once the file system is up: keep a short history of bad restarts.
static void resetReportSave() {
  Console.printf("[BOOT] last restart: %s\n", lastResetText);
#if ENABLE_MARK_LOG
  if (!lastResetBad || !markLogReady) return;
  File f = LittleFS.open(RESET_LOG_PATH, FILE_READ);
  const size_t size = f ? f.size() : 0;
  if (f) f.close();
  if (size > RESET_LOG_MAX) LittleFS.remove(RESET_LOG_PATH);
  f = LittleFS.open(RESET_LOG_PATH, FILE_APPEND);
  if (!f) return;
  char when[24] = "";
  if (clockValid()) isoTime(when, sizeof(when), time(nullptr));
  f.printf("drive=%lu%s%s %s\n", static_cast<unsigned long>(bootCount), when[0] ? " time=" : "", when, lastResetText);
  f.close();
#endif
}

static void printResetLog() {
  Console.printf("[BOOT] last restart: %s\n", lastResetText);
#if ENABLE_MARK_LOG
  File f = markLogReady ? LittleFS.open(RESET_LOG_PATH, FILE_READ) : File();
  if (!f || f.size() == 0) { Console.println(F("[BOOT] no crashes / brownouts recorded")); return; }
  Console.println(F("[BOOT] crashes / brownouts (oldest first; drive = boot number):"));
  while (f.available()) Console.write(static_cast<uint8_t>(f.read()));
  f.close();
#endif
}

// ============================================================
// FAIL-FAST INITIALIZATION
// ============================================================

constexpr uint32_t FATAL_SHOW_MS = 30000;

[[noreturn]]
static void fatalInitError(const char* message, esp_err_t err = ESP_OK) {
  buzzerOff();
  strip.setPixelColor(0, 255, 0, 0);
  strip.show();

  Console.println();
  Console.println(F("[FATAL] Passive monitor initialization failed"));
  if (message) Console.printf("[FATAL] %s\n", message);
  if (err != ESP_OK) {
    Console.printf("[FATAL] ESP error: 0x%X (%s)\n",
                  static_cast<unsigned>(err), esp_err_to_name(err));
  }

  if (displayReady) {
    display.clearDisplay();
    display.setTextColor(SSD1306_WHITE);
    display.setTextSize(1);
    display.setCursor(0, 0);
    display.println(F("FATAL INIT ERROR"));
    display.setCursor(0, 12);
    if (message) display.println(message);
    display.display();
  }

  // Shown for half a minute, then a restart that counts as a crash: a new
  // build that cannot start is undone after three of these (updateGuardBoot).
  // It used to wait here for good, which no guard ever saw.
  const uint32_t shownAt = millis();
  while ((millis() - shownAt) < FATAL_SHOW_MS) {
    feedLoopWatchdog();
    delay(1000);
  }
  abort();
}

// ============================================================
// SETUP
// ============================================================

void setup() {
  Serial.begin(115200);
  consoleBegin();
  resetReportBegin();

  // Give a computer up to 1.2 s to open the port so the [INIT] lines are
  // visible when one is attached. On a car charger this simply times out.
  // Only after power-up or a reset from outside (USB, the button): the wait
  // was also made after the board's own restarts and after a crash, freeze or
  // power dip, 1.2 s of not listening each time, on the road, for nobody.
  // (With the board's usual USB mode, an attached computer keeps its port
  // open over those restarts, so it still sees these lines.)
  const esp_reset_reason_t startedBy = esp_reset_reason();
  const bool noSerialWait = startedBy == ESP_RST_SW || startedBy == ESP_RST_BROWNOUT || startedBy == ESP_RST_PANIC ||
                          startedBy == ESP_RST_INT_WDT || startedBy == ESP_RST_TASK_WDT || startedBy == ESP_RST_WDT;
  const uint32_t serialWaitStart = millis();
  while (!noSerialWait && !Serial && (millis() - serialWaitStart) < 1200) {
    delay(10);
  }

#if ARDUINO_USB_CDC_ON_BOOT
  // Native USB serial: never block a write when no computer is attached.
  Serial.setTxTimeoutMs(0);
#endif
  delay(100);
  updateGuardOwner();  // notes left by another firmware image are not this one's
  updateGuardBoot();   // may switch back to the previous firmware and restart
  homeGuardBoot();     // ... as may a new build that keeps not reaching home
  // The rest of setup() is watched as well (with the long time: mounting can
  // mean formatting): a build that hangs in it restarts as a crash and is
  // undone like one that crashes. Until now only loop() was watched.
  loopWatchdog(LOOP_WDT_WEB_MS);

  pinMode(BUZZER_PIN, OUTPUT);
  digitalWrite(BUZZER_PIN, LOW);

  strip.begin();
  dimBegin();
  strip.setBrightness(LED_BRIGHT_DAY);
  strip.clear();
  strip.show();

  Wire.begin(I2C_SDA, I2C_SCL);
  Wire.setClock(OLED_I2C_HZ);
  Wire.setTimeOut(25);

  if (!display.begin(SSD1306_SWITCHCAPVCC, SCREEN_ADDRESS)) {
    fatalInitError("SSD1306 allocation failed");
  }
  displayReady = true;
  if (OLED_FLIP) display.setRotation(2);     // screen mounted upside down

  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1);
  display.setCursor(0, 0);
  display.println(F("PASSIVE AIR WATCH"));
  display.setCursor(0, 12);
  display.println(F("Validating DB..."));
  display.display();

  // Also builds the first-octet bitmap the capture callback relies on, so it
  // must run before promiscuous mode is enabled.
  if (!validateSignatureDatabases()) {
    fatalInitError("Database sanity check failed");
  }
  loadQuietRouters(false);             // secrets.h now; the saved server list once storage is up
#if HOME_SYNC
  homePosBegin();
#endif
#if HOME_SYNC && defined(HOME_WIFI_BSSID)
  parseHomeBssids(HOME_WIFI_BSSID);   // read by the capture callback: fill it before promiscuous mode
#endif

  // Tasks only (Wi-Fi, link) send to it, never an interrupt: PSRAM is fine.
  if (psramFound()) {
    mgmtIeQueueStorage = static_cast<uint8_t*>(heap_caps_malloc(MGMT_IE_QUEUE_SIZE_PSRAM * sizeof(MgmtIeEvent),
                                                                MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (mgmtIeQueueStorage) mgmtIeQueueCap = MGMT_IE_QUEUE_SIZE_PSRAM;
  }
  if (!mgmtIeQueueStorage) {
    mgmtIeQueueStorage = static_cast<uint8_t*>(heap_caps_malloc(MGMT_IE_QUEUE_SIZE * sizeof(MgmtIeEvent),
                                                                MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
    mgmtIeQueueCap = MGMT_IE_QUEUE_SIZE;
  }
  if (mgmtIeQueueStorage)
    mgmtIeQueue = xQueueCreateStatic(
        mgmtIeQueueCap,
        sizeof(MgmtIeEvent),
        mgmtIeQueueStorage,
        &mgmtIeQueueControl);

  headerQueue = xQueueCreateStatic(
      HEADER_QUEUE_SIZE,
      sizeof(HeaderEvent),
      headerQueueStorage,
      &headerQueueControl);

  bleQueue = xQueueCreateStatic(
      BLE_QUEUE_SIZE,
      sizeof(BleEvent),
      bleQueueStorage,
      &bleQueueControl);

  {
    // Tasks only (Wi-Fi, NimBLE, link) touch it, never an interrupt, so its
    // storage may live in PSRAM.
    uint8_t* store = nullptr;
    if (psramFound()) {
      store = static_cast<uint8_t*>(heap_caps_malloc(OBS_QUEUE_SIZE_PSRAM * sizeof(Observation),
                                                     MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
      if (store) obsQueueCap = OBS_QUEUE_SIZE_PSRAM;
    }
    if (!store) store = static_cast<uint8_t*>(heap_caps_malloc(OBS_QUEUE_SIZE * sizeof(Observation),
                                                               MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
    if (store) obsQueue = xQueueCreateStatic(obsQueueCap, sizeof(Observation), store, &obsQueueControl);
  }
  // The "reported this second" throttles: 8x bigger in PSRAM (tasks only touch them).
  if (psramFound()) {
    ObsThrottle* all[] = {&wifiObsThrottle, &bleObsThrottle, &wifiCapThrottle
#if ENABLE_LINK
                          , &linkWifiObsThrottle, &linkBleObsThrottle, &linkWifiCapThrottle
#endif
                         };
    for (ObsThrottle* t : all) {
      uint32_t* k = static_cast<uint32_t*>(ps_calloc(OBS_THROTTLE_SLOTS_PSRAM, sizeof(uint32_t)));
      uint32_t* a = static_cast<uint32_t*>(ps_calloc(OBS_THROTTLE_SLOTS_PSRAM, sizeof(uint32_t)));
      if (k && a) { t->key = k; t->at = a; t->slots = OBS_THROTTLE_SLOTS_PSRAM; }
      else { free(k); free(a); }
    }
  }

  if (!mgmtIeQueue || !headerQueue || !bleQueue || !obsQueue) {
    fatalInitError("Queue allocation failed");
  }

  memset(deviceCache, 0, sizeof(deviceCache));

#if ENABLE_GPS
  Serial1.setRxBufferSize(2048);          // ~2 s of NMEA, covers slow flash writes
  Serial1.begin(GPS_BAUD, SERIAL_8N1, GPS_RX_PIN, -1);   // receive only: D6 stays free
#endif
#if ENABLE_LINK
  linkBegin();
#endif

  // Recently-heard table: in PSRAM when the board has it enabled, else heap.
  if (psramFound()) {
    recentTable = static_cast<RecentEntry*>(ps_calloc(RECENT_TABLE_SIZE_PSRAM, sizeof(RecentEntry)));
    if (recentTable) { recentCap = RECENT_TABLE_SIZE_PSRAM; recentInPsram = true; }
  }
  if (!recentTable) {
    recentTable = static_cast<RecentEntry*>(calloc(RECENT_TABLE_SIZE_RAM, sizeof(RecentEntry)));
    recentCap   = RECENT_TABLE_SIZE_RAM;
  }
  // Index and sort scratch beside the table: only loop() touches them, as it
  // does the table, so PSRAM is as safe here as there.
  if (recentInPsram) {
    recentIndex = static_cast<RecentIndex*>(ps_calloc(recentCap, sizeof(RecentIndex)));
    recentOrder = static_cast<uint16_t*>(ps_calloc(recentCap, sizeof(uint16_t)));
  }
  if (!recentIndex) recentIndex = static_cast<RecentIndex*>(calloc(recentCap, sizeof(RecentIndex)));
  if (!recentOrder) recentOrder = static_cast<uint16_t*>(calloc(recentCap, sizeof(uint16_t)));
  if (recentInPsram) recentProbes = static_cast<ProbeNames*>(ps_calloc(recentCap, sizeof(ProbeNames)));
  // Signal timelines (optional: without them alerts are logged as before)
  if (psramFound()) deviceTimeline = static_cast<int8_t*>(ps_calloc(DEVICE_CACHE_SIZE, TIMELINE_SECONDS));
  if (!deviceTimeline) deviceTimeline = static_cast<int8_t*>(calloc(DEVICE_CACHE_SIZE, TIMELINE_SECONDS));
  if (!recentTable || !recentIndex || !recentOrder) {
    fatalInitError("Recent table allocation failed");
  }

#if ENABLE_MARK_LOG
  pinMode(MARK_BUTTON_PIN, INPUT_PULLUP);
  pinMode(BOOT_BUTTON_PIN, INPUT_PULLUP);
  attachInterrupt(digitalPinToInterrupt(MARK_BUTTON_PIN), markButtonIsr, FALLING);
  attachInterrupt(digitalPinToInterrupt(BOOT_BUTTON_PIN), markButtonIsr, FALLING);
  display.setCursor(0, 24);
  display.println(F("Preparing log..."));   // first boot formats the flash: can take ~10 s
  display.display();
  markLogBegin();
  loadQuietRouters(true);
  if (!markLogReady) {
    Console.println(F("[INIT] Mark log storage failed - marks will not be saved"));
    showNotice("LOG FAILED", "marks will not save", millis());
  } else if (logErased) {
    showNotice("LOG ERASED", "it would not open", millis());
  }
#endif

  WiFi.persistent(false);   // never save Wi-Fi settings to NVS (home mode joins every trip)
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();

  wifi_promiscuous_filter_t filter{};
  filter.filter_mask = WIFI_PROMIS_FILTER_MASK_MGMT | WIFI_PROMIS_FILTER_MASK_DATA;

  esp_err_t err = esp_wifi_set_promiscuous_filter(&filter);
  if (err != ESP_OK) fatalInitError("Promisc filter", err);

  err = esp_wifi_set_promiscuous_rx_cb(&wifi_promiscuous_handler);
  if (err != ESP_OK) fatalInitError("Promisc callback", err);

  const uint8_t initialChannel = SCAN_CHANNELS[0];
  err = esp_wifi_set_channel(initialChannel, WIFI_SECOND_CHAN_NONE);
  if (err != ESP_OK) {
    ++channelErrors;
    fatalInitError("Initial channel", err);
  }
  channelIndex   = 0;
  currentChannel = initialChannel;

  err = esp_wifi_set_promiscuous(true);
  if (err != ESP_OK) fatalInitError("Promisc enable", err);

#if ENABLE_BLE_SCAN
  // BLE is optional at runtime: if it fails, Wi-Fi monitoring carries on.
  bleReady = bleBegin();
  if (!bleReady) Console.println(F("[INIT] BLE scan failed to start - continuing Wi-Fi only"));
#endif

#if WEB_UI
  Console.printf("[INIT] Road access: hold the button 3 s within 15 s of power-up (network \"%s\")\n", ROAD_AP_SSID);
#endif
  resetReportSave();
#if HOME_SYNC
  // Locked = do not open the page by itself until away from home 5 min:
  // after Exit / idle timeout / failed join, and after a crash in web mode
  // (so a crash there cannot turn into a reboot loop in the driveway).
  {
    const bool sw = (esp_reset_reason() == ESP_RST_SW);
    homeLockLeave = sw && (maintLockMagic == MAINT_LEAVE_MAGIC) && !crashedInWeb;
    homeLocked    = (sw && (maintLockMagic == MAINT_LOCK_MAGIC)) || homeLockLeave;
    maintLockMagic = 0;
    // A crash or brownout while joining counts as a failed join: back off
    // (20 s, 40 s ... 5 min) and try again. It used to lock home mode until
    // you drove away, so in the driveway only a power cycle got it back.
    if (crashedInWeb) {
      if (maintRetryMagic != MAINT_RETRY_MAGIC) { maintRetryCount = 0; homeJoinTurn = 0; }
      maintRetryMagic = MAINT_RETRY_MAGIC;
      if (maintRetryCount < 16) ++maintRetryCount;
      ++homeJoinTurn;
      homeNoTxBoost = (esp_reset_reason() == ESP_RST_BROWNOUT);   // the supply sagged: no extra power
    }
    if ((sw || crashedInWeb) && maintRetryMagic == MAINT_RETRY_MAGIC && !homeLocked) {
      const uint8_t n = static_cast<uint8_t>(std::min<uint32_t>(maintRetryCount, 5));
      const uint32_t wait = std::min<uint32_t>(MAINT_RETRY_FIRST_MS << (n ? n - 1 : 0), MAINT_RETRY_MAX_MS);
      homeRetryAt = millis() + wait;
      homeLog(millis(), "boot: last join %s - trying again in %lu s",
              crashedInWeb ? (homeNoTxBoost ? "browned out (power dip)"
                              : crashedInSave ? "crashed closing the full record" : "crashed") : "failed",
              static_cast<unsigned long>(wait / 1000UL));
    } else {
      maintRetryMagic = 0;               // power cut or a clean start: no back-off
      maintRetryCount = 0;
      homeJoinTurn = 0;
    }
  }
  if (homeLocked) homeLog(millis(), "boot: locked (%s)", homeLockLeave ? "drove off" : "Exit / idle after a sync");
  Console.printf("[INIT] Home Wi-Fi maintenance: \"%s\"%s\n", HOME_WIFI_SSID,
                homeLocked ? (homeLockLeave ? " (drove off: re-arms after 1 min away, or when parked at home)"
                                            : " (locked until away from home 1 min)") : "");
#else
  Console.println(F("[INIT] Home Wi-Fi maintenance: off (no secrets.h)"));
#endif
  loopWatchdog(LOOP_WDT_LISTEN_MS);
  dimTick(millis(), true);             // dim now if it's already dark (clock + last known position)
  Console.printf("[INIT] %s\n", FW_MARK);   // the web page's upload looks for this text (airwatch_guard.h)
  Console.printf("[INIT] Firmware build %s (compiled %s %s)%s\n", AIRWATCH_BUILD, __DATE__, __TIME__,
                AUTO_UPDATE ? ", updates itself from the log server" : "");
#if WEB_UI
  if (secretIsExample(WEB_PASSWORD) || secretIsExample(ROAD_AP_PASSWORD))
    Console.printf("[INIT] WARNING: secrets.h still has an example password from the repository (%s%s%s): anyone can "
                   "read it there. Set your own%s.\n",
                   secretIsExample(WEB_PASSWORD) ? "WEB_PASSWORD" : "",
                   secretIsExample(WEB_PASSWORD) && secretIsExample(ROAD_AP_PASSWORD) ? ", " : "",
                   secretIsExample(ROAD_AP_PASSWORD) ? "ROAD_AP_PASSWORD" : "",
                   secretIsExample(ROAD_AP_PASSWORD) ? "; road access stays off until then" : "");
#endif
#if AUTO_UPLOAD
  if (secretIsExample(UPLOAD_TOKEN) || (UPDATE_SIG_REQUIRED && secretIsExample(UPDATE_KEY)))
    Console.println(F("[INIT] WARNING: secrets.h still has the example's UPLOAD_TOKEN or UPDATE_KEY: anyone can read "
                      "it in the repository. Make your own (openssl rand -hex 24), here and on the receiver."));
#endif
  if (CAR_NAME[0]) Console.printf("[INIT] Car: %s (its own builds and drive numbers on the receiver)\n", CAR_NAME);
  Console.println(F("\n[INIT] Passive monitor operational"));
  Console.printf("[INIT] Signatures: %u prefixes, %u SSIDs (%u ignored), %u WPS, %u BLE\n",
                static_cast<unsigned>(NUM_PREFIX_TARGETS),
                static_cast<unsigned>(NUM_SSID_TARGETS),
                static_cast<unsigned>(NUM_IGNORED_SSID_TARGETS),
                static_cast<unsigned>(NUM_WPS_TARGETS),
                static_cast<unsigned>(NUM_BLE_COMPANY_TARGETS + NUM_BLE_SERVICE_TARGETS +
                                      NUM_BLE_NAME_TARGETS));
  Console.printf("[INIT] MgmtIeEvent/HeaderEvent/BleEvent: %u/%u/%u bytes\n",
                static_cast<unsigned>(sizeof(MgmtIeEvent)),
                static_cast<unsigned>(sizeof(HeaderEvent)),
                static_cast<unsigned>(sizeof(BleEvent)));
  Console.printf("[INIT] Queues: mgmt %u, header %u, ble %u entries\n",
                static_cast<unsigned>(mgmtIeQueueCap),
                static_cast<unsigned>(HEADER_QUEUE_SIZE),
                static_cast<unsigned>(BLE_QUEUE_SIZE));
  Console.printf("[INIT] Target cache: %u slots (%u bytes)\n",
                static_cast<unsigned>(DEVICE_CACHE_SIZE),
                static_cast<unsigned>(sizeof(deviceCache)));
  Console.printf("[INIT] BLE scan: %s (%u ms of every %u ms, %s)\n",
                bleReady ? "on" : "off",
                static_cast<unsigned>(bleCodedOn ? BLE_SCAN_WINDOW_CODED_MS : BLE_SCAN_WINDOW_MS),
                static_cast<unsigned>(BLE_SCAN_INTERVAL_MS),
#if AIRWATCH_BLE5
                bleCodedOn ? "BLE 5 extended + long range" : "BLE 5 extended, regular mode"
#else
                "legacy adverts only"
#endif
                );
  Console.printf("[INIT] Mark log: %s, drive #%lu, storage %u%% full (l = print, t = telemetry, h = help)\n",
                markLogReady ? "ready" : "off", static_cast<unsigned long>(bootCount),
                static_cast<unsigned>(markLogPercent));
  Console.printf("[INIT] Recent table: %u devices in %s\n",
                static_cast<unsigned>(recentCap), recentInPsram ? "PSRAM" : "RAM (no PSRAM enabled)");
  Console.printf("[INIT] Free internal SRAM: %u bytes\n",
                static_cast<unsigned>(esp_get_free_internal_heap_size()));

  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1);
  display.setCursor(0, 0);
  display.println(F("PASSIVE AIR WATCH"));
  display.setCursor(0, 12);
  display.println(F("Monitor operational"));
  display.display();

  audioMuted = (muteMagic == MUTE_MAGIC) && (esp_reset_reason() == ESP_RST_SW);
  if (!audioMuted) muteMagic = 0;
  if (audioMuted) Console.println(F("[SND] still muted (3 taps = sound on)"));
  // Start-up sound: ticks, not beeps, so it is quiet and nothing like an alert (an
  // active buzzer has one volume; how long it sounds is what makes it loud). One =
  // power-on, or a restart you asked for (an update, Exit). Two, half a second apart =
  // it crashed, froze or lost power by itself. None after the board's own restart from
  // home Wi-Fi back to listening (you drove off, or a join failed): that one comes
  // while driving, and its old two beeps were taken for a MAYBE (Dec 24, 2026).
  bool ownRestart = false;
#if HOME_SYNC
  ownRestart = (esp_reset_reason() == ESP_RST_SW) && (homeLockLeave || homeRetryAt != 0);
#endif
  if (!ownRestart) {
    bootTick();
    if (lastResetBad) { delay(BOOT_TICK_GAP_MS); bootTick(); }
  }
}

// ============================================================
// MAIN EXECUTION LOOP
// ============================================================

// One pass of everything that must keep running: sound, the capture queues,
// alert decisions and channel hopping. loop() calls it every pass; the mark
// log dump calls it between chunks so the monitor is never deaf.
static void serviceCore() {
  feedLoopWatchdog();          // long jobs that keep calling this (log dumps) are alive
  gpsPoll();
  uint32_t now = millis();
#if ENABLE_MARK_LOG
  markButtonSample(now);       // seen here; loop() acts on it (markButtonTick)
#endif
#if ENABLE_LINK
  linkTick(now);
#endif

  // 1. Buzzer sequencer
  audioTick(now);

  // 2. Per-queue watermark recording
  const uint16_t mgmtDepth = static_cast<uint16_t>(uxQueueMessagesWaiting(mgmtIeQueue));
  const uint16_t hdrDepth  = static_cast<uint16_t>(uxQueueMessagesWaiting(headerQueue));

  if (mgmtDepth > mgmtQueueWatermarkBoot)     mgmtQueueWatermarkBoot = mgmtDepth;
  if (mgmtDepth > mgmtQueueWatermarkInterval) mgmtQueueWatermarkInterval = mgmtDepth;
  if (hdrDepth > headerQueueWatermarkBoot)     headerQueueWatermarkBoot = hdrDepth;
  if (hdrDepth > headerQueueWatermarkInterval) headerQueueWatermarkInterval = hdrDepth;
  const uint16_t bleDepth = static_cast<uint16_t>(uxQueueMessagesWaiting(bleQueue));
  if (bleDepth > bleQueueWatermarkBoot) bleQueueWatermarkBoot = bleDepth;

  // 3. Fairly drain all three queues. The events are static so the 556-byte
  //    management event never sits on the loop task's stack.
  static MgmtIeEvent mgmtEvent;
  static HeaderEvent headerEvent;
  static BleEvent    bleEvent;
  size_t processed = 0;
  while (processed < MAX_EVENTS_PER_LOOP) {
    bool progressed = false;

    if (xQueueReceive(mgmtIeQueue, &mgmtEvent, 0) == pdTRUE) {
      evaluateMgmtIeEvent(mgmtEvent, millis());
      ++processed;
      progressed = true;
    }

    if (processed < MAX_EVENTS_PER_LOOP &&
        xQueueReceive(headerQueue, &headerEvent, 0) == pdTRUE) {
      evaluateHeaderEvent(headerEvent, millis());
      ++processed;
      progressed = true;
    }

    if (processed < MAX_EVENTS_PER_LOOP &&
        xQueueReceive(bleQueue, &bleEvent, 0) == pdTRUE) {
      evaluateBleEvent(bleEvent, millis());
      ++processed;
      progressed = true;
    }

    if (!progressed) break;
  }

  // Mark log: pending observations (8-entry lookup each), at most 128 per pass
  // so a flood never holds up hopping, sound and the button.
  static Observation obsEvent;
  for (int n = 0; n < 128 && xQueueReceive(obsQueue, &obsEvent, 0) == pdTRUE; ++n) {
    recentNote(obsEvent, millis());
  }

  now = millis();

  // 4. Presence tracking, display lead selection, proximity heartbeat
  alertTick(now);
  spotTick(now);
  audioTick(now);

  // 5. Channel hopping state machine (not while joined to home Wi-Fi)
  static uint32_t lastHopTime = 0;
  static bool extendedThisStop = false;
  static bool onTrackStop = false;       // this stop is a tracking visit, not part of the sweep
  static uint8_t refusedTrackCh = 0;     // a channel the radio refused for tracking: not tried again while wanted
  static uint8_t lastWantedTrack = 0;
  if (trackChannel != lastWantedTrack) { lastWantedTrack = trackChannel; refusedTrackCh = 0; }
  if (dwellExtendWanted) {
    dwellExtendWanted = false;
    if (!extendedThisStop) {             // once per stop: the other channels must not starve
      extendedThisStop = true;
      lastHopTime += DWELL_EXTEND_MS;
    }
  }
  const uint32_t stopMs = onTrackStop ? TRACK_DWELL_MS : channelHopMs;
  if (!maintActive && timeReached(now, lastHopTime + stopMs)) {
    const size_t nextIndex = (channelIndex + 1) % NUM_SCAN_CHANNELS;
    // After a sweep stop, visit the tracked target's channel first - unless the
    // sweep is going there next anyway, or has just been there.
    const bool track = !onTrackStop && trackChannel && trackChannel != SCAN_CHANNELS[nextIndex] &&
                       trackChannel != currentChannel && trackChannel != refusedTrackCh;
    const uint8_t nextChannel = track ? trackChannel : SCAN_CHANNELS[nextIndex];

    if (esp_wifi_set_channel(nextChannel, WIFI_SECOND_CHAN_NONE) == ESP_OK) {
      if (!track) channelIndex = nextIndex;    // a tracking visit does not move the sweep on
      currentChannel = nextChannel;
      lastHopTime    = now;
      extendedThisStop = false;
      onTrackStop    = track;
      if (track) ++trackStops;
    } else {
      ++channelErrors;
      if (track) {
        refusedTrackCh = nextChannel;            // the sweep carries on at the next pass
        lastHopTime = now - stopMs;
      } else {
        lastHopTime = now - stopMs + CHANNEL_HOP_RETRY_MS;
      }
    }
  }

  if (!maintActive) wifiWatchdog(now);
  watchListTick(now);
#if ENABLE_BLE_SCAN
  bleWatchdog(now);
#endif
}

void loop() {
  serviceCore();
  const uint32_t now = millis();
  updateGuardTick(now);
  dimTick(now);

#if ENABLE_MARK_LOG
  markButtonTick(now);
  sampleTick(now);
  seenTick(millis());            // fresh: a mark or sample above can take a while
#endif

  // 6. Display state machine
  static uint32_t lastDisplayTime = 0;
  static bool previousInAlert = false;

  bool noticeChanged = false;
  if (noticeActive && timeReached(now, noticeUntil)) {
    noticeActive  = false;
    noticeChanged = true;
  }
  static bool previousNotice = false;
  if (noticeActive != previousNotice || noticeDirty) {
    previousNotice = noticeActive;
    noticeDirty    = false;
    noticeChanged  = true;
  }

  const bool inAlert = alertView.active;
  const bool alertStateChanged = (inAlert != previousInAlert) || noticeChanged;
  const uint32_t refreshCadence = inAlert ? DISPLAY_ALERT_REFRESH_MS : DISPLAY_IDLE_REFRESH_MS;

  if (alertStateChanged || timeReached(now, lastDisplayTime + refreshCadence)) {
    lastDisplayTime = now;
    refreshDisplay(!inAlert || alertStateChanged);
    previousInAlert = inAlert;
  }

#if WEB_UI
  maintTick(millis());
#endif
#if HOME_SYNC
  homeTick(millis());
#endif

  // 7. Serial telemetry & scheduling
  processSerialCommands();
  ledTestTick(millis());
  outputDiagnostics(millis());   // fresh: 'l' / 'j' can run for seconds above
  delay(1);
}

// loop() (setup() too) runs on Arduino's loop task, 8 KB by default. The ROM
// compressor that writes the logs (airwatch_zlog.h) needs several KB of it, on
// top of whatever called it: entering home mode closes the full record, and
// that path overflowed 8 KB ("Stack canary watchpoint triggered (loopTask)",
// a restart every few seconds at home). 20 KB, from ~90 KB of internal RAM
// free; mark headers (the drive) and the arrival report (the way into home mode
// and the uploads) carry the lowest margin seen (loop_stack=).
// (At the end of the file: the macro is a function definition, and the
// Arduino builder puts its own declarations before the first one.)
SET_LOOP_TASK_STACK_SIZE(20 * 1024);
