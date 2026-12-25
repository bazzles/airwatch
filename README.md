# AirWatch

A passive Wi-Fi + Bluetooth LE detector for police equipment, built on a Seeed
XIAO ESP32-S3: 2.4 GHz and Bluetooth on one board, or with two helper boards
(full-time Bluetooth, and 5 GHz Wi-Fi on a XIAO ESP32-C5). It sits on the dash, listens for the radios that patrol cars
and their gear carry (in-vehicle routers, body and fleet cameras, rugged laptops,
TASER/Axon Bluetooth), and beeps when one is near. It has a mark button, so you
can record what was really there; a log you can review later; optional GPS
tagging; and a web page for reading the logs and updating the firmware over Wi-Fi.

It only **listens**. It never connects to, probes or sends anything to the networks
it hears. The one exception is the web page, which needs the board's own Wi-Fi
(see [Web page](#web-page)).

<table>
  <tr>
    <td width="50%"><img src="docs/images/airwatch-idle.jpg" alt="AirWatch on power-up: the screen shows W36 B10 and HOLD=WEB"></td>
    <td width="50%"><img src="docs/images/airwatch-joining.jpg" alt="AirWatch at home: the screen shows JOINING home Wi-Fi, BLE on, back in 15m"></td>
  </tr>
  <tr>
    <td><b>Listening.</b> 36 Wi-Fi and 10 Bluetooth devices heard in the last 30 s. <code>HOLD=WEB</code> is the road-access offer during the first 15 s after power-up.</td>
    <td><b>Parked at home.</b> It is joining the home Wi-Fi for the web page. Bluetooth detection stays on, and it goes back to listening within 15 min.</td>
  </tr>
</table>

> Detections are guesses from radio signatures, not proof. Expect some false
> alarms and some misses. The mark button and the logs exist so you can tell which
> is which and tune the signatures. Check your local laws, and don't fiddle with it
> while driving.

---

## Contents

- [Features](#features)
- [Hardware](#hardware)
- [Wiring](#wiring)
- [Building and flashing](#building-and-flashing)
- [Using it](#using-it)
- [Web page](#web-page)
- [Sending logs home](#sending-logs-home)
- [BLE 5](#ble-5)
- [Automatic firmware updates](#automatic-firmware-updates)
- [Several cars](#several-cars)
- [Logs](#logs)
- [Ask Claude about your data (MCP)](#ask-claude-about-your-data-mcp)
- [Serial commands](#serial-commands)
- [The case](#the-case)
- [Tuning the signatures](#tuning-the-signatures)
- [Repository layout](#repository-layout)
- [License](#license)

---

## Features

- **Wi-Fi and Bluetooth at once.** A promiscuous Wi-Fi sniffer hops channels 1–11
  (weighted to 1/6/11) while a passive BLE scan runs alongside it.
- **Three alert levels.**
  - **POLICE (HIGH):** police-specific signatures, such as Axon / WatchGuard
    network names, TASER/Axon Bluetooth (including the `BWCDEVICE` tag Axon
    body cameras broadcast, which works even when they change address) and
    rugged-laptop WPS names.
  - **MAYBE (LOW):** in-vehicle router vendors (Cradlepoint, Sierra, Peplink,
    Digi), fleet telematics (CalAmp), radio makers besides Motorola (E.F.
    Johnson, Tait), in-car ticket printers (Brother PocketJet on Wi-Fi Direct),
    and broad matches.
  - **MINOR (ECHO):** traffic addressed to a matching device, and drones: the
    Remote ID most drones must broadcast (Wi-Fi and Bluetooth), and Skydio's
    addresses. One tick only, since hobby drones count too.
- **Proximity heartbeat.** For POLICE targets it ticks faster as the signal
  gets stronger. MAYBE targets beep once when they appear, then stay quiet
  (set `HEARTBEAT_MIN_TIER = TIER_LOW` to give them ticks too).
- **MOVING.** A MAYBE that has stayed in range while you drove 400 m or more,
  for at least 15 s, with you moving at 15 mph or more, shows **MOVING** next
  to its signal: a vehicle going your way, not a router you passed (93% of
  MAYBE alerts on the owner's drives never got 400 m). Screen only: its level
  and sound stay the same.
- **No repeat beeps while stopped.** Sitting still (GPS under 3 mph), a MAYBE
  that already beeped on this drive within 1,000 ft of here in the last 15
  minutes - the same device, or another radio of the same router - does not
  beep again: a faint network at the edge of range drops in and out while you
  wait. It still shows on the screen and LED and is logged; the journal marks
  it `hushed=stopped` and the review page says "no beep". It beeps anyway when
  it is 10 dB stronger than before (getting closer), when it beeped somewhere
  else, when it first appears while you are moving, and when there is no GPS
  fix. A beep still waiting for a louder sound to finish has not been heard,
  so it does not count as "before". A beep held back is checked again every
  second while the device is heard: it sounds after all if the device gets that much closer, or comes
  along with you for 1,000 ft. A MINOR tick never holds back a MAYBE. POLICE
  is never held back: its beep and its heartbeat work as always, and one that
  went out of range (8 s silent) and is back within half a minute plays its
  new-alert sound again. The rule is
  in `airwatch_v2/airwatch_hush.h`, tested on a PC by `tools/hush_test.cpp`
  (the tracker's own small rules: `airwatch_track.h`, `tools/track_test.cpp`).
- **Cruiser cluster.** MAYBE devices from two or more different roles in range
  at once (an in-vehicle router, a Motorola/Harris radio, a Toughbook or dock,
  a camera, lights / siren (Federal Signal), or radar / a plate reader) bring the MAYBE heartbeat back while they're around, and
  their journal entries are tagged `cluster`. It never becomes POLICE: a
  contractor's truck can carry the same mix. CalAmp trackers don't count
  towards one (delivery fleets carry them, next to Zebra scanners). The
  radios of one router count as one thing, whatever each is labelled.
- **Distance heard.** Each journal entry records how far you drove while the
  device was in range (`moved=`): a roadside router is a few hundred metres;
  something much longer was moving with you.
- **Night dimming.** After sunset (worked out from the GPS clock and
  position) the screen and LED dim; the red POLICE light stays clearly
  visible. Switch it on the board's Status tab or with `dim auto|day|night`.
- **Longer look at new targets.** When a new MAYBE or POLICE transmitter is
  heard without its network name, the board stays on that channel ~150 ms
  longer (once per stop), so the next beacon shows the name. That name is also
  what lets Fire/EMS be silenced.
- **Tracking.** While a Wi-Fi target waits for its name, or leads an alert,
  its channel (where its signal was strongest) gets a short extra visit
  (~150 ms) after every sweep stop, for up to 10 s per device and only while
  it is still heard (silent for 3 s, the visits stop): more sightings
  for the name, the heartbeat and presence, while the sweep keeps about five
  eighths of the time. A 5 GHz target
  is revisited the same way by the 5 GHz board, at the main board's request.
- **Fleet filter.** Fire, EMS, transit and school-bus routers are recognised by
  their network names and silenced, along with their sibling radios (a router
  that is only next to one by serial number, and gives a name of its own that
  is not a fleet's, is not, and neither are the devices that use it: it may be
  the patrol car bought in the same order; one that hides its name, or is an
  extra network on a derived address, is let go about three minutes after the
  fleet router was last heard, and a device using that extra network stays
  silenced with it for the same three minutes after either was last heard
  there; a router that alerts as POLICE is not taken for a fleet router's
  extra network or serial-number neighbour on such a guess, so a device is
  not silenced just for using it), and so
  are a few local fleets named from the owner's drives (ambulance reports,
  commercial vehicle fleets, and restaurant backup routers next to a place
  police were seen), labelled "Commercial fleet" or "Business router". A
  device joining such a network silences its router too, also one that hides
  its name. A police-specific signature always wins, and so does a police
  agency's name (Sheriff, State Police) in the same network name. The Routers
  tab lists every name the filter silences (**Silenced as fleet**).
- **Fire department laptops.** A device that searches for or joins `HenricoFire`
  is the fire department's: its MAYBE alerts are logged as QUIET and not heard
  ("govt" alone still alerts: the whole county's laptops search for that). If it
  searches for "govt" first, it can beep once. A POLICE signature or a known
  police unit still alerts, and so does a device that also searches for a police
  agency's network (Sheriff, State Police). The review server never makes such a
  laptop a known police unit, and drops one it had made a unit earlier.
- **Mark button.**
  - Tap means "police are there".
  - Hold for about a second means "nothing is there".
  - Each mark saves everything heard in the last 30 s, plus anything that alerted
    in the last 90 s. Nothing is left out: phones, silenced Fire/EMS/school
    devices and quiet routers are all written, and a follow-up tap saves the
    full set again.
  - Three quick taps mute or unmute the alerts.
- **Alert journal.** Every alert is logged automatically when it ends: when, what,
  peak signal, how long, and where.
- **GPS (optional).** Any 9600-baud NMEA module (ATGM336H, NEO-6M/M8N, GT-U7) adds
  the real time, the position and your speed in mph.
  - Positions with poor accuracy (HDOP 8 or more) are ignored.
  - Each device remembers where its signal peaked.
- **Web page.**
  - Joins your home Wi-Fi by itself when you park.
  - Or makes its own hotspot on the road.
  - Status, marks, the alert journal, a repeat-offenders view, devices, a live
    console and firmware upload.
- **Diagnostics.**
  - Reports why the board last restarted, with a crash backtrace.
  - Performance telemetry.
  - Per-signature hit counters.
  - An LED test.

## Hardware

| Part | Notes |
|---|---|
| Seeed XIAO ESP32-S3 | The only main board: built with PSRAM enabled (`PSRAM=opi`). It uses the PSRAM and 8 MB of flash (two 2 MB update slots plus the log). |
| 2.4 GHz antenna, SMA | Through a U.FL → SMA bulkhead pigtail to the XIAO's antenna socket. |
| GPS ceramic antenna, 20 × 6 mm | Optional, comes with the ATGM336H. It sits in the case roof. |
| SSD1306 0.91" OLED, 128×32, I²C | |
| WS2812B LED | A single LED on a small round board. |
| Active buzzer, 12 mm | 3.3–5 V. Set `BUZZER_IS_PASSIVE 1` for a passive one. |
| 6×6 mm push button | Optional: the board's BOOT button also works. |
| ATGM336H GPS | Optional. Any NMEA module at 9600 baud works. |

## Wiring

Pins for the XIAO ESP32-S3.

| Part | Connection | XIAO pin (GPIO) |
|---|---|---|
| Mark button | between pin and GND | D1 (GPIO2) |
| Buzzer + | buzzer − to GND | D2 (GPIO3) |
| WS2812B DIN | LED 5V to 5V, GND to GND | D3 (GPIO4) |
| OLED SDA | OLED VCC to 3V3 | D4 (GPIO5) |
| OLED SCL | | D5 (GPIO6) |
| GPS TX | GPS VCC to 3V3. GPS RX stays unconnected. | D7 (GPIO44) |
| Antenna | U.FL pigtail | antenna socket |

Three-board version (a second XIAO for Bluetooth, an S3, C3 or C6, and a
XIAO ESP32-C5 for 5 GHz, side by side on one perfboard; same pins for the parts above):
[docs/perfboard.md](docs/perfboard.md). Bench tests for the new boards: [bench/](bench/).
A printed circuit board of the same build (rev B, not ordered yet): [pcb/](pcb/).

Notes:
- If the board reports "power dipped (brownout)" after a restart, add a 470 µF
  capacitor across 5V and GND at the XIAO, or use a better cable or charger. (The
  three-board perfboard has it built in: C1.)
- Only press BOOT once the board is powered. Holding it while you plug in starts
  the chip's USB flashing mode instead.

## Building and flashing

You need the ESP32 Arduino core 3.3.x and these libraries:
- Adafruit NeoPixel
- Adafruit GFX Library
- Adafruit SSD1306
- NimBLE-Arduino 2.x (by h2zero)

With [arduino-cli](https://arduino.github.io/arduino-cli/), install the core and
libraries:

```bash
arduino-cli core install esp32:esp32@3.3.13
```
```bash
arduino-cli lib install --no-deps "Adafruit NeoPixel@1.15.5" "Adafruit GFX Library@1.13.0" "Adafruit BusIO@1.17.4" "Adafruit SSD1306@2.5.17" "NimBLE-Arduino@2.6.0"
```
(These are the versions it's tested with; `--no-deps` stops the display
library from pulling in a newer graphics library over the pinned one.)

Then compile and upload (the sketch lives in the `airwatch_v2/` folder):

```bash
arduino-cli compile --fqbn esp32:esp32:XIAO_ESP32S3:PSRAM=opi airwatch_v2
```
```bash
arduino-cli upload -p /dev/ttyACM0 --fqbn esp32:esp32:XIAO_ESP32S3:PSRAM=opi airwatch_v2
```

In the Arduino IDE, choose the "XIAO_ESP32S3" board and set PSRAM to "OPI PSRAM".

**Updating over Wi-Fi.** To make a file for the web page's Firmware tab instead
of flashing over USB:

```bash
arduino-cli compile --fqbn esp32:esp32:XIAO_ESP32S3:PSRAM=opi --output-dir build airwatch_v2
```

Then upload `build/airwatch_v2.ino.bin` on the Firmware tab.

GitHub only checks that the firmware builds (with placeholder settings). It
doesn't publish firmware files, because a real build contains your Wi-Fi and
web passwords from `secrets.h`.

**Storage layout.** `partitions.csv` in the sketch folder is picked up
automatically. It gives two 2 MB firmware slots (for wireless updates) and about
3.9 MB for the logs.
- Flashing a different partition layout wipes the saved logs.
- Keep the same layout from then on.
- Marks, notes and background samples are stored compressed (under a third of
  their size: a three-board press of 62 KB keeps 18 KB, a sample of 56 KB keeps
  16 KB; `airwatch_zlog.h`), so the 3.9 MB holds roughly 12 MB of logs. The
  full record (below) fills most of it: an estimated 2 hours of nonstop dense
  traffic, several times that on quiet roads. It leaves about 1 MB, so some 40
  crowded presses still fit after it has stopped. Each mark's header says what
  it has stored this drive (`seen_kb=`). The console's `l` and the board's
  Marks page show marks as text; the
  receiver unpacks them on upload (it needs to be as new as the board).
- When room runs low, background samples stop first, then the full record, then
  marks, and the alert journal last. From 80% full the screen shows `LOG nn%`:
  get home to upload.

**The full record.** Besides marks and samples (snapshots: the 30 s before a
press, and 30 s every 3 minutes), the board writes one line for every device
it hears, once per stay in range: when the stay began and how long it lasted,
the strongest signal and where you were then, where it began, and everything
that identifies the device (names, network names it searched for or joined,
vendor codes, the Bluetooth advert). A stay ends after 30 s unheard; a long
one also gets a progress line every 5 minutes, so a power cut loses at most
the last minute of finished stays and 5 minutes of open ones. Lines are kept
in PSRAM and stored as one compressed block a minute; on the way into home
Wi-Fi (before the upload) everything still open is written. Not recorded while
parked at home: a drive's record starts once it has been away (GPS outside the
home area, or driving, or the home Wi-Fi unheard for 30 s), and a start that
never leaves (the car started in the driveway, a board on the bench) keeps
nothing, so your neighbours' devices are not uploaded as a drive each time. Needs PSRAM, and a receiver as new as the board (until then it
stays on the board).
- On the review page: each drive shows how many devices it passed, its page
  lists every one of them (with a filter), and the Drives tab can search all
  drives for an address, a maker's first bytes (`00:30:44`) or a name.
- The signature finder counts "everywhere else" in 30-second stretches of the
  full record (leaving out 5 minutes either side of a police press and any
  alert), so a candidate's false-alarm rate comes from whole drives, not one
  sample every 3 minutes. Your "nothing there" presses count on their own, and
  one weighs as much as a police sighting.
- The police sightings are ranked with it: something heard only at that same
  spot on other drives is a house or a parked car, and ranks lower. Something
  heard in other places too moves: it is marked as a lead, never ranked lower
  (a patrol car on your route is also heard often).
- Writes no longer pause the detector: a block goes to flash 4 KB at a time
  with listening, alerts and sound running in between, the mark beep plays
  after the save without cutting off an alert sound, and background samples
  wait while something is alerting (from PR #2).

### secrets.h (optional)

Without `secrets.h` the sketch builds and detects normally, just without the web
page. To enable the web page, copy `airwatch_v2/secrets.example.h` to
`airwatch_v2/secrets.h` and fill it in:

- `HOME_WIFI_SSID`, `HOME_WIFI_PASSWORD`: your home network (2.4 GHz).
- `HOME_WIFI_BSSID` (optional, recommended): your access points' addresses,
  separated by commas for a mesh. This stops a look-alike network with your
  name from being joined.
- `WEB_USER`, `WEB_PASSWORD`: the login for the page at home, also used for
  wireless uploads.
- `ROAD_AP_PASSWORD`: the password for the board's own hotspot (8+ characters).

`secrets.h` is listed in `.gitignore`, so it is never committed.

## Using it

### Sounds

| Sound | Meaning |
|---|---|
| short-short (at power-on) | running |
| short-short-LONG | new **POLICE** target |
| short-short | new **MAYBE** target |
| single tick | new **MINOR** target |
| ticks while in range | POLICE heartbeat: faster = closer (MAYBE: only as a cruiser cluster) |
| one long beep | mark saved: police are there |
| two long beeps | mark saved: nothing is there |
| three falling / rising beeps | muted / sound back on |

### Button

| Action | Result |
|---|---|
| Tap | Mark "police are there". It is saved about 0.4 s after you let go. |
| Hold about 1 s | Mark "nothing is there". |
| 3 quick taps | Mute or unmute alert sounds. Marks still beep. The setting lasts until power is cut. |
| Hold 3 s within 15 s of power-up | Road access: the board starts its own hotspot. |

A second press within 10 s is saved as a follow-up: the full set again, tagged
`followup_of=` in the log. So if you fumble a tap, you can correct it by holding
straight away. Both marks are kept, and the later one counts.

### Screen

- **Idle, top row:** `W` and `B` are the Wi-Fi and Bluetooth devices heard in the
  last 30 s. If either sits at 0, check the antenna. `DROP n` shows briefly if
  frames were lost.
- **Idle, bottom row:** the last alert and how long ago it ended. Otherwise
  `M` is the marks saved this drive and `L` how full the log storage is
  (`LOG nn%` from 80%: upload at home soon).
- **Top-right corner:** a speaker with a cross means muted; a small `G` means a
  GPS fix.
- **During an alert:** POLICE / MAYBE / MINOR with the signal strength in dBm
  (closer to 0 is nearer), then what matched.

### LED

The LED shows the alert colour: red is POLICE, amber is MAYBE, dim blue is MINOR.
It brightens as the signal gets stronger. Type `led` to run a colour test.

## Web page

**At home, with GPS (the normal case).** The board learns where home is the
first time it's parked next to your Wi-Fi (GPS fix, strong signal, the position
steady for 8 s: a fix that jumps is not used) and keeps refining it on later
arrivals: a fifth of the way toward where it is parked, once per power-up, or
half way when the saved spot is more than 250 ft off (a wrong starting point
corrects itself in two power-ups). `HOME_LAT` / `HOME_LON` in `secrets.h` optionally give
it a starting point (learning still runs on top; changing them starts over from
them). The Home Wi-Fi log says "home spot learned" when it has it. After that,
position decides:
- it joins your Wi-Fi only within **250 ft** of home, never from down the road;
- inside that area a weak or dropped connection never counts as leaving: it
  keeps reconnecting;
- it goes back to listening as soon as you're **500 ft** away (or driving), and
  is ready for the next arrival straight away;
- 250–500 ft from the home spot (GPS drift, or parked somewhere other than where
  it learned home) it joins once you've been stopped there 10 s;
- after Exit or the 15-minute idle timeout it stays out until you've left the
  home area. A "drove off" exit that was wrong clears itself once you're
  parked with your Wi-Fi in view, and a crash or power dip while joining just
  retries (20 s, 40 s … up to 5 min) — neither needs a power cycle. If it
  crashed while closing the full record on the way in, those retries leave
  that out, so it still gets home for its uploads and updates.
- The Board tab's **Home Wi-Fi log** shows every decision (joining and why,
  why it isn't joining while your Wi-Fi is in view, leaving and why), with the
  distance from the home spot. It's kept on the board and sent on the next
  arrival, so a sync that didn't happen by itself can be traced. The export
  for Claude includes it.

The rules below apply when there's no GPS fix (a garage, a cold start).

**At home.** When the board has heard your home network for about 3 s, it pauses
Wi-Fi listening (Bluetooth keeps running) and joins it. In the first minute
after power-on it joins on the first beacon it hears at a decent signal (-78
dBm or better): the car can't have driven past the end of the street yet. Once
joined, it uploads the logs first, then fetches the quiet list, then checks for
a firmware update (and only then updates the helper boards). It goes straight to the
strongest access point it just heard, with no scan of every channel (it falls
back to a full scan if that hasn't worked in 6 s). A MAYBE alert, or a quiet
router near where you park, never delays this. A POLICE alert does only while
you're moving, for at most 2 minutes. Open
<http://airwatch.local>, or the address shown on the screen.
- It goes back to listening when any of these happens:
  - about 5 s after you drive out of range (a connection that drops and comes
    back counts as leaving unless it stays up for 10 s). Not while the GPS
    shows you stopped: parked with a weak signal it keeps reconnecting, and
    after a minute backs off and tries again later;
  - straight away if the GPS shows you driving (10 mph or more for 3 s);
  - when joining hasn't worked within 20 s. It tries again while parked: after
    20 s, 40 s, 80 s and so on, up to every 5 minutes;
  - when you press Exit;
  - after 15 minutes with no page requests.
- After that it stays out of home mode until it hasn't heard home for 30 s,
  or the power is cycled. So it won't grab your Wi-Fi again at the end of the
  street. If it left because the signal faded but you pulled in after all, it
  also re-arms once home is strong (-75 dBm or better) for 10 s, once the GPS
  shows you stopped for 20 s with home in view, or (no GPS fix) after hearing
  home for 30 s.
- It starts joining only with a decent signal (-78 dBm or better), once you've
  stopped, or after hearing home for 30 s, so it doesn't grab the Wi-Fi from
  the street and then lose it as you park.
- While the GPS shows you driving, it doesn't enter home mode at all.
- Your phone must be able to reach it: client isolation on an "IoT" network or a
  separate VLAN will block the page.

**On the road.** Hold the button for 3 s within 15 s of power-up. The board starts
the hotspot `airwatch`, using your `ROAD_AP_PASSWORD`.
- Join it from your phone and tap "Sign in to network", or open
  <http://192.168.4.1>.
- If Android hangs, it is using mobile data: tap "Stay connected".

**Tabs.**
- **Status.**
- **Marks:** all marks with filters, the alert journal, and repeat offenders.
- **Devices.**
- **Console:** live output plus commands.
- **Firmware:** upload a `.bin`.

You can add notes to any mark or correct its police/nothing answer. Coordinates
link to a map.

**Wireless upload from a computer:**

```bash
arduino-cli upload -p <board IP> --protocol network --fqbn esp32:esp32:XIAO_ESP32S3:PSRAM=opi airwatch_v2
```

This is the only time the board transmits, and it does so at reduced power. Every
POST request must carry the header `X-AirWatch: 1`, so other websites can't use
your saved login. The page sends it for you.

## Sending logs home

With two extra lines in `secrets.h`, the board sends its mark log and alert
journal to a small receiver on your home network every time it joins your
home Wi-Fi.
- The receiver answers with the size and checksum of what it saved, and the
  board only deletes its copy if both match.
- If the receiver is down or the transfer breaks, the logs stay on the board and
  are sent first on the next arrival.
- The screen shows `UPLOADED`, or `UPLOAD FAIL` with two long beeps. `full
  record kept` under `UPLOADED` means the receiver is too old to take it.
- Nothing new since the last upload (no marks, alerts, samples, full record or
  crash history): nothing is sent and no arrival is reported, e.g. when you
  start the car at home. The home Wi-Fi log goes along with the next upload.
- Logs are sent compressed (about a third of their size) when the receiver
  supports it; it unpacks them and confirms the original size and checksum.
  During the transfer Bluetooth scanning pauses, and with a weak home signal
  the board raises its transmit power a little.
- Joining: the board goes straight to the access point it just heard, and only
  scans every channel if that access point hasn't accepted it within 6 s. Most
  of the remaining join time is usually getting an IP address from the router;
  `HOME_STATIC_IP` in `secrets.h` (with a matching reservation in the router)
  skips that. The Board tab's **Arrivals home** table splits each join into
  "connect" and "address" so you can see which part is slow.
- **You don't have to wait in the driveway.** If you turn the car off
  mid-upload, the logs stay on the board and go first next time. An update cut
  off halfway is discarded and the old firmware keeps running.

**1. Start the receiver** on any always-on machine (Docker host, LXC, NAS, Pi).
GitHub builds it as `ghcr.io/nullexxx/airwatch-receiver:latest`, for both PCs
and Raspberry Pis.
- **Docker Compose:** copy `server/.env.example` to `server/.env` and fill in
  both values (make each with `openssl rand -hex 24`; the token is also
  `UPLOAD_TOKEN` in `secrets.h`), then run
  `docker compose up -d airwatch-receiver` in that folder. The stack won't
  start without them, and the receiver refuses the old example values. (This
  starts the receiver only. The compose file also holds the builder, which
  needs your `secrets.h` next to it first: see
  [Automatic firmware updates](#automatic-firmware-updates). A plain
  `docker compose up -d` before that file is there makes Docker create an
  empty folder called `secrets.h`.)
- **Arcane, Portainer or similar:** create a new stack or project, paste the
  contents of `server/docker-compose.yml`, put `AIRWATCH_TOKEN` and
  `AIRWATCH_UI_PASSWORD` in the stack's environment (.env) and deploy. Put
  your `secrets.h` in the project's folder on the host first, or leave the
  `airwatch-builder` service out of what you paste until you set up
  automatic updates.
- **Only on your network:** to publish the port on the server's LAN address
  only, write it as `"192.168.1.50:8077:8077"` (that machine's address).
- **What the containers may do.** The compose file starts both with
  `no-new-privileges` and with every root capability dropped except the two
  for files (`DAC_OVERRIDE`, `FOWNER`): they can read and write `./data` and
  read your `secrets.h` whoever owns them - root when Docker made the folder,
  you when you made it, a NAS share's user - and nothing else root can do (no
  raw network access, no changing owners or users). The receiver's own system
  is read-only (`read_only: true`, `/tmp` in memory): it writes to `/data`,
  and to `/db` if you moved the database there, and nowhere else. The builder
  is not read-only, because it fetches the source and compiles inside its
  container. Both still run as root inside: Docker makes `./data` as root,
  the two share `data/firmware`, and the builder's toolchain lives in root's
  home. If you copied the compose file before these lines were in it, copy
  the `cap_drop`, `cap_add`, `read_only` and `tmpfs` lines over; your data
  and settings stay as they are. Should something in your setup need more
  (it should not), the container's log says "Permission denied": remove the
  `cap_drop` / `cap_add` lines of that service and open an issue.

Without Docker, it runs on any machine with Python 3, and needs nothing else:

```bash
AIRWATCH_TOKEN=your-token AIRWATCH_DATA=/srv/airwatch python3 server/receiver.py
```

**2. Point the board at it** in `airwatch_v2/secrets.h`, using that machine's
address and the same token, then flash:

```c
#define UPLOAD_URL   "http://192.168.1.50:8077/upload"
#define UPLOAD_TOKEN "your-token"
```

If the console says `could not connect to the receiver`, the board can't reach
that machine. Often the board is on a separate IoT network or VLAN that isn't
allowed to connect into your main network. Allow the board's address to reach
the receiver on TCP port 8077, or run the receiver on the board's network.

The board also sends its record of crashes and power dips (shown on the
Board tab), and fetches the review page's quiet list.

Besides marks and alerts, the board also sends **background samples**: every 3
minutes while driving it silently saves a snapshot like a mark, without sound or
a button press. These are the "normal traffic" the signature finder compares
police sightings against, so it gets sharper with every drive. They're kept
out of your marks lists, cleared by ERASE, and capped at 2 MB between uploads.

**3. Review.** Open `http://<that machine>:8077` (works on a phone too: tables turn into cards, and the search box at the top filters whatever is on screen). Long explanations sit behind a small "What is this?" on each card. The tabs:

| Tab | Shows |
|---|---|
| Home | **Needs you**: new drives and marks since you last looked, stationary routers you could quiet, routers quieting themselves, possible new signatures, and board problems (only when there are some). Then the totals |
| Drives | every drive (when, how long, POLICE / MAYBE alerts, your marks); **delete drive** at the bottom of a drive's page removes a bench test or a false start (type its number to confirm), and **delete this mark** on a mark removes a mistaken press: everything logged for it (marks with their device lines, alerts, samples, notes, home Wi-Fi lines) moves to `deleted/` on the receiver, wherever it was uploaded (a drive that ended without a sync goes up during the next one, in that one's files), nothing is erased (see [Restoring](#restoring-a-deleted-drive)), and it leaves every list, map and analysis; open one for a three-line summary (police-specific equipment, possible / indirect equipment with fixed spots counted apart, agency networks and sites passed), its route on a map with the alerts and marks, and everything that alerted in time order with your marks in between. Each alert answers separate questions: **what** it is (every firmware label is mapped explicitly: body camera, Axon device, in-car video, radar, plate reader, radio, rugged laptop, cellular router, agency network, police-named network, drone ...; "unconfirmed" when the identification itself is a guess), **how strongly it points to an officer** (police equipment ID = the device itself identified; police-type name = only a name matched; maker code only; possible; agency network = a station's or office's Wi-Fi, officers may be around but it is not an officer by itself; indirect = only traffic sent to it; silenced) and from what, **where** it was (a fixed spot seen on other drives, something that moves, travelled with you, you were stopped, or you drove past - which says nothing either way), and **vehicle or not** (worn by an officer - on foot or in a car; usually mounted in a vehicle; in a vehicle or carried; vehicle-associated because it moves; fixed infrastructure; a building's network), plus the other kinds of police gear alerting within a minute and within 1,000 ft (fixed spots, agency or police-named networks and indirect clues are left out of that). AirWatch looks for any sign of police equipment, carried or in a vehicle; a quiet drive is not proof no officer was near: the one-board build hears 2.4 GHz Wi-Fi and Bluetooth (sharing one radio), the three-board build adds full-time Bluetooth and 5 GHz Wi-Fi, and neither hears police radio traffic, cellular, Bluetooth Classic or 6 GHz Wi-Fi (tap an alert for its signal over time, a mark for everything heard). In a mark, each device shows how many police / nothing marks on other drives it (and each network name it used) was heard at, "same spot" when another drive heard it within 1,000 ft of here (a house, a parked car) or "moves" when another drive heard it a mile or more away, and, for a name it searched for, the nearest access point ever heard broadcasting it. "Only what's worth reading" hides home gear, phones / earbuds / speakers on Bluetooth, same-spot devices, anything last heard over 15 s before the press, and what has been with you since the drive began (in range since the board started: your phone, earbuds, the car or anything else riding in it; tagged in the mark, so something you don't recognise can be looked into) (alerts, police-type makers and Windows laptops always stay). The alert journal shows the name a device searched for and the WPS field that matched (newer builds). Hidden extra networks of a router whose named network is in the same mark are folded into it ("hidden network of ..."). An alert that is not POLICE can be quieted from the alert journal ("quiet it here"): silent, still logged, only within 1,000 ft of where it was strongest; one heard near a place you marked police needs a second confirmation. **Map of everything**: marks, alert positions and fixed routers on OpenStreetMap |
| Marks | every mark, newest first; click one to fix a mis-tap (Police / Nothing) or add a note, and to see everything heard, with vendor names, when each device was first and last heard, and how often it turns up elsewhere (click any column to sort) |
| Analysis | **Police sightings**: for each mark where you saw police, what was heard there, ranked: rare elsewhere (at other marks, and on other drives in the full record), strong, heard for a while as you drove (in the vehicle rather than a house you passed), police-type vendor, and not home or store Wi-Fi. **Signature finder**: every logged detail (network names, names devices searched for or joined, vendor, beacon vendor codes, WPS model or a Wi-Fi Direct device name (shown as `P2P:...`; the board matches it against the WPS table too), Bluetooth company / services / name) counted at police sightings versus everywhere else; the top of the list is a candidate signature, with a ready-made line to add. Also a Wi-Fi fingerprint of each device's beacon layout, router settings (the maker with the band, channel width / security from `net=`, and whether the name is hidden: Axon tells agencies to run the in-car camera network at 5 GHz, 20 MHz, WPA2 with a password, so this may tell a police Cradlepoint from a utility truck's) and Bluetooth maker data (the maker code with its first 2 or 4 bytes, any readable text in it with numbers written #, such as a serial-number format, and service data), recorded for discovery only: the board logs the whole advert, so these come from every drive already uploaded. Microsoft Bluetooth beacons are decoded to the kind of Windows device that sent them (laptop, tablet, desktop): laptops and tablets get a blue badge and each mark shows a count. A hint only: the addresses change, so they can't be tied to a Wi-Fi device, and docked or rugged laptops can still say desktop. A mark corrected to **Unsure** (Marks: police / nothing / unsure) stays in the record and on the map but counts as neither police nor nothing anywhere. Several presses within 2 minutes on one drive that say the same thing (or a follow-up press that says the same as the press it follows) count as one sighting everywhere in Analysis. Candidates seen on fewer than 3 drives are flagged "too early"; background samples taken during an alert are left out of the comparison, and so is anything that has been with you since the drive began (it says nothing about the place; the police-sighting rankings leave it out too). Anything that alerted always counts. **How it did** (above the Scorecard): your police sightings with an alert (detected) or without (missed, each with why: the capture was incomplete, a police-type maker was heard but nothing alerted, or nothing police-type was heard), how many "nothing there" presses were made during an alert (usually why you press it, so per-signature false alarms are on the Scorecard), split by what was listening (three boards, or no helper data: a one-board build or older firmware) and by the radio a detection came on, and, from the full record, how long after its first recorded frame a device alerted (not after it came within range, which nothing can measure). With several cars the lists of missed sightings, false alarms and unheard detections keep each car's 40 newest. A miss made 30 s or less after an alert ended counts as **just missed** (heard and alerting, gone by the press). A device the board had matched but not yet announced when you pressed (`shown=no` in the mark: neither shown nor heard) is not an alert anywhere: not a confirmation, a false alarm or a "just missed". A detection where every alerting device's sound was held back (you were stopped where it had beeped already, or the car sounds only some alerts) or made no sound because the board was muted is counted as detected and listed as **not heard**. In a mark, an alert that was on the screen without a sound reads "(shown, no sound)" and counts as an alert; a device the board had matched but not announced yet reads "(not announced yet)" and counts nowhere. The mark log says which with `shown=yes|no` beside `beeped=yes|no`; logs from before `shown=` are read with the alert journal's help. What was heard at a police press is not counted as "everywhere else" on that same drive (a parked cruiser passed again on the way back). Raw counts with the percentages, flagged "small sample" under 30: they are what you happened to mark, not a measured rate. Both the finder and the backtester count **separate places**, not sightings: police often sit at the same spots, and a house's router beside one is heard every time. A place counts only through a device that isn't also heard there (within half a mile) on another drive without police, or at a "nothing there" press (hearing it again later on the same drive says nothing: a parked cruiser passed again on the way back is still the cruiser), and one device on one drive counts once (it came along with you). The finder compares each detail with your drives past the same places as well as with everywhere else. A parked cruiser counts the same as a moving one. The finder's score also weighs how each candidate was heard (q, 0 to 1: signal, and how near the press), multiplying it by 0.5 to 1.5. [docs/candidates.md](docs/candidates.md) lists the candidates being watched and the highway channel-plan numbers. **Backtest a signature** (above the list, or **test** on a row) replays a proposed one - any finder detail, an address prefix, or a name exact / prefix / substring - against everything logged: the police sightings it was heard at (already detected, or new), your "nothing there" presses, background samples, and full-record stays per hour of driving: what its alerts would have been, before it goes on a board. **Scorecard**: every signature that has alerted, one row per signature *and* what it rested on (its address, network name, a name it searched for, WPS, Bluetooth address / service / company, or "echo only" - traffic sent to it, never the device itself): what the evidence points to (police equipment ID; equipment family = a Getac or Toughbook identified, agency unconfirmed; known unit = learned from your presses; a name; possible; indirect), alerts, drives, confirmations vs false alarms (and hit rate; a "nothing there" press is a false alarm only for what was still alerting, not for an alert that had already ended), cluster alerts, and how far you usually drove while hearing it. The quick way to decide which signatures to keep, promote or delete. **Alerted on 2+ drives**: devices that beeped on several drives and what you said each time (again, "nothing there" says nothing about an alert that had already ended); transmitters heard where you saw police in different places. **Alert journal**: every alert with start and end time, plus the ones that keep coming back; click one for its signal over time and where it was first, most strongly and last heard |
| Routers | things that alert at the same spot on different drives (a building, not a vehicle), for you to review. **Quiet** silences one only within 1,000 ft of that spot; the board fetches the list on its next arrival (no rebuild). Another radio of a quieted router shows as quiet too. It needs the same spot on 3 different drives to count as stationary (2 = "watching"). Anything heard at, or within a third of a mile of, a place you marked police can't be quieted: a patrol car parked in the same place every day (a radar spot, a station lot) looks just like a building. **Automatic quiet**: generic routers (Cradlepoint, Sierra AirLink, Peplink, CalAmp, Digi; never police-specific makers or police-type names), and home cable modems known for certain (a Surfboard gateway's factory network name, a consumer modem maker's address, and only ever matched on its "Motorola" WPS field), that only ever alerted MAYBE, at the same spot on 3+ drives over 2+ days, on at least 80% of the drives that passed that spot (for a 5 GHz router: with a working 5 GHz board), and nowhere near a place you marked police (unless heard there on 10+ passes and neither it nor its other radio was ever what alerted at a police press), quiet themselves the same way (1,000 ft, still logged) and drop off by themselves if any of that changes. A router's radios are judged as one thing, because the board silences them together: if either radio was seen moving, is on the keep list, or was heard at a police press anywhere (alerting there: never quieted; merely heard: not until 10+ passes of its spot), neither is quieted. **keep alerting** exempts one (the whole router, whichever radio you press it on), `AIRWATCH_AUTO_QUIET: "0"` on the receiver turns it off. **LE sites**: an agency network that is always in the same place (a State Police office's own Wi-Fi such as "COVA-VASP" / "VSP-RM" / "Virginia_Hotspot", a campus police building, a "govt" building) - alerted only on its network name, never a police device address, WPS or Bluetooth; same spot on 3+ drives over 2+ days; heard on 80% or more of the passes; never seen moving, neither it nor its other radio - is silent at that spot and logged as "LE site". A police mark nearby doesn't stop it (police near a police site is expected), but one that was the only thing alerting when you pressed "police" (a hotspot's two radios are one thing) is never made a site, nor is its other radio (a patrol car's hotspot at its usual spot looks the same as a building's; you can still quiet it by hand); only that radio and its other radios are silenced, so an Axon camera or anything else police-specific there still alerts, and the same name anywhere else alerts. Same switch and **keep alerting** list as automatic quiet. **Known police units**: one exact device that led an encounter where you saw police (a hotspot's two radios under the lead are one device, three routers with neighbouring addresses are not; or alerted at two of them, at one at least still alerting when you pressed: an alert that had ended up to 90 s before is weaker evidence and never enough alone) and has since been heard a mile or more away - so it travels - alerts as POLICE wherever it is heard, even when its signature is only MAYBE; never a device silenced as Fire/EMS or the other radio of one, a fire department laptop (it searched for or joined `HenricoFire` and no police agency's network; that address only), one alerting at as many "nothing there" encounters as police ones (what was alerting when you pressed, not what ended earlier; counted for the router, either radio), or a changing address. Each shows why it counts (alerted at 2+ police sightings, or the only alert under the lead at one - tagged "one sighting", so one mistaken press is easy to spot), the presses behind it and what was leading each, and any "nothing there" sighting it was alerting at; its alerts say **known unit** (learned from your presses), not police equipment ID. **forget** stops one and its other radios, and **allow** undoes that. **Known police spots**: places (within 1,000 ft) where you pressed "police" on 3 or more different days - a regular radar spot, say, where officers often transmit nothing the board can hear; passing one shows **POLICE SPOT** on the screen and flashes the LED yellow three times, with no sound, and while you are there a MAYBE alert gets the POLICE sound (the journal still records what it matched). Unsure marks don't count. Below it, **Moves around**: devices heard at 3+ places at least a third of a mile apart (a vehicle, not a building), flagged when one travelled two-thirds of a mile or more of your route with you; police-type and alerting ones first. Review only |
| Board | firmware build and updates, each extra car's build included (a failed one is named in the summary, also for a new car whose board has not come home yet); arrivals home (how long each sync took); the Home Wi-Fi log; crashes and power dips the board reported; capture health per drive (lost frames, frames too long to read whole, how full the buffers got, devices pushed out, Bluetooth) and which Wi-Fi channels networks say they're on versus where they were caught |
| Export | one text file for the drives you pick, vendor names filled in, to drop into a chat. Home Wi-Fi, arrival and crash lines are those of the drives picked (and of the restarts right after each that are not drives themselves), not of other drives |

#### Restoring a deleted drive

Each delete has its own folder on the receiver, `deleted/<when>-drive<N>/`.
Move the files in its date folders (and `notes/`) back into the same folders
in the data directory and restart the receiver, which reads them in. Their
names are new, so they never replace another drive's file. Leave its
`all-*.log` files: they are extra copies. A damaged compressed upload's
`.log.z` copy moves with its text only when the whole of that text is deleted;
beside a file with other records left it stays in place, and still holds the
deleted ones too. (Folders from before this version
have the original names: if a file of that name is there, rename the one you
move back, keeping the time in front and `_marks`, `_alerts` ... at the end.)

**Times** on the review page, the board's page, the server's own log and the
upload file names are all US Eastern (EST, or EDT in summer), whatever time
zone your phone, computer or server is set to. The log files themselves keep
the board's GPS time in UTC (`...Z`). To use another zone, set `AIRWATCH_TZ`
(e.g. `America/Chicago`) on both containers.

How it works underneath:
- Vendor names come from the IEEE registry and the Bluetooth company list, which
  the receiver downloads into `data/vendors/` and refreshes monthly.
- Everything is indexed in `data/airwatch.db` (SQLite). The raw uploads stay the
  source of truth: delete the database and it is rebuilt from them on the next
  start. A damaged one is rebuilt the same way without being asked, when the
  receiver starts or when an upload runs into the damage (once per run; if the
  new one is damaged too, the log says so and the uploads are still kept).
- The raw files are listed at `/files`. A compressed upload that arrived
  damaged is also kept as it came, as a `.log.z` beside its text.
- A firmware download from the page always needs a credential, also on an
  open page: the image holds your Wi-Fi passwords and the upload token. With a
  page password it is that one; on an open page the browser asks once, and the
  password is the upload token (`AIRWATCH_TOKEN`, any user name).
- The page needs a password: set `AIRWATCH_UI_PASSWORD` in the compose file
  (any user name works). Without one, the page and its data are not served (a
  page says how to set it), since they show where you drive and park; the
  boards' uploads and updates use the token and work either way. On a network
  you trust completely, `AIRWATCH_UI_OPEN: "1"` leaves it open instead.
- An open page answers only when it is asked for under a name that can be
  this machine's: its address (`http://192.168.1.50:8077`), `localhost`, a
  name without a dot (`http://nas:8077`), or one ending in `.local`, `.lan`,
  `.home.arpa` or `.internal`. Anything else is refused with a line saying
  so. Without this, any web site you visit could point a name of its own at
  the receiver's address and read the open page through your browser ("DNS
  rebinding"). If you reach the page under another name (a reverse proxy, your
  own domain), list it: `AIRWATCH_HOSTS: "airwatch.example.org"` (several
  with commas; `.example.org` for every name under it). With a password set
  none of this applies: the other site has no password to send. The boards'
  uploads, updates and quiet list use the token and are not checked.
  **When updating an open install:** if you open the page under a name with a
  dot that is not one of the above (your own domain, a reverse proxy that
  passes its public name on, a VPN's `host.tailnet.example` name), it answers
  "403" until that name is in `AIRWATCH_HOSTS`. The same goes for the MCP
  server below when its `AIRWATCH_URL` uses such a name: its requests are the
  page's.
- The board's own Marks tab links here, since after each upload it only holds
  what's new.

The logs contain GPS positions, including where you park. Keep the receiver
on your home network, and keep `server/data/` out of git (it is already in
`server/.gitignore`).

## Logs

Both logs live in the board's flash and survive power loss. You can read them on
the web page or over serial (`l` and `j`).

**Mark log (`/marks.log`).** Each mark has a header line followed by one line per
device heard. Example (shortened):

```
#MARK drive=29 mark=3 saw=POLICE type=DURING_ALERT uptime=812s heard=143 time=2026-11-21T17:42:10Z lat=… lon=… mph=34 alerting=LOW lead="Cradlepoint GW"
WIFI 00:30:44:6C:23:7D frames=BD ch=6 rssi=-71 secs=12 ago=900ms first=14000ms ssid="IBR900-37c" alerted=LOW
BLE  C8:2B:96:… addr=public rssi=-80 … cid=0B52 adv=0201…
ALERT 00:30:44:6C:23:7D tier=LOW src=WIFI rssi=-73 ch=6 … label="Cradlepoint GW" at=…,… mph=31 why=[PRF_LO|]
#NOTE drive=29 mark=3 saw=POLICE text="cruiser in the median"
```

How to read a mark:

| `saw=` (your button) | `type=` (the detector) | Meaning |
|---|---|---|
| POLICE | DURING_ALERT | hit |
| POLICE | NO_ALERT | **miss** |
| NOTHING | DURING_ALERT | **false alarm** |
| NOTHING | NO_ALERT | nothing there, nothing detected |

**Alert journal (`/alerts.log`).** One line per alert, written when the alert ends.
- It is capped at 256 KB, and the oldest half is dropped when full.
- An alert heard again after its line was written gets the line again when it
  ends again, but not every time: a minute or more after the last one (at once
  if it became POLICE). The receiver keeps the latest line per alert.
- `ongoing=yes` means the alert was still in range when it was written. The power goes off
  with the ignition, so an alert that has not ended gets such a line 3 s after the car stops,
  10 s after it began, and then every 1 to 5 minutes; the line written when it ends replaces
  it on the receiver. If the last line of an alert says `ongoing=yes`, it was still in range
  when the board lost power (or restarted, or its device table was full). The full record
  does the same for every device in range, 5 s after the car stops.
- `ended=fleet` means it was silenced mid-alert as a Fire/EMS router.
- `quiet=` says why an alert was logged as QUIET, never heard: `router` or `site` (on the
  quiet list at that spot), or `fire` (the device searches for a fire department's network).
- `tl=` is its strongest signal in each second of the encounter, up to 3 minutes
  (empty = not heard that second). `from=` and `to=` are where it was first and
  last heard. The review page charts these: a single rise and fall is something
  you drove past, a long flat line is something moving with you.

## Ask Claude about your data (MCP)

`mcp/airwatch_mcp.py` lets Claude read your review server directly - drives,
marks, the alert journal, capture health, channels, the home Wi-Fi log,
routers and LE sites, the scorecard and the signature finder - instead of you
pasting exports and screenshots. It runs on **your** computer, on the same
network as the receiver, and reaches it over your LAN; nothing on the receiver
is opened to the internet. It only reads: correcting marks and quieting stay on
the review page. Standard-library Python 3.8+, nothing to install.

Tools: `overview` (start here), `list_drives`, `get_drive` (with the drive's
own capture health and home Wi-Fi lines, however old the drive), `get_mark` (what's
worth reading by default, or everything), `search_alerts`, `get_device` (one
address across every drive), `scorecard`, `signature_finder`,
`police_sightings`, `routers_and_sites`, `moving_devices`, `board_health`,
`home_wifi_log`, `export_drives`.
A long history is not cut in silence: `get_device` and `search_seen` count every
stay and drive on record, and say so when they list only the newest ones. Newest
means by clock time, also across cars; a drive the board never got the time on
lists just after the drive before it in the same car.

**Claude Desktop** - Settings > Developer > Edit Config, then add (use your
receiver's address and the path where you cloned this repository; on Windows
the command is usually `python`):

```json
{
  "mcpServers": {
    "airwatch": {
      "command": "python3",
      "args": ["/path/to/airwatch/mcp/airwatch_mcp.py"],
      "env": { "AIRWATCH_URL": "http://192.168.1.50:8077", "AIRWATCH_UI_PASSWORD": "the review page password" }
    }
  }
}
```

**Claude Code** (on a computer on your network):

```bash
claude mcp add airwatch -e AIRWATCH_URL=http://192.168.1.50:8077 -e AIRWATCH_UI_PASSWORD=yourpassword -- python3 /path/to/airwatch/mcp/airwatch_mcp.py
```

Settings: `AIRWATCH_UI_PASSWORD`, the review page's password (needed unless the
page is left open with `AIRWATCH_UI_OPEN`);
`AIRWATCH_HIDE_NEAR="lat,lon,feet"` replaces every position within that
distance (default 1,500 ft) with "near-home" before Claude sees it - set it to
your home if you'd rather not share it; `AIRWATCH_MAX_CHARS` caps each answer
(default 60,000 characters). Whatever a tool returns is sent to Claude, just
like an export you paste.

## Serial commands

Use 115200 baud and type the command, then press Enter. The web Console tab
accepts the same commands.

| Command | Does |
|---|---|
| `l` / `j` | print the mark log / the alert journal |
| `ERASE` | erase the marks and the journal (must be in capitals) |
| `r` | restart and crash history |
| `s` / `d` | per-signature hit counters / tracked devices |
| `t` | toggle performance telemetry (includes GPS) |
| `0` `1` `2` `3` | channel dwell: 150 (experimental) / 250 / 500 / 1000 ms |
| `m` | mute / unmute |
| `led` | LED colour test |
| `dim auto` / `dim day` / `dim night` | screen and LED brightness: dim after sunset, always bright, or always dim |
| `ble coded on` / `ble coded off` | this board's own scan: also listen for BLE 5 long-range (Coded PHY) adverts. Off by default: listening to both radio modes takes time from regular Bluetooth and Wi-Fi. The Board tab's Capture health shows how many were heard |
| `drive` / `drive <number>` | show this drive's number, or set it (this drive becomes that number, the next one is one more). Normally not needed: on each arrival home the board asks the receiver for its last drive number and, if it is behind (a new board, or its storage was erased), carries on after it, so old and new drives are never mixed up. What the board wrote under the old number before that arrival is renumbered by the receiver as it is uploaded, so a new board's first drive need not start at home |
| `home forget` | drop the learned home spot; the board learns it again where it is next parked beside your Wi-Fi. For a home that moved or a spot learned in the wrong place: more than 500 ft from the stored spot the board does not join your Wi-Fi, and beyond 1,000 ft it moves the spot by itself only after 5 minutes parked there with power on, which a car that cuts power at ignition-off never gets: there this command is the only way. The board says "parked ... m from the stored home spot" on its console (USB, or the page's console in road access); as it has not joined, the Home Wi-Fi log on the receiver shows that line only after the next join |
| `bt coded on` / `bt coded off` | the Bluetooth board's long range (three-board build). **Off** by default: no known signature uses it, and with it on regular and long range get 50 of every 100 ms each, halving the time for regular Bluetooth. `link` shows whether it is running |
| `w` / `a` / `x` | home web mode / road access / leave web mode. While one is up the screen shows HOME WEB or ROAD WEB, with a GPS pin at the top right: filled with a fix, hollow while it searches, none without a GPS module |
| `h` | help |

## The case

`case/airwatch_case.scad` (v4.3) is an OpenSCAD design for FDM printing. It has
two parts, both PA6-CF at 0.16 mm layers, with no supports. Outside it measures
70 × 50 × 41 mm.

- **shell:** prints front-face down.
- **lid:** prints flat, outside face down. Its screw counterbores have bridging
  layers sized for 0.16 mm (`layer_h`).

The front faces the driver; the antenna and button are on top and the USB-C is on
one side. It sticks to the dash with adhesive on the bottom. `usb_right` swaps
which side the XIAO (and its USB-C opening) and the GPS go on.

What goes where:

| Part | Mounting |
|---|---|
| XIAO ESP32-S3 | Upside down on the floor, its shield stuck down with VHB tape and its headers pointing up. It sits in a 22 × 19.25 mm pocket with 9.25 mm walls. The wall is fully cut out at the front corner for the U.FL pigtail, then ramps up at 45°. The USB-C opening is a U-slot through the side wall. |
| ATGM336H GPS | On the floor with its RF shield down on VHB, in a 14 × 18.75 mm walled pocket. It has the same U.FL cutout. |
| GPS ceramic antenna (20 × 6 × 6.1 mm) | In an open pocket in the roof, standing 0.5 mm proud, held by small friction nubs. The coax goes through a notch and a pass-through in the pocket's floor. |
| 0.91" OLED | A three-sided frame behind the window, held with VHB. The header end butts against a stop and the ribbon end is open. |
| Buzzer, WS2812B | Glue-in rings behind the front holes. The LED ring is slotted for its wires. |
| 6×6 button | Glued on top near the back edge, its legs through two holes, soldered from inside. |
| SMA bulkhead | A hole in the top. |
| Lid | Three M3 screws into heat-set inserts (Ruthex RX-M3x5.7, 4.0 mm holes). |

Ready-to-print STLs of v4.3 are in `case/`: `airwatch_shell.stl` and
`airwatch_lid.stl`, already turned the way they print.

To export them yourself after changing the design, pick a part with `part` in the
file, or from a terminal:

```bash
openscad -o shell.stl -D 'part="shell"' case/airwatch_case.scad
```
```bash
openscad -o lid.stl -D 'part="lid"' case/airwatch_case.scad
```

`part="assembly"` previews the case with stand-in parts.

### Three-board case (draft)

`case/airwatch3_case.scad` is the case for the three-board build in
[docs/perfboard.md](docs/perfboard.md): one 7 × 9 cm perfboard, used whole, with the
Bluetooth S3, the main S3 and the 5 GHz C5. Same printing as v4.3 (PA6-CF, 0.16 mm, no
supports; shell front-face down, lid outside down). Outside it measures about
95 × 78 × 44 mm with either screen (`oled_096 = false` for the 0.91"; the 20 mm RP-SMA bulkheads set the height). Ready-made STLs: `case/airwatch3_shell.stl`, `case/airwatch3_lid.stl`.

- **Perfboard:** slides in from the back like a drawer, in a slot sized 90.25 × 70.25 × 1.6 mm
  (the board is 90.1 × 70.1 × 1.35, so it slides without forcing), on ledges along both side walls
  (8 mm underneath for the wiring and the two bottom lid-screw bosses), held down by side lips. The lid closes behind it, with one M3 screw in each corner.
- **USB-C:** the XIAOs' first pins sit in the board's first row, so their ports are at the
  back edge. The lid has three openings, labelled BT / POWER / 5G: the car cable goes in
  POWER (the main board) only; the other two are for flashing, with the car cable unplugged.
- **Front (driver side):** a 0.96" 128 × 64 SSD1306 screen held by 4 × M2 × 4 mm
  self-tapping screws from behind, into posts on the inside of the front wall (blind
  holes, so nothing shows on the front; M2 × 4 at most: longer ones dimple the front). A
  shallow recess behind its pins leaves room for their tips. It goes in upside down, pins at the bottom, so
  its wires run back over the board instead of into the roof; the firmware turns the
  picture round (`OLED_TALL`, below). LED ring on the left, buzzer ring on the right.
- **Roof:** the v4.3 GPS ceramic antenna pocket, at the back (between the middle antenna
  and the lid, right above the GPS module), the button seat at the front left
  (`button2 = true` adds a second seat in the mirror spot), and three RP-SMA bulkhead
  holes spread across the width, labelled BT / 5G / MAIN in front of each (debossed, read from
  the front). The two 2.4 GHz radios (Bluetooth left, main right) go on the outer two, as far
  apart as the roof allows; the C5's dual-band antenna in the middle.
- **GPS module:** plugs into its own 5-pin female header (G1) on the perfboard, upside
  down with its shield up, under the middle antenna, so it slides in with the board.
- **Lid:** 4 mm thick, 4 × M3 × 8 socket-head screws into heat-set inserts (Ruthex M3 × 5.7), one in
  each corner (the bottom two bosses sit under the board). M3 × 10 is too long: it bottoms out.
- **Vents:** two rows of three slots on each side, both above the board: in just over the board's
  lips (13-16 mm up), out under the roof (33-35 mm up), so air rises past the three XIAOs. Not
  under the board: it fills the case's width, so that space is all but closed off from the boards
  on top (and only wires are down there). `vents = false` closes them.
- **Lid inserts:** the holes are cut after everything else, so nothing fills them (the board's
  ledges used to reach 0.75 mm into the bottom two).
- **GPS antenna pocket:** 0.2 mm of room each side of the 6 mm antenna, with 0.3 mm crush ribs
  that hold it.

**Firmware for the 0.96" screen:** add `#define OLED_TALL 1` to `secrets.h` (with the
builder, on the server's copy too). The firmware then draws a 128 × 64 layout and turns
the picture round for the upside-down mount (`#define OLED_FLIP 0` if yours is the right
way up). Idle: the Wi-Fi / Bluetooth counts and the status line as before, plus a GPS row
(satellites, speed) and a marks / log / channel row. Alert: POLICE / MAYBE / MINOR in
large letters, the signal strength, the label, and Wi-Fi channel or Bluetooth with the
count. Without it, the 0.91" screen shows exactly what it does now.

The perfboard is modelled as measured: 90.1 x 70.1 x 1.35 mm with 31 x 26 holes, used as
`docs/perfboard.md` shows (columns 1 and 31 and rows 1 and 26 empty). The parts are
measured too, all from the perfboard's underside: a XIAO in its header reaches 15.75 mm
(shield) and 16.85 mm (USB-C), a screw terminal 11.25 mm; the RP-SMA bulkheads hang at most
20 mm below the roof, the buzzer is 12 × 9 mm and the 0.96" screen 27.62 × 27.15 mm
(holes 23.5 mm apart). Different parts: change them at the top of the file.

### Three-board firmware

Three boards, one job each, managed as one device:

| Board | Folder | Listens to | Also does |
|---|---|---|---|
| Main (XIAO ESP32-S3, PSRAM) | `airwatch_v2/` | 2.4 GHz Wi-Fi, full time | GPS, screen, button, alerts, logs, home sync, updates for all three |
| Bluetooth (XIAO ESP32-S3, C3 or C6) | `airwatch_bt/` | Bluetooth LE, full time, passive | sends every advert to the main board |
| 5 GHz (XIAO ESP32-C5) | `airwatch_c5/` | 5 GHz Wi-Fi (36-48, 149-165 at 120 ms a stop, one radar channel after each round at any speed; revisits a target's channel when the main board asks) | sends what it hears to the main board |

- **The helpers only listen and forward.** The main board runs what they send
  through the same matching as its own radio: the signatures, the Fire/EMS
  filter, quiet routers, alerts, the journal and the logs. A 5 GHz alert
  shows `5 GHz ch 149`; logs keep the channel.
- **The main board's own Bluetooth goes off** while the Bluetooth board is
  sending and says it is listening, so its Wi-Fi gets the radio all the time
  (before, Bluetooth took 30 of every 120 ms). If the Bluetooth board stops
  (unplugged, crashed) or reports that its scan is not running, the main board
  scans Bluetooth itself again within 3 s.
- **The Bluetooth board hears every kind of Bluetooth LE advert**: regular,
  BLE 5 extended (their follow-up packets, which can use the fast 2 Mbps mode,
  are followed automatically) and, with `bt coded on` on the main board, long
  range (Coded PHY), which is off by default. With long range on,
  the two radio modes get 50 of every 100 ms each; if the radio refuses that,
  it falls back to regular only, full time, and `link` says so. Every mark
  records `bt_long_range=on/off` (running, not just asked for). Not heard:
  scan responses (they need a request sent, and AirWatch never transmits) and
  Bluetooth Classic (none of these chips has a Classic radio).
- **Repeats are left out at the source.** The same device saying the same
  thing within 250 ms (Bluetooth) or within 0.2-1 s (5 GHz, by frame type) is
  sent once.
- **Radar channels at speed.** The main board tells the 5 GHz board when the
  car is driving fast (from 45 mph, until below 38, by GPS), and
  `DFS_EVERY_FAST` in `airwatch_c5/airwatch_c5.ino` can then give the radar
  channels less time. It is 1 (a radar channel after every round, as when
  slow): the radar channels stay watched at any speed. 5 would trade them for
  the others in the model (`tools/sched_sim.py`): a router on channel 36 in
  range for 2 s heard 89 % of the time instead of 86 %, one on a radar channel
  in range for 10 s 8 % instead of 39 %.
- **The link:** 2 Mbaud serial, every frame checked (CRC), damaged ones
  skipped. Without the helpers the main board works as before.
- **On the main board:** `link` on the USB console lists both helpers (build,
  traffic, losses, setup, and this drive's totals). The 0.96" screen shows
  `BT` / `5G` while they send. Every mark records `bt_board=` / `c5_board=`
  (their build, or `off`).
- **Coverage is recorded per drive.** Every mark and background sample
  carries each helper's figures for the drive so far (`bt_heard= bt_sent=
  bt_lost= bt_cut= bt_down_s= bt_gone= bt_bad= bt_setup=`, and `c5_...`): the
  main board adds up the helpers' own counters across their restarts, and
  counts time gone or not listening once a helper had been heard. The Board
  tab's Capture health shows them, and a drive whose coverage was not full
  (gone or not listening 10 s or more, 0.5 % or more lost on the way, a setup
  step that failed, a 5 GHz channel the radio would not tune to while cycling
  (`c5_chfail=` / `c5_chfail_ch=`), a helper that was there on the drives
  before and never connected, or the main board's own Wi-Fi listening going
  silent and not fully restarting: `wifi_rearms= wifi_rearm_fail=
  wifi_rearm_step=`) is marked **incomplete** there, on the drive's page and
  under Needs you. Items checked only in part (long adverts or frames, below)
  are listed separately as **partial**: they were checked, just not all of
  them, so they are not a gap in coverage.
- **Setup is checked step by step.** The 5 GHz board checks the country,
  band, frame filter, frame callback, listening mode and first channel, and
  reports the first one that failed; it counts as listening only when the
  whole capture path is up. The Bluetooth board reports a scan that would not
  start.
- **Oversized adverts are counted, not yet carried.** The link carries 255
  bytes of a Bluetooth advert (BLE 5 allows up to 1650; matching reads the 255
  it gets). `bt_cut=` counts the longer ones, so real drives show whether
  they happen before the link changes for them.

**Which XIAO for the Bluetooth board.** Any of the S3, C3 or C6, in the same
spot with the same four wires (5V, GND, D6, D7). Its job is one radio and a
serial link, so the S3's second core, PSRAM and 8 MB are unused there:

| | S3 | C3 | C6 |
|---|---|---|---|
| Bluetooth | BLE 5 (long range too) | BLE 5, the same radio controller and settings as the S3 | BLE 5, a newer controller |
| Processor | 2 cores, 240 MHz | 1 core, 160 MHz | 1 core, 160 MHz |
| Antenna | U.FL only | U.FL only | built-in **and** U.FL: the firmware switches to U.FL (the case's pigtail); `BT_ONBOARD_ANTENNA` keeps the built-in one |
| Firmware | 543 KB | 583 KB | 695 KB (each slot holds 1.25 MB on the C3 / C6) |

The C3 is the closest match to the S3 (same Bluetooth controller, same
settings), so it should hear the same. One core is plenty: each advert is a
few dozen bytes copied into a queue. None of these three has been tested on
the bench yet: do the bench test below on whichever you use.
The board tells the main board its chip and the builder builds for it, so you
can swap one for another: flash the new one by USB first.

**First install, by USB, once per helper** (after that they update over the
wires). Same toolchain as the main firmware; BLE 5 is switched on by the
folder's `build_opt.h`, nothing to add. Use `XIAO_ESP32S3`, `XIAO_ESP32C3` or
`XIAO_ESP32C6`:

```bash
arduino-cli compile --fqbn esp32:esp32:XIAO_ESP32C3 --upload -p PORT airwatch_bt
```

```bash
arduino-cli compile --fqbn esp32:esp32:XIAO_ESP32C5 --upload -p PORT airwatch_c5
```

Before plugging it into the perfboard, open its USB console
(`arduino-cli monitor -p PORT -c baudrate=115200`): every 10 s it prints what
it hears (`adverts/s` or `frames/s`, and for 5 GHz the frames per channel).
That is the bench test. What to look for beyond that is in
[bench/README.md](bench/README.md). `main board: not heard` is expected until it is on
the perfboard.

**Updates for the helpers** come with the automatic updates (below). The
builder also builds `airwatch_bt/` and `airwatch_c5/` (`bt.bin`, `c5.bin`).
The Bluetooth board's build is for the chip the main board last reported
(the review page's Board tab shows it); `AIRWATCH_BT_CHIP` in the builder's
settings fixes it instead. A build for another chip is never sent, and each
chip's build has its own files (`bt.bin` for the S3, `bt-c3.bin`, `bt-c6.bin`),
so two cars with different Bluetooth boards do not replace each other's.
Every chip's build that is on offer is rebuilt with each firmware change, not
only the last reported one's, so a board of an earlier chip fitted again is
never handed an old build (if that chip's build fails, none is offered until
such a board reports).
At home, after its own update check, the main board asks the receiver for
each helper's newest build, downloads it into its PSRAM, checks the MD5 and
sends it over the wires in 1 KB pieces, each one confirmed. The helper checks
the MD5 again before switching to it. It keeps the new build only once it has
run a minute without crashing **and** heard the main board. Three crashes,
or 3 minutes without hearing the main board, put the previous build back
(still in the other slot), so an update can't leave a helper reachable only
by USB. The main board counts a helper's build as installed only once the
helper has been seen running it for a little over 3 minutes (`UPDATE SENT`
on the screen, then `UPDATED`). If the helper is back on another build
before that, the build failed: it is skipped until a newer one (`UPDATE FAIL`),
and the receiver is told, so it is not sent again on every arrival. The
screen shows `UPDATING BT board` / `5G board` while a build goes over.

## Tuning the signatures

The signature tables are in two headers, so the same code can be tested on a
PC: the network-name ones (`ssidTargets`, the fleet rules) in
`airwatch_v2/airwatch_match.h`, the address, WPS and Bluetooth ones in
`airwatch_v2/airwatch_sigs.h`:

| Table | Matches |
|---|---|
| `prefixTargets` | MAC address prefixes (vendor OUIs) |
| `ssidTargets` | network names |
| `wpsTargets` | WPS device name, manufacturer and model |
| `bleCompanyTargets`, `bleServiceTargets`, `bleNameTargets` | Bluetooth |
| `ignoredSsidTargets` | Fire, EMS, transit and school fleets (silenced), and named local ambulance, commercial-fleet and business-router networks, each with its label. A police name in the same network name wins: HIGH ones (POLICE, PATROL, `PD-` ...) and the agency names in `fleetProofSsidPatterns` (Sheriff, State Police), so "Sheriff School Unit" alerts. Makers' names (Cradlepoint, FirstNet) are still cancelled by a fleet word |
| `quietSsidTargets` | factory-named branch or kiosk routers: silent, but saved in marks and the journal |
| `QUIET_ROUTERS` (in `secrets.h`) | routers you reviewed, each as `MAC@lat,lon;`, in addition to the review page's Quiet list (`data/quiet_routers.txt`, fetched by the board on arrival; 128 in total). Silent (still logged) only within 1,000 ft of that spot with a GPS fix, so one that is really in a vehicle still alerts anywhere else. Kept in `secrets.h` because the spots show where you drive |

**Testing a fleet or name rule change:** `tools/fleet_cases.txt` lists network
names with what the rules do now and what they should do; `tools/fleet_test.cpp`
runs the board's own code on them (GitHub runs it on every change) and lists
every name where the two differ. `server/fleet.py` is the server's copy of the
same tables (the server tests compare it with the header), behind the Routers
tab's **Silenced as fleet** list: every network name in your logs the rules
catch, which word caught it, whether an alert was actually held back, and
names where the word only runs on into a longer one ("TRANSITION").

**Testing an address, WPS or Bluetooth-name change:** `tools/sig_cases.txt`
lists addresses, WPS fields, Bluetooth names and sibling pairs with what they
should match; `tools/sig_test.cpp` runs the board's own matchers on them, checks
every prefix in the table finds itself, and measures how often a random private
address is taken for a router's extra network (it fails above 1 in 20,000).

**Changing the channel plan, dwell or Bluetooth window:** `tools/sched_sim.py`
reads them from the firmware and simulates a device in range for 2, 5 and 10 s
on each channel (and Bluetooth advertisers), and a second device on another
channel while a lead's channel is being revisited, and fails when any case gets
clearly worse than `tools/sched_baseline.json`. If the trade-off is intended,
run `python3 tools/sched_sim.py --update` and commit the new baseline with
the change. It is a model (its assumptions are at the top of the file), so it
compares plans; it does not predict real detection rates.

Some signatures are built into the code rather than a table:
- the Axon body-camera tag (`AXON_BWC_TAG`);
- drone Remote ID (`BLE_REMOTE_ID_SERVICE`, `WIFI_REMOTE_ID_OUI`).

Bluetooth service IDs are matched in their short (16-bit) form and in their long
32- and 128-bit forms. A table entry can be `CAT_HIGH_CONF` (POLICE),
`CAT_LOW_CONF` (MAYBE) or `CAT_MINOR` (one tick only). Every MAC prefix in the
table has been checked against the
[IEEE registry](https://standards-oui.ieee.org/oui/oui.csv). The two marked
`Axon?` are unconfirmed and kept at MAYBE so the logs can show whether they
earn it.

Several signatures came from other open projects:
- [SquachWatch-CYD](https://github.com/skizzophrenic/SquachWatch-CYD): the Axon
  `BWCDEVICE` tag.
- [OUI-SPY](https://github.com/colonelpanichacks/oui-spy-unified-blue): Axon's
  Bluetooth IDs and the Remote ID formats.

Each mark line carries what you need to write a new signature: the full network
name, the WPS strings, the vendor codes in the beacon (`vie=`), who the device was
talking to (`peer=`) and the raw Bluetooth advert (`adv=`). Review your misses
(`saw=POLICE type=NO_ALERT`) and false alarms (`saw=NOTHING type=DURING_ALERT`) to
decide what to add or demote.

The sketch also checks the tables at boot and stops with a message if one is
malformed.

## BLE 5

Every build includes BLE 5, from the Arduino IDE too: `build_opt.h` in the
sketch folder switches it on for every file of the build, the NimBLE library
included, and a build without it stops with an error (it would miss BLE 5
adverts). The board hears **extended adverts** (longer, newer-style Bluetooth messages) on the
regular radio mode, at the same listening time as before. **Long range** (Coded
PHY) is a switch, `ble coded on`, because listening to both modes splits the
time between them (and on a single board, takes time from Wi-Fi). The
Bluetooth board of the three-board build listens to regular Bluetooth full time
by default; `bt coded on` adds long range there too. Every mark records whether Bluetooth was running and how many
BLE 5 adverts were heard; the Board tab's Capture health shows it (a red **OFF**
means Bluetooth failed to start).

## Automatic firmware updates

Add the `airwatch-builder` service (it is already in
`server/docker-compose.yml`) and the board keeps itself up to date:

1. Every 30 minutes the builder checks this GitHub repository. When the
   firmware (`airwatch_v2/`) has changed, it builds it on your server. Changes
   to your `secrets.h` are picked up within a minute. The three-board build's
   helpers (`airwatch_bt/`, `airwatch_c5/`) are built the same way, each on
   its own; the main board passes them on (Three-board firmware, above).
2. It keeps only the newest build, in `data/firmware/`.
3. Each time the board gets home, after the upload it asks the receiver for
   the newest build. If it differs from its own, it downloads it, checks the
   MD5, installs it into the spare firmware slot and reboots (`UPDATING`,
   then `UPDATED` on the screen). Any failure keeps the old firmware running.
   The receiver also signs each build (HMAC-SHA256), and the board installs
   nothing whose signature is wrong. The signature says what the build is for
   (which board, chip and car) and which request it answers, so a build
   recorded once cannot be handed to the board again later, or to another
   board. By default the signature's key is the
   upload token, which only catches a wrong or damaged file. For more, set
   `UPDATE_KEY` in `secrets.h` and the same value as `AIRWATCH_UPDATE_KEY` in
   the receiver's `.env` (receiver first): that key is never sent anywhere,
   and the board then takes no update without it. (To change the key later,
   install the build with the new key once through the board's web page.)
   The download may take as long as it needs (a weak link in the driveway, a
   large build): the receiver gives up only on a board that has taken nothing
   for 30 s, and then its log says how far the image got
   (`update: sending ... was cut off after N of M bytes`).
4. **If a new build crashes,** it goes back by itself. For its first 5 minutes
   a new build is on probation. If it crashes 3 times in that time, the board
   switches back to the previous firmware, which is still in the other slot.
   It never installs that build again; the next commit gets a new name. The
   review page Board tab says when this happened. Brownouts (the car supply
   dipping) don't count as crashes. A freeze does: if the main loop stops for
   60 s while listening (5 min in home mode), the board restarts itself.
5. **If a new build can't reach home,** it goes back too. A build that runs
   fine but can no longer join home Wi-Fi or reach the receiver would
   otherwise stay until a USB flash. So a new build is kept only once the
   receiver has answered it (an update check or an upload). If it starts 3
   separate arrivals home (retries within one count once), or 30 starts,
   without getting through, the board goes back to the previous build. When
   the previous build then gets through on its first arrival, that's a strike
   against the new one: after one strike it is offered again (an outage that
   ended just then looks the same); after two it is skipped until a newer
   build. If the previous build can't get through either, the network was the
   problem and nothing counts against the new build. The Board tab says why a
   build was skipped ("crashed" or "never reached home").
   (One case differs: if the power went while a build on probation was
   installing the next one, the other slot holds that next build, which has
   never run. Going back then starts it on probation like any update, with
   the build that leaves as its way back.)

The build name is the commit of the last firmware change plus 4 characters
from `secrets.h`, e.g. `2ae04f6.9c1d`. The Status tab on the board, the boot
log and the review page Board tab all show it. A commit that only changes the
server doesn't cause an update.

**Set up once:**
- Put your `secrets.h` (the same file you flash with, including `UPLOAD_URL`
  and `UPLOAD_TOKEN`) next to the compose file, *before* starting the stack.
  Otherwise Docker creates an empty folder called `secrets.h`. In Arcane, put
  it in the project's folder on the host. If that folder is already there
  (the review page Board tab then says `secrets.h ... is a folder`): it
  belongs to root, so remove it with `sudo rm -r server/secrets.h`, put your
  file in its place and run
  `docker compose up -d --force-recreate airwatch-builder`. A restart alone
  keeps the old folder mounted.
- Redeploy the stack. The first build takes a few minutes; the review page
  Board tab shows `Builder: built`.
- Install that first build by hand, because the firmware on the board now
  doesn't know how to update itself yet. Download it from the Board tab
  (`download` link) and upload it on the board's web page, Firmware tab. Or
  flash by USB as usual.

Your passwords are compiled into the firmware, so the builds stay on your
server. The builder image on GitHub contains only the public ESP32 toolchain.
Your `secrets.h` is mounted read-only, and the copy used for a build is
deleted afterwards. To test your own builds without them being replaced,
add `#define AUTO_UPDATE 0` to `secrets.h`.

## Several cars

One receiver and one builder can serve boards in several cars, all on the
same review page. Each car numbers its own drives; the review page shows them
as "Accord 5", "Element 272", and every analysis (signature finder, known
police units, quiet lists, the full record) learns from all of them together.

- **The first car** is `secrets.h` on its own (it keeps every drive from
  before). Name it and its owner on the review page: Board tab, Cars.
- **Each extra car** gets a file in a `cars/` folder next to `secrets.h`
  (mounted into the builder: `./cars:/secrets/cars:ro`, already in
  `server/docker-compose.yml`). The file name is the car's name, lower case
  (`cars/accord.h`), and it holds only what differs, as `#define` lines; the
  rest comes from `secrets.h`. Comments work as usual, but don't use `#if` or
  `#ifdef` in a car's file: the builder does not follow them, and applies the
  `#define` lines inside them all the same. A one-board car with the 0.91" screen:

  ```c
  // cars/accord.h: the one-board build (no helper boards), 0.91" screen
  #define OLED_TALL      0
  #define OLED_FLIP      0
  #define ENABLE_LINK    0
  #define HOME_STATIC_IP "192.168.1.51"    // its own fixed address (allow it in your firewall)
  #define ALERT_SOUND    2   // optional: sound only known police units (1 = POLICE alerts, 0 = all)
  ```

  `ALERT_SOUND` changes only what is heard: the screen, the LED and every log
  are the same, and the journal marks such alerts `sound=off`. A known police
  unit is an exact device already confirmed by a police press (Routers and
  sites on the review page); the receiver sends the list to every board at
  home. Press and mode beeps still sound, and so do the start-up tick
  (one: power-on; two, half a second apart: the board crashed or lost power by
  itself; none when it restarts itself after you drive away from home).

- The builder makes `current-<car>.bin` from each file (with `CAR_NAME` set to
  the file's name), within a minute of a change. Flash a new car's board by
  USB once with its own build (the review page's Board tab links each car's
  build for download: in the Cars card, or under "New cars" until its board
  has uploaded for the first time); after that it updates itself at home like
  the first car, and the receiver hands each board only its own car's build.
  If a car's build fails (a typo in its file), the Board tab's summary says
  so with the compiler's message, and its board keeps the previous build.
- On the receiver each car's drives get their own range of numbers (the
  second car's from 1,000,001), so two cars driving at once never mix. Names
  and owners can change any time; a car's range never does.
- A board must never upload before it has its own car's firmware: an old
  build with your `secrets.h` would file its drives under the first car.

## Repository layout

```
airwatch_v2/
  airwatch_v2.ino       the firmware (web page embedded)
  partitions.csv        storage layout (2 × 2 MB app + ~3.9 MB logs)
  secrets.example.h     copy to secrets.h for the web page
  airwatch_link.h       the link to the helper boards (same file in all three folders)
  airwatch_sigs.h       address, WPS and Bluetooth signatures (tested on a PC)
airwatch_bt/            three-board build: the Bluetooth board's firmware (+ airwatch_helper.h)
airwatch_c5/            three-board build: the 5 GHz board's firmware (+ airwatch_helper.h)
case/
  airwatch_case.scad    3D-printable case (OpenSCAD, v4.3)
  airwatch_shell.stl    ready to print: shell (front face down)
  airwatch_lid.stl      ready to print: lid (outside face down)
  airwatch3_case.scad   3D-printable case for the three-board perfboard build (draft)
  airwatch3_shell.stl   ready to print: its shell (front face down)
  airwatch3_lid.stl     ready to print: its lid (outside face down)
docs/images/            photos of the finished build
server/                 log receiver + review page (Docker or plain Python, SQLite index)
mcp/airwatch_mcp.py     MCP server: lets Claude read the review server over your LAN
server/builder/         firmware builder for automatic updates (Docker)
```

## License

GPL-3.0. See [LICENSE](LICENSE).
