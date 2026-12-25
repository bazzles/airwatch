// Copy this file to "secrets.h" (same folder as airwatch_v2.ino) and fill it
// in. secrets.h is only on your computer: when you share airwatch_v2.ino,
// your Wi-Fi password does not go with it. Without secrets.h the sketch still
// builds; the web page (home and road) is simply left out. With only the
// WEB_ lines filled in, road access works and home mode is left out.

// Your home network, exactly as it appears (upper / lower case matters).
#define HOME_WIFI_SSID      "MyHomeWiFi"
#define HOME_WIFI_PASSWORD  "my wifi password"

// Optional but recommended: your router's 2.4 GHz address (BSSID). With it,
// someone copying your network name elsewhere cannot make the board try to
// log in to their fake network. Find it in the mark log: the WIFI line with
// your network name, e.g. "WIFI AC:91:9B:12:34:56 ... ssid="MyHomeWiFi"".
// Delete the line to accept any router with that name. A mesh (UniFi etc.)
// has one address per access point: list them all, separated by commas.
// The board joins whichever is strongest.
#define HOME_WIFI_BSSID     "AC:91:9B:12:34:56, AC:91:9B:12:34:57"

// Login for the web page (http://airwatch.local or the IP on the screen),
// also used for wireless firmware updates from arduino-cli.
#define WEB_USER            "admin"
#define WEB_PASSWORD        "change me please"

// Road access (hold the mark button 3 s within 15 s of power-up): the board
// makes its own Wi-Fi network. WPA2 needs a password of 8+ characters; if
// this line is deleted, WEB_PASSWORD is used (so make that 8+ characters).
#define ROAD_AP_PASSWORD    "road password"
// #define ROAD_AP_SSID     "airwatch"     // network name, if you want another

// Optional: send the logs home on arrival. Each time the board joins your
// home Wi-Fi it sends the mark log and alert journal to the receiver in the
// repo's server/ folder, and clears them once the receiver confirms an exact
// copy. Use the address of the machine running the receiver, and the same
// token as its AIRWATCH_TOKEN. Delete these lines to turn it off.
// #define UPLOAD_URL       "http://192.168.1.50:8077/upload"
// #define UPLOAD_TOKEN     "a long random string"
// Optional, for the automatic updates: a key of their own. The receiver signs
// every build it hands out; with this line (and the same value as
// AIRWATCH_UPDATE_KEY in the receiver's .env) the board installs nothing that
// is not signed with it. Unlike the token it is never sent anywhere, so it
// also keeps out someone on your network who answers in the receiver's place.
// Set it on the receiver first, then here. Make it with: openssl rand -hex 24
// (Changing it later: the board refuses builds signed with a key it does not
// have, so install the build with the new key once through the board's web page.)
// #define UPDATE_KEY       "another long random string"
// Optional: a fixed address on the home network, so joining skips asking the
// router for one (often the slowest part: several seconds). Reserve this
// address for the board in your router first (UniFi: Client Devices > the
// board > Settings > Fixed IP Address) so nothing else gets it. Gateway
// defaults to x.x.x.1, mask to 255.255.255.0, DNS to the gateway. This is the
// board's own address - not the receiver's in UPLOAD_URL above.
// #define HOME_STATIC_IP   "192.168.1.60"
// #define HOME_GATEWAY     "192.168.1.1"
// #define HOME_SUBNET      "255.255.255.0"
// #define HOME_DNS         "192.168.1.1"
// (Any of these that is not a valid address: the board asks the router instead.)

// Optional: where home is. Normally not needed - the board learns it the
// first time it is parked next to your Wi-Fi (GPS fix, strong signal, 8 s) and
// keeps it on the board. Optionally give it a starting point here (decimal
// degrees, your parking spot): it uses that until it has measured home itself
// and keeps refining after; changing these values starts it over from them.
// With the builder, saving this file is enough.
// #define HOME_LAT         37.12345f
// #define HOME_LON         -77.12345f

// With the airwatch-builder container running too, the board also installs
// the newest firmware from the same server on arrival. To stop that (e.g.
// while testing your own builds), uncomment:
// #define AUTO_UPDATE      0

// Optional: fixed routers you have reviewed, in addition to the review page's
// own list. Normally use the page instead: Routers > Fixed routers > Quiet (the
// board fetches that list on arrival, no rebuild). Entries here are extra, each
// written MAC@lat,lon (the router's address and where it stands), separated by
// ';'. Silent but still logged - only within 300 m of the spot, with a GPS fix.
// Kept here, not in the public sketch, because the spots show where you drive
// and park.
// #define QUIET_ROUTERS    "00:30:44:12:34:56@37.12345,-77.12345; D4:13:F8:12:34:56@37.2,-77.3"

// The 0.96" 128x64 screen (the three-board case) instead of the 0.91" 128x32 one:
// uncomment. That case mounts the screen upside down, so this also turns the picture
// round; add OLED_FLIP 0 if yours is the right way up.
// #define OLED_TALL        1
// #define OLED_FLIP        0
