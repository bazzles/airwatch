"""SQLite index of the uploaded logs, plus the analyses the web page shows.

The raw uploads under <data>/YYYY-MM-DD/ stay the source of truth. Each one is
read into airwatch.db once; delete the database and it is rebuilt from them.
"""
import contextlib
import datetime
import functools
import glob
import itertools
import json
import math
import os
import pickle
import re
import sqlite3
import threading
import time

import fleet
import logparse

SCHEMA_VERSION = 19   # 19: a time is a whole one or none, as is a count of seconds (rows with a damaged one are read again)
# 18: a position is both halves or neither
# 17: shown= of a mark's alert lines. 16: their beeped=, hushed= / sound= of the journal; where drives went
# 15: notes are kept by file and line, not by their text
# (the full record's table, seen, is new in the same layout: created on start, nothing to rebuild)
SCHEMA = """
CREATE TABLE IF NOT EXISTS meta(key TEXT PRIMARY KEY, value TEXT);
CREATE TABLE IF NOT EXISTS files(path TEXT PRIMARY KEY, kind TEXT, size INTEGER, ingested REAL);
CREATE TABLE IF NOT EXISTS marks(
  id INTEGER PRIMARY KEY, drive INT, mark INT, saw TEXT, type TEXT, uptime INT, heard INT,
  time TEXT, lat REAL, lon REAL, mph REAL, alerting TEXT, lead TEXT, last_alert TEXT,
  followup_of INT, header TEXT, UNIQUE(drive, mark, uptime, saw));
CREATE TABLE IF NOT EXISTS lines(
  id INTEGER PRIMARY KEY, mark_id INT, kind TEXT, mac TEXT, rssi INT, best INT, ch INT,
  ssid TEXT, name TEXT, cid TEXT, svc TEXT, wps TEXT, vie TEXT, frames TEXT, peer TEXT,
  secs INT, first_ms INT, addr TEXT, adv TEXT, alerted TEXT, tier TEXT, src TEXT, label TEXT,
  why TEXT, at_lat REAL, at_lon REAL, at_mph REAL, ago_ms INT, tl TEXT,
  from_lat REAL, from_lon REAL, to_lat REAL, to_lon REAL, probes TEXT, joined TEXT, fp TEXT, net TEXT, apch INT, hidden INT, raw TEXT, beeped INT, shown INT);
CREATE INDEX IF NOT EXISTS lines_mac ON lines(mac);
CREATE INDEX IF NOT EXISTS lines_mark ON lines(mark_id);
CREATE INDEX IF NOT EXISTS lines_kind ON lines(kind, tier);
CREATE INDEX IF NOT EXISTS marks_saw ON marks(saw);
-- One row per #NOTE line of a file (src, line). Not unique by text: the board's
-- notes carry no time, so POLICE, NOTHING, POLICE on one mark has the same
-- text twice, and the last one is the answer.
CREATE TABLE IF NOT EXISTS notes(drive INT, mark INT, saw TEXT, text TEXT, raw TEXT, src TEXT, line INT,
  UNIQUE(src, line));
CREATE INDEX IF NOT EXISTS notes_mark ON notes(drive, mark);
CREATE TABLE IF NOT EXISTS alerts(
  id INTEGER PRIMARY KEY, drive INT, up INT, time TEXT, tier TEXT, src TEXT, mac TEXT,
  best INT, ch INT, dur INT, seen INT, label TEXT, ssid TEXT, lat REAL, lon REAL, mph REAL,
  muted INT, ongoing TEXT, ended TEXT, why TEXT, tl TEXT,
  from_lat REAL, from_lon REAL, to_lat REAL, to_lon REAL, moved INT, cluster INT, asked TEXT, wps TEXT, raw TEXT,
  hushed INT, sound_off INT, UNIQUE(drive, up, mac));
CREATE INDEX IF NOT EXISTS alerts_mac ON alerts(mac);
CREATE INDEX IF NOT EXISTS alerts_drive ON alerts(drive);
CREATE INDEX IF NOT EXISTS alerts_tier ON alerts(tier);
CREATE TABLE IF NOT EXISTS seen(
  id INTEGER PRIMARY KEY, drive INT, kind TEXT, mac TEXT, start INT, dur INT, best_at INT, t0 REAL,
  best INT, secs INT, ch INT, apch INT, frames TEXT, ssid TEXT, name TEXT, addr TEXT, cid TEXT, svc TEXT,
  adv TEXT, wps TEXT, vie TEXT, fp TEXT, net TEXT, peer TEXT, probes TEXT, joined TEXT, hidden INT, phone INT,
  lat REAL, lon REAL, mph REAL, from_lat REAL, from_lon REAL, ongoing INT, cut INT,
  UNIQUE(drive, kind, mac, start));
CREATE INDEX IF NOT EXISTS seen_mac ON seen(mac);
CREATE INDEX IF NOT EXISTS seen_drive ON seen(drive);
-- Where each drive went, from the full record: its positions rounded to about
-- 100 m, once each (a few hundred rows a drive instead of thousands). Kept as
-- the record is read (SEEN_TRACK_FILL), so "which drives passed this spot" (the
-- automatic quiet list, LE sites) no longer reads the whole record after every upload.
CREATE TABLE IF NOT EXISTS seen_track(drive INT, la REAL, lo REAL, PRIMARY KEY(drive, la, lo)) WITHOUT ROWID;
"""
SEEN_TRACK_FILL = ("INSERT OR IGNORE INTO seen_track(drive, la, lo) "
                   "SELECT DISTINCT drive, ROUND(lat, 3), ROUND(lon, 3) FROM seen WHERE lat IS NOT NULL{0} "
                   "UNION SELECT DISTINCT drive, ROUND(from_lat, 3), ROUND(from_lon, 3) FROM seen "
                   "WHERE from_lat IS NOT NULL{0}")

SEEN_COLS = ("drive", "kind", "mac", "start", "dur", "best_at", "t0", "best", "secs", "ch", "apch", "frames",
             "ssid", "name", "addr", "cid", "svc", "adv", "wps", "vie", "fp", "net", "peer", "probes", "joined",
             "hidden", "phone", "lat", "lon", "mph", "from_lat", "from_lon", "ongoing", "cut")

KINDS = {("POLICE", "DURING_ALERT"): "hit", ("POLICE", "NO_ALERT"): "miss",
         ("NOTHING", "DURING_ALERT"): "false", ("NOTHING", "NO_ALERT"): "none",
         # the owner's "not sure what was there": kept and shown, but counted as
         # neither police nor nothing in any analysis
         ("UNSURE", "DURING_ALERT"): "unsure", ("UNSURE", "NO_ALERT"): "unsure"}

# Vendors worth pointing out in the police-sighting comparison.
POLICE_HINTS = ("AXON", "TASER", "WATCHGUARD", "DIGITAL ALLY", "MOTOROLA SOLUTIONS", "GETAC",
                "PANASONIC", "CRADLEPOINT", "SIERRA WIRELESS", "PEPLINK", "PEPWAVE", "HAVIS",
                "GAMBER", "L-3", "HARRIS", "KUSTOM", "APPLIED CONCEPTS", "DECATUR", "SAFETY VISION",
                "UTILITY, INC", "ICOP", "VIEVU", "COBAN", "ZEBRA", "SKYDIO")


# Home internet gateways and extenders: never the cruiser, so ranked down.
HOME_SSID = re.compile(r"^(FIOS|VERIZON|TMOBILE|XFINITY|ATT|SPECTRUM|MYSPECTRUM|CBCI|NETGEAR\d|ORBI|"
                       r"LINKSYS|TP-LINK|DIRECT-|HP-|EERO|GOOGLE|NEST|RING|ROKU|ARLO|SONOS)", re.I)
# Bluetooth company IDs the board treats as phone-type (blePhoneCompanyIds):
# Apple, Microsoft, Samsung. Kept in marks, left out of background samples.
PHONE_TYPE_CIDS = {"004C", "0006", "0075"}
# ... and services: Google Fast Pair / Nearby / Find My Device, Eddystone. The
# firmware's blePhoneServiceIds: also kept out of background samples.
PHONE_TYPE_SVCS = {"FCF1", "FEF3", "FE9F", "FE2C", "FEAA"}

# Bluetooth names of smart-home gear (lights, garage openers, solar, plugs).
HOME_BLE_NAME = re.compile(r"^(GOVEE|IHOMENT|ELK-BLE|NANOLEAF|MYQ|C-BY-GE|ENVOY|DREO|IOTBT|\[TV\]|"
                           r"SAMSUNG.*TV|LG.*TV|HUE|WYZE|KASA|TUYA|SMART ?PLUG)", re.I)
# Bluetooth company IDs of phones, earbuds and speakers: everyone has them,
# and an officer's phone looks like anyone's. Hidden by the mark view's
# "worth reading" filter only (Apple, Samsung, Google, Sonos, Amazon, Bose).
# More home gear, for the mark view's "worth reading" filter only (the police
# sighting ranking keeps using HOME_VENDOR): consumer routers, smart-home and
# IoT chips, and WPS names of ISP gateways, mesh routers and TVs.
HOME_VENDOR_VIEW = ("TP-LINK", "NETGEAR", "ESPRESSIF", "BOUFFALO", "TUYA", "D&M HOLDINGS", "IROBOT",
                    "CHAMBERLAIN", "INTELLIROCKS", "GAOSHENGDA", "VIVINT", "ALARM.COM", "ARLO", "WYZE",
                    "SIGNIFY", "PHILIPS LIGHTING", "LG ELECTRONICS", "LG INNOTEK", "HISENSE", "TCL", "MIDEA",
                    "KIDDE", "HEWLETT PACKARD", "HP INC", "CANON", "EPSON", "BROTHER")
HOME_WPS = re.compile(r"XFINITY|TECHNICOLOR|COMMSCOPE|ARRIS|ROKU|DECO|NETGEAR|ORBI|EERO|VERIZON|FIOS|"
                      r"OFFICEJET|DESKJET|ENVY|LASERJET|PIXMA|EPSON|BROTHER|SAMSUNG|LG|VIZIO|TCL|HISENSE", re.I)
CONSUMER_BLE_CIDS = {"004C", "0075", "00E0", "05A7", "0171", "009E"}
HOME_VENDOR = ("ARCADYAN", "SERCOMM", "VANTIVA", "TECHNICOLOR", "COMMSCOPE", "ARRIS", "ASKEY",
               "ACTIONTEC", "PEGATRON", "EERO", "SONOS", "ROKU", "VIZIO", "RING LLC", "AMAZON",
               # business / store Wi-Fi: fixed to a building, not in a cruiser
               "MIST SYSTEMS", "CISCO MERAKI", "RUCKUS", "ARUBA", "HEWLETT PACKARD ENTERPRISE",
               "FORTINET", "EXTREME NETWORKS")


try:
    from zoneinfo import ZoneInfo
    _LOCAL_TZ = ZoneInfo(os.environ.get("AIRWATCH_TZ", "America/New_York"))
except Exception:                     # no tz database: fixed Eastern standard time
    _LOCAL_TZ = datetime.timezone(datetime.timedelta(hours=-5))


def local_day(iso):
    """'2026-11-25T23:29:18Z' -> the local calendar date ('2026-11-25'), EST or EDT
    as it was then (AIRWATCH_TZ). An evening drive past 7 / 8 pm is one day, not two."""
    if not iso:
        return None
    try:
        t = datetime.datetime.strptime(iso, "%Y-%m-%dT%H:%M:%SZ").replace(tzinfo=datetime.timezone.utc)
        return t.astimezone(_LOCAL_TZ).strftime("%Y-%m-%d")
    except ValueError:
        return iso[:10]


def iso_minus(iso, ms):
    """'2026-11-25T18:29:18Z' minus ms -> ISO string (None if unknown)"""
    if not iso or ms is None:
        return None
    try:
        t = datetime.datetime.strptime(iso, "%Y-%m-%dT%H:%M:%SZ") - datetime.timedelta(milliseconds=ms)
        return t.strftime("%Y-%m-%dT%H:%M:%SZ")
    except ValueError:
        return None


def iso_plus_s(iso, s):
    if not iso or s is None:
        return None
    return iso_minus(iso, -1000 * s)


def _decode(row):
    """tl JSON -> list"""
    if row.get("tl"):
        row["tl"] = json.loads(row["tl"])
    return row


_BT_BASE = bytes.fromhex("FB349B5F8000008000100000")


# What the board writes in alerted=: only these tiers made a sound. QUIET and
# IGNORED_FLEET were silenced, so they are neither "caught" nor a police hint.
# "How it did": a press within this long of an alert ending counts as just missed
# (heard and alerting, gone by the press: a fast pass), not as unheard.
# Automatic quiet near a place police were seen: a generic router heard there on
# this many passes or more, and never what alerted at a police press.
AT_POLICE_MIN_PASSES = 10
# "The same place" in the finder and backtester: snapshots this near a police press ...
PLACE_NEAR_M = 800
MOVES_SHOWN = 300           # rows of the Moves tab; the rules read them all (_all_moves)
# ... on another drive, or this long before / after it on the same one, are passes
# without police; and what those passes are weighed against when there are few.
PLACE_APART_S = 600
PLACE_PRIOR = 10
JUST_MISSED_S = 30
ALERT_TIERS = ("HIGH", "LOW", "ECHO")
BEEP_SQL = "('HIGH','LOW','ECHO')"     # the same, for queries: alerts that made a sound
# Was a mark's ALERT / EARLIER line an alert on the screen? The board also writes the
# devices it is only tracking so far (matched, still waiting out the fleet check, never
# shown or heard), with the tier they would get - and those were counted as alerts: as
# confirmations and false alarms on the Scorecard, as evidence for a known police unit,
# as "an alert ended just before the press". What the line says, by firmware:
#   shown=yes|no        it was / was not on the screen. The answer, when it is there.
#   beeped= alone       first it meant "announced" (yes: shown). Then, for a short while
#                       before shown= came, "a jingle or heartbeat really played": no is
#                       written both for a device only tracked and for an alert that was
#                       shown without sound (its beep held back while stopped, a car that
#                       sounds only POLICE, the board muted, a second MAYBE within 1.5 s of
#                       another). The line alone cannot tell those apart; the journal can,
#                       because the board journals only what it announced.
#   neither             the oldest logs: counts as shown, as before.
# Two tests, because the two mistakes do not cost the same.
# SHOWN_SQL: it was shown, as far as can be told (a bare beeped=no needs the journal's
# row for that device around the press). For giving credit: a confirmation, a false
# alarm, evidence for a known unit, "it alerted".
# MAYBE_SHOWN_SQL: it cannot be ruled out (a bare beeped=no counts: the journal's row
# is missing when the power went before it was written). For the guards, where leaving
# out a shown alert makes the board quieter or promotes the wrong device: what was
# alerting at a police press is never quieted; with two devices under the lead label,
# neither led.
JOURNALED_SQL = ("EXISTS (SELECT 1 FROM alerts a JOIN marks k ON k.id = lines.mark_id "
                 "WHERE a.drive = k.drive AND a.mac = lines.mac AND a.tier IN ('HIGH','LOW','ECHO') AND (k.uptime IS NULL OR a.up IS NULL OR "
                 "(a.up + CASE WHEN a.ch > 14 THEN 3 ELSE 2 END <= k.uptime "
                 "AND (a.ongoing = 'yes' OR k.uptime <= a.up + COALESCE(a.dur, 0) + 90))))")
# (90 = MARK_REACH_S: a mark lists what alerted up to that long before it. ongoing: the
# journal's last word was "still in range", so nothing says when it ended. Not a QUIET
# row: a quiet-list router is journaled too, and was never on the screen.
# The 2 and 3: the journal's up= is when the device was first heard, not when it was
# announced, and a new MAYBE waits out the fleet check first (FLEET_CHECK_GRACE_MS 1 s,
# 1.6 s on 5 GHz). One first heard inside that wait at the press was not on the screen
# yet, though it is announced and journaled a moment later; both times are whole
# seconds, so 2 (3) apart is the least that proves the wait was over. Inside it the line
# stays "only tracked" for credit, as the newer firmware's shown=no says of the same
# event, and still counts for the guards.)
SHOWN_SQL = f"(shown = 1 OR (shown IS NULL AND (beeped IS NOT 0 OR {JOURNALED_SQL})))"
MAYBE_SHOWN_SQL = "shown IS NOT 0"
# Strongest first. SQL MAX(tier) compares the words alphabetically ("QUIET" >
# "LOW" > "HIGH"), which showed the wrong one: use this instead.
TIER_RANK = {"HIGH": 5, "LOW": 4, "ECHO": 3, "QUIET": 2, "SILENCED": 1}


# Alert labels of generic router families that businesses, buses and kiosks
# run too. Only these can be quieted automatically (auto_quiet); police-specific
# makers (Axon, Motorola Solutions, Panasonic, docks, ALPR cameras ...) and
# every name rule (GRTC, VSP, COVA-, govt, Sheriff ...) keep alerting.
GENERIC_ROUTER_LABELS = ("Cradlepoint", "Sierra AirLink", "Peplink", "Pepwave", "CalAmp", "Digi vehicle router")

# A home cable modem whose WPS says "Motorola" (Surfboard gateways) matches the
# LOW "Motorola Device HW" rule, which is there for Motorola radios. It may
# quiet itself like a generic router, but only when it is certainly one: every
# alert came from that WPS rule alone (never its address, a name rule or
# Bluetooth), its network name is a Surfboard gateway's factory name
# ("SBG6700AC-043B6", its 5 GHz "-5G" too) and its address belongs to a
# consumer modem maker. The rest of auto_quiet() applies as for routers:
# stationary on 3+ drives over 2+ days, heard on 80% of the passes, never seen
# moving, nowhere near a police mark, silent only within 1,000 ft of its spot.
CABLE_MODEM_LABEL = "Motorola Device HW"
CABLE_MODEM_SSID = re.compile(r"^SBG\d{4}(?:AC2?|AX\d?)?-[0-9A-F]{5}(?:-5G)?$")
CABLE_MODEM_VENDORS = ("commscope", "arris", "gemtek")

# Agency network names (a State Police office, a campus police building, a
# "govt" building): when one is stationary and always there it is an LE site,
# silent at its spot. "LE site" is what the board labels one it has silenced.
SITE_LABELS = ("VA State Police", "State Police", "VA State Hotspot", "VA State network",
               "Police Network", "Govt network", "Sheriff Dept", "LE site")


# Until Dec 2026 the board labelled every device it had quieted "Cradlepoint
# E-series" (a leftover from when only those factory names were quiet), so a
# quiet Pepwave or a state network looked like a Cradlepoint. repair_quiet_labels()
# gives those rows the device's own label from its other alerts; a real E-series
# (factory name "E110-..."), with nothing better, keeps it. Newer firmware keeps
# the real label and says why in quiet=router / quiet=site.
QUIET_PLACEHOLDER = "Cradlepoint E-series"

# In range since the board started (within SINCE_START_S of it), on a drive at
# least SINCE_START_MIN_S old: it left home with you - your phone, earbuds, the
# car itself, or something else riding in it. Never a sighting, so the signature
# finder and the police-sighting rankings leave it out (unless it alerted); marks
# show it tagged, so anything you don't recognise there can be looked into.
# Something that joined you later and stayed (a car behind you) is not this.
SINCE_START_S = 120
SINCE_START_MIN_S = 300
SEEN_WINDOW_S = 30        # the finder's baseline unit from the full record: as long as a press covers
SEEN_PRESS_GAP_S = 300    # windows this close to a police / not-sure press are not "elsewhere"
MARK_REACH_S = 90         # a mark lists what alerted up to this long before it (the board's MARK_EARLIER_MS)
CAR_SPAN = 1_000_000      # drive numbers here: car index x this + the car's own number (receiver.py)


# ---- "newest" across cars ----
# Drive numbers of different cars don't compare (each car has its own million),
# and a record from before the board had the time has no clock time. Every list
# that is shown newest first, and above all one that is then cut, goes by the
# keys below: never by the drive number across cars, nor by a time that may be
# missing.
def drive_stand_in(spans, drive):
    """(first, last) time a drive counts as. spans: {drive: (first, last)} of the
    drives that have a clock time. One without counts as when the drive before it
    in the same car ended (so it lists just above that one), else as when the
    drive after it began; None when that car never had the time."""
    if drive in spans:
        return spans[drive]
    mine = [d for d in spans if d // CAR_SPAN == drive // CAR_SPAN]
    before = max((d for d in mine if d < drive), default=None)
    if before is not None:
        return (spans[before][1],) * 2
    after = min((d for d in mine if d > drive), default=None)
    return (spans[after][0],) * 2 if after is not None else None


def _epoch(iso):
    """'2026-11-25T23:29:18Z' -> seconds since 1970, None without a usable time."""
    try:
        return datetime.datetime.strptime(iso, "%Y-%m-%dT%H:%M:%SZ").replace(tzinfo=datetime.timezone.utc).timestamp()
    except (TypeError, ValueError):
        return None


def newest_key(when, time, drive, within):
    """Sort key, biggest = newest. when: Store.drive_when(); time: the record's
    own clock time, if it has one; within: its place in its drive."""
    t = _epoch(time)
    return (when(drive)[0] if t is None else t, drive, within)


def newest_of_each_car(entries, when, n=40):
    """The n newest entries (drive, mark, time) of EACH car, listed newest first.
    One cut over all of them kept whichever car had the higher drive numbers."""
    have, kept = {}, []
    for e in sorted(entries, key=lambda e: (e["drive"], e["mark"]), reverse=True):
        car = e["drive"] // CAR_SPAN
        have[car] = have.get(car, 0) + 1
        if have[car] <= n:
            kept.append(e)
    return sorted(kept, key=lambda e: newest_key(when, e["time"], e["drive"], e["mark"]), reverse=True)


def since_start(first_ms, uptime):
    return (first_ms is not None and uptime is not None and uptime >= SINCE_START_MIN_S
            and first_ms / 1000.0 >= uptime - SINCE_START_S)


def _qs(part):
    return ",".join("?" * len(part))


def _parts(items, n=500):
    """In pieces small enough for one IN (...) query."""
    items = list(items)
    return (items[i:i + n] for i in range(0, len(items), n))


def _iso(t0, start):
    """A full-record time (power-on + seconds) as the logs write it, or None before the first clock fix."""
    return (datetime.datetime.fromtimestamp(t0 + start, datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")
            if t0 is not None else None)


def _devices(macs):
    """Addresses grouped into devices: the radios of one router (mac_siblings,
    directly or through another of them) are one. A list of sets."""
    groups = []
    for mac in sorted(macs):
        mine = [g for g in groups if any(mac_siblings(mac, m) for m in g)]
        for g in mine:
            groups.remove(g)
        groups.append(set().union({mac}, *mine))
    return groups


def _one_router(macs):
    """macs are one router as the board sees one: at least one address, and
    every two of them radios of each other (mac_siblings). Stricter than
    _devices() on purpose, for a rule that promotes: routers bought in one
    batch have addresses a few apart, so three cars of a fleet chain into one
    "device" (the first is a sibling of the second, the second of the third,
    the first not of the third) and were all made known units from one press.
    A rule that only protects (_led_police) keeps the chain: too many
    protected costs a beep, too many promoted announces a bus as POLICE."""
    macs = sorted(macs)
    return bool(macs) and all(mac_siblings(a, b) for i, a in enumerate(macs) for b in macs[i + 1:])


def _radios(mac, macs):
    """Those of macs that are mac or another radio of its router: what the
    board treats as the same device as mac (see _or_radio, which only asks
    whether there is one)."""
    mid = mac[3:8].upper()
    return {m for m in macs if m == mac or (m[3:8].upper() == mid and mac_siblings(mac, m))}


def _or_radio(mac, macs):
    """mac is one of macs, or another radio of the same router as one of them.
    The board applies a quiet entry, an LE site and a known unit to the listed
    address and its other radios (macsAreSiblings), so every rule that decides
    what goes on those lists asks about the router, through this, not about one
    address: asked per address, the radio that was seen travelling, kept
    alerting by the owner or confirmed as police went quiet through the entry
    of the radio beside it.
    (Radios of one router share the second and third byte of their address
    whichever way they are related, so only those are compared in full: the
    lists can be every device that ever moved, against every fixed router.)"""
    if mac in macs:
        return True
    mid = mac[3:8].upper()
    return any(m[3:8].upper() == mid and mac_siblings(mac, m) for m in macs)


def mac_siblings(a, b):
    """Same rule as the board's macsAreSiblings(): another radio of the same router."""
    try:
        x, y = [int(h, 16) for h in a.split(":")], [int(h, 16) for h in b.split(":")]
    except ValueError:
        return False
    if len(x) != 6 or len(y) != 6:
        return False
    # the last three bytes as one number, so ..:01:FE and ..:02:01 are 3 apart
    d = ((x[3] << 16) | (x[4] << 8) | x[5]) - ((y[3] << 16) | (y[4] << 8) | y[5])
    if x[:3] == y[:3]:
        return d != 0 and -7 <= d <= 7
    if x[1:3] != y[1:3]:
        return False
    return x[0] != y[0] and bool((x[0] | y[0]) & 2) and -7 <= d <= 7


def strongest_tier(tiers):
    return max((t for t in tiers if t), key=lambda t: TIER_RANK.get(t, 0), default=None)


def ble_maker_data(adv_hex):
    """Manufacturer-specific data in a raw advert, as "CCCC:PPPP" (company ID,
    then its first two payload bytes, which usually say what kind of message
    or device it is). Logged as a finder detail only."""
    out = []
    try:
        b = bytes.fromhex(adv_hex or "")
    except ValueError:
        return out
    i = 0
    while i + 1 < len(b):
        n = b[i]
        if n == 0 or i + 1 + n > len(b):
            break
        t, d = b[i + 1], b[i + 2:i + 1 + n]
        if t == 0xFF and len(d) >= 4:
            out.append(f"{d[1]:02X}{d[0]:02X}:{d[2]:02X}{d[3]:02X}")
        i += 1 + n
    return out


def _ble_fields(adv_hex):
    """(type, data) for each field of a raw advert ([] if it can't be read)."""
    try:
        b = bytes.fromhex(adv_hex or "")
    except ValueError:
        return []
    out, i = [], 0
    while i + 1 < len(b):
        n = b[i]
        if n == 0 or i + 1 + n > len(b):
            break
        out.append((b[i + 1], b[i + 2:i + 1 + n]))
        i += 1 + n
    return out


def ble_services128(adv_hex):
    """Custom 128-bit service IDs in a raw advert (UUID lists and service data),
    as UUID text: the ones NOT on the Bluetooth base UUID (those are 16-bit IDs,
    in ble_services). Makers' own services: finder detail only."""
    out = set()
    for t, d in _ble_fields(adv_hex):
        chunks = [d[k:k + 16] for k in range(0, len(d) - 15, 16)] if t in (0x06, 0x07) else \
                 [d[:16]] if t == 0x21 and len(d) >= 16 else []
        for c in chunks:
            # (_BT_BASE, above: the base's first 12 bytes as an advert carries them. A second
            # constant of the same name, 16 bytes the other way round, used to be set here; it
            # replaced the first, and ble_services() then never matched a 16-bit ID sent this way.)
            if c[:12] == _BT_BASE:
                continue
            h = c[::-1].hex().upper()
            out.add(f"{h[:8]}-{h[8:12]}-{h[12:16]}-{h[16:20]}-{h[20:]}")
    return sorted(out)


def ble_maker_long(adv_hex):
    """Maker data with more of its payload, "CCCC:PPPPPPPP" (company ID and the
    first four bytes): a device kind that "CCCC:PPPP" lumps together, or a
    model number, can show here. Finder detail only: one carrying a serial
    number is only ever on one device and so never ranks."""
    return sorted({f"{d[1]:02X}{d[0]:02X}:{d[2:6].hex().upper()}" for t, d in _ble_fields(adv_hex) if t == 0xFF and len(d) >= 6})


def ble_maker_text(adv_hex):
    """Readable text inside maker data, as "CCCC TEXT" with each run of digits
    written "#" ("09C8 TN#" for "TN1234567"): a model or serial format a maker
    puts in its adverts. Runs of 4 or more printable characters, letters in
    them; the first two of each advert."""
    out = []
    for t, d in _ble_fields(adv_hex):
        if t != 0xFF or len(d) < 6:
            continue
        cid = f"{d[1]:02X}{d[0]:02X}"
        runs = [r.decode("ascii").strip() for r in re.findall(rb"[\x20-\x7E]{4,}", bytes(d[2:]))]
        for text in [t for t in runs if len(t) >= 4 and re.search(r"[A-Za-z]{2}", t)][:2]:   # after filtering
            out.append(f"{cid} {re.sub(r'[0-9]+', '#', text)}")
    return sorted(set(out))


def ble_service_data(adv_hex):
    """Service data, as "UUUU:PPPP" (its 16-bit service ID and the first two data
    bytes, which usually say the message or device type). Finder detail only."""
    return sorted({f"{d[1]:02X}{d[0]:02X}:{d[2:4].hex().upper()}"
                   for t, d in _ble_fields(adv_hex) if t == 0x16 and len(d) >= 4})


# Microsoft "Connected Devices" (CDP) beacons, company ID 0x0006. The maker
# data is: scenario type (0x01 = CDP), then version (top 3 bits) and device
# type (low 5 bits). Windows takes the type from the computer's chassis field,
# so a docked or rugged laptop can still say Desktop. The address rotates, so
# it can never be matched to a Wi-Fi address: a hint only, never an alert.
MS_DEVICE_TYPES = {1: "Xbox One", 6: "iPhone", 7: "iPad", 8: "Android", 9: "Windows desktop",
                   11: "Windows phone", 12: "Linux", 13: "Windows IoT", 14: "Surface Hub",
                   15: "Windows laptop", 16: "Windows tablet"}


def ble_ms_device(adv_hex):
    """What kind of device a Microsoft CDP beacon says it is ("Windows laptop"), or ""."""
    try:
        b = bytes.fromhex(adv_hex or "")
    except ValueError:
        return ""
    i = 0
    while i + 1 < len(b):
        n = b[i]
        if n == 0 or i + 1 + n > len(b):
            break
        t, d = b[i + 1], b[i + 2:i + 1 + n]
        if t == 0xFF and len(d) >= 4 and d[0] == 0x06 and d[1] == 0x00 and d[2] == 0x01:
            typ = d[3] & 0x1F
            return MS_DEVICE_TYPES.get(typ, f"Microsoft device type {typ}")
        i += 1 + n
    return ""


def ble_services(adv_hex):
    """16-bit service IDs in a raw advert: UUID lists, service data, and their
    32/128-bit forms when they sit on the Bluetooth base UUID."""
    out = []
    try:
        b = bytes.fromhex(adv_hex or "")
    except ValueError:
        return out
    i = 0
    while i + 1 < len(b):
        n = b[i]
        if n == 0 or i + 1 + n > len(b):
            break
        t, d = b[i + 1], b[i + 2:i + 1 + n]
        if t in (0x02, 0x03):
            out += [d[k] | d[k + 1] << 8 for k in range(0, len(d) - 1, 2)]
        elif t == 0x16 and len(d) >= 2:
            out.append(d[0] | d[1] << 8)
        elif t in (0x04, 0x05, 0x20):
            step = len(d) if t == 0x20 else 4
            for k in range(0, len(d) - 3, max(step, 4)):
                if d[k + 2] == 0 and d[k + 3] == 0:
                    out.append(d[k] | d[k + 1] << 8)
        elif t in (0x06, 0x07, 0x21):
            step = len(d) if t == 0x21 else 16
            for k in range(0, len(d) - 15, max(step, 16)):
                u = d[k:k + 16]
                if u[:12] == _BT_BASE and u[14] == 0 and u[15] == 0:
                    out.append(u[12] | u[13] << 8)
        i += 1 + n
    return sorted(set(out))


def name_pattern(name):
    """'E110-dbf' -> 'E110-###', 'RID-1581F3YT3K' -> 'RID-#': names that differ
    only in a serial number or MAC tail collapse into one pattern."""
    m = re.match(r"^(.*[-_ ])([0-9A-Za-z]{3,})$", name)
    if not m:
        return None
    tail = m.group(2)
    if not (re.search(r"\d", tail) or re.fullmatch(r"[0-9A-Fa-f]+", tail)):
        return None          # a word ("Radio"), not a serial number
    return m.group(1) + "###"


# The finder's hints about what a candidate most likely is. Common consumer
# things (phones and their hotspots, home ISP routers, printers, TVs, earbuds,
# phone makers' Bluetooth) are everywhere, so with few police sightings they
# can top the list by chance: tagged, and their score halved (still listed).
# Car infotainment is tagged but keeps its score: police cars carry the same
# systems (GM in a Tahoe, Ford SYNC in an Explorer), so it can be a real lead.
_CONSUMER_NAME = re.compile(
    r"IPHONE|IPAD|'S PHONE|ANDROIDAP|^ANDROID|GALAXY|PIXEL|^MOTO G|ONEPLUS|^DIRECT-|XFINITY|SPECTRUM|^ATT|^ATTWIFI|"
    r"FIOS|VERIZON_|CENTURYLINK|^COX|NETGEAR|^TP-LINK|LINKSYS|^ORBI|^EERO|GOOGLE ?(NEST|WIFI|HOME)|STARBUCKS|"
    r"MCDONALDS|^HP-|^HP |EPSON|CANON|BROTHER|ROKU|CHROMECAST|FIRETV|FIRE TV|BRAVIA|SAMSUNG|\[TV\]|^LG |"
    r"^RING|^BLINK|^WYZE|^TESLA|GUEST", re.I)
_CAR_NAME = re.compile(r"GMINFO|CHEVROLET|^MY ?CHEVY|ONSTAR|FORD|SYNC ?[0-9]?|UCONNECT|^MYSPIN|TOYOTA|HONDA|HYUNDAI|"
                       r"\bKIA\b|NISSAN|SUBARU|AUDI|VOLKSWAGEN|\bVW\b|\bBMW\b|MERCEDES|CARPLAY|ANDROID AUTO", re.I)
_CONSUMER_BT_NAME = re.compile(r"IPHONE|IPAD|GALAXY|AIRPODS|BEATS|PIXEL|JBL|BOSE|SONY|FITBIT|GARMIN|WATCH(?!GUARD)|BUDS|"
                               r"\[TV\]|TILE|ROKU|ECHO|ALEXA|SAMSUNG|SKULLCANDY", re.I)
_CONSUMER_CID = {"004C": "Apple", "0075": "Samsung", "00E0": "Google", "0006": "Microsoft", "0087": "Garmin",
                 "0157": "Huami (fitness bands)", "038F": "Xiaomi", "02E5": "Espressif (smart plugs, IoT)"}
_CONSUMER_VENDOR = re.compile(r"APPLE|SAMSUNG ELECTRONICS|GOOGLE|AMAZON|ROKU|SONOS|XIAOMI|HUAWEI|ONEPLUS|"
                              r"LG ELECTRONICS|VIZIO|ECOBEE|ARLO|WYZE|RING", re.I)


def common_hint(typ, val):
    """("consumer" | "car", what it looks like) for a finder candidate, or (None, None)."""
    v = str(val or "")
    # anything the board's own name signatures call police / MAYBE is never "consumer"
    if typ in ("Network name", "Searched-for name", "Name pattern", "Bluetooth name") and \
            fleet.decide(v.replace("###", "000"))[0] in ("police", "maybe"):
        return None, None
    if re.search(r"AXON|TASER|WATCHGUARD|MOTOROLA SOL|GETAC|PANASONIC|CRADLEPOINT|SIERRA|PEPLINK|PEPWAVE", v, re.I):
        return None, None
    if typ in ("Network name", "Searched-for name", "Name pattern", "WPS device"):
        if _CAR_NAME.search(v):
            return "car", "car infotainment (police cars carry it too)"
        if _CONSUMER_NAME.search(v):
            return "consumer", "common consumer name (phone, home router, printer or TV)"
    elif typ == "Bluetooth name":
        if _CAR_NAME.search(v):
            return "car", "car Bluetooth (police cars carry it too)"
        if _CONSUMER_BT_NAME.search(v):
            return "consumer", "common consumer gadget (phone, earbuds, watch, TV)"
    elif typ in ("Bluetooth company", "Bluetooth maker data", "Bluetooth maker data (long)", "Bluetooth maker text"):
        cid = re.split(r"[: ]", v)[0].upper()
        if cid in _CONSUMER_CID:
            return "consumer", f"{_CONSUMER_CID[cid]}: in most phones / gadgets"
    elif typ in ("Vendor", "Router settings") and _CONSUMER_VENDOR.search(v):
        return "consumer", "consumer electronics maker"
    return None, None


def is_random(mac):
    h = (mac or "").replace(":", "")
    return len(h) >= 2 and h[1] in "2367ABEFabef"   # locally administered bit


def dist_m(a_lat, a_lon, b_lat, b_lon):
    r = 6371000.0
    p1, p2 = math.radians(a_lat), math.radians(b_lat)
    dp, dl = p2 - p1, math.radians(b_lon - a_lon)
    h = math.sin(dp / 2) ** 2 + math.cos(p1) * math.cos(p2) * math.sin(dl / 2) ** 2
    return 2 * r * math.asin(math.sqrt(min(1.0, max(0.0, h))))


def bad_ie_trailer(header):
    """Firmware 9f22757..511422c (core 3.3.13, before build= was in the header)
    read the frame checksum as an empty network name: its hidden= is mostly
    wrong and fp= often differs from the same router's real fingerprint. The
    raw lines are kept as they are; the index leaves those two fields out."""
    return "phone_shed=" in (header or "") and "build=" not in (header or "")


# Button presses on one drive that say the same thing (police / nothing) within
# this many seconds of the previous one - or written as a follow-up - are one
# encounter: five quick presses at one cruiser are one sighting, not five.
ENCOUNTER_GAP_S = 120


def encounters(marks):
    """mark id -> encounter key. Background samples are each their own.
    A follow-up joins the press it follows (followup_of = that mark's number) when
    both say the same thing. It used to join the last press with the same answer
    on the drive, however long ago: "nothing there", then a follow-up "police" a
    moment later, was counted as part of a police sighting an hour earlier."""
    out, last, by_no = {}, {}, {}
    for m in sorted(marks, key=lambda m: (m["drive"], m["uptime"] or 0, m["mark"])):
        if m["saw"] == "AUTO":
            out[m["id"]] = ("s", m["id"])
            continue
        k = (m["drive"], m["saw_effective"])
        prev = last.get(k)
        of = by_no.get((m["drive"], m["followup_of"])) if m["followup_of"] is not None else None
        if of and of[0] == m["saw_effective"]:
            key = of[1]
        elif prev and m["uptime"] is not None and prev[0] is not None and m["uptime"] - prev[0] <= ENCOUNTER_GAP_S:
            key = prev[1]
        else:
            key = ("e", m["id"])
        last[k] = (m["uptime"], key)
        by_no[(m["drive"], m["mark"])] = (m["saw_effective"], key)
        out[m["id"]] = key
    return out


def evidence(why, src, best):
    """What an alert rested on, from its why= flags: 'Wi-Fi address', 'BT service',
    'echo only' (only traffic sent to it was heard, never the device) ..."""
    w = why or ""
    if "ECHO" in w and best is None:
        return "echo only"
    parts = []
    if src == "BLE":
        for tok, name in (("BLE_ADDR", "address"), ("BLE_SVC", "service"), ("BLE_NAME", "name"), ("BLE_CID", "company")):
            if tok in w:
                parts.append(name)
        return "BT " + " + ".join(parts) if parts else "BT"
    if "PRF_" in w:
        parts.append("address")
    if "SSID_" in w:
        parts.append("searched name" if "PROBE" in w else "network name")
    if "WPS_" in w:
        parts.append("WPS")
    if "DRONE" in w:
        parts.append("Remote ID")
    return "Wi-Fi " + " + ".join(parts) if parts else "Wi-Fi"


# Every label the firmware can write, mapped explicitly (test_smoke.py checks
# that none is missing): what kind of equipment it points to, who usually has
# it - "worn" (on an officer), "vehicle" (mounted in one), "either", "building"
# or "unknown" - and whether the identification itself is uncertain (a "?"
# label, or a name that ordinary things share). Review only: the board's
# labels, tiers and beeps are unchanged.
_E = {
    "body": "Body camera", "axon": "Axon device (camera, TASER or dock)", "video": "In-car or body video",
    "incar": "In-car video", "radar": "Speed radar", "alpr": "Plate reader (ALPR)", "drone": "Drone",
    "radio": "Radio / comms", "laptop": "Rugged laptop / tablet", "router": "Cellular router",
    "agency": "Agency network", "named": "Police-named network",
}
LABELS = {
    # body-worn / Axon
    "Axon Body Cam": (_E["body"], "worn", False), "BodyWorn Cam": (_E["body"], "worn", False),
    "Axon Body 2?": (_E["body"], "worn", True), "Axon Body 3?": (_E["body"], "worn", True),
    "Axon Body 4?": (_E["body"], "worn", True),
    "BodyWorn BLE": (_E["body"], "worn", False), "Utility BodyWorn": (_E["body"], "worn", False),
    "Vievu Cam": (_E["body"], "worn", False), "Vievu? (unverif)": (_E["body"], "worn", True),
    "WatchGuard V300?": (_E["body"], "worn", True), "WatchGuard V700?": (_E["body"], "worn", True),
    "Motorola Vista": (_E["body"], "worn", True),          # "VISTA..." is also apartments and hotels
    "TASER BLE": ("TASER", "worn", False), "Axon/TASER BLE": ("Axon camera or TASER", "worn", False),
    "Axon": (_E["axon"], "either", False), "Axon BLE": (_E["axon"], "either", False),
    "Axon System HW": (_E["axon"], "either", False), "Axon Fleet/Body": ("Axon camera (in-car or body)", "either", False),
    "Axon? (WNC)": (_E["axon"], "either", True), "Axon? (unreg.)": (_E["axon"], "either", True),
    # in-car / body video
    "WatchGuard Video": ("WatchGuard camera", "either", False), "WatchGuard HW": ("WatchGuard camera", "either", False),
    "WatchGuard BLE": ("WatchGuard camera", "either", False), "WatchGuard 4RE?": (_E["incar"], "vehicle", True),
    "WatchGuard M500?": (_E["incar"], "vehicle", True), "Digital Ally": (_E["video"], "either", False),
    "Utility Inc": (_E["video"], "either", False), "PRO-Vision Video": (_E["video"], "either", False),
    "Coban Unit": (_E["incar"], "vehicle", False), "Coban BLE": (_E["incar"], "vehicle", False),
    "ICOP Digital": (_E["incar"], "vehicle", False), "L3 Mobile-Vision": (_E["incar"], "vehicle", False),
    "L3 MobileVision": (_E["incar"], "vehicle", False), "Arbitrator Video": (_E["incar"], "vehicle", False),
    "Panasonic Fleet": (_E["incar"], "vehicle", False), "Safety Vision": (_E["incar"], "vehicle", False),
    "i-PRO Camera": ("Camera (i-PRO)", "unknown", True),
    # radar, plate readers, drones, lights
    "Stalker Radar": (_E["radar"], "either", False), "Stalker BLE": (_E["radar"], "either", False),
    "Kustom Signals": (_E["radar"], "either", False), "Decatur Radar": (_E["radar"], "either", False),
    "ELSAG ALPR": (_E["alpr"], "either", False), "Genetec ALPR": (_E["alpr"], "either", False),
    "Neology ALPR": (_E["alpr"], "either", False),
    "Skydio Drone": (_E["drone"], "either", False), "Drone (Remote ID)": (_E["drone"], "either", False),
    "Federal Signal": ("Lights / siren controller", "vehicle", False),
    # radios and Motorola: the maker alone doesn't say which device
    "Motorola RadioCfg": ("Motorola radio (programming network)", "either", False),
    "Motorola Solutions": ("Motorola Solutions device (radio, camera or other)", "unknown", True),
    "Motorola Device HW": ("Motorola hardware (radio or other)", "unknown", True),
    "Motorola Sol BLE": ("Motorola Solutions device (radio, camera or other)", "unknown", True),
    "Motorola Comms": (_E["radio"], "unknown", True), "Harris Comms": (_E["radio"], "either", True),
    "Harris Govt": (_E["radio"], "either", True), "L-3 Comms": (_E["radio"], "either", True),
    "Cobham Tactical": ("Tactical radio / video link", "either", True),
    # computers, terminals, mounts
    "Getac Unit": (_E["laptop"], "either", False), "Getac System HW": (_E["laptop"], "either", False),
    "Getac BLE": (_E["laptop"], "either", True), "Panasonic Toughbook": (_E["laptop"], "either", False),
    "Panasonic Toughpad": (_E["laptop"], "either", False),
    "Panasonic Connect": ("Panasonic Connect device (Toughbook or other)", "unknown", True),
    "Panasonic Mobile": ("Panasonic mobile device", "unknown", True),
    "Panasonic HW": ("Panasonic device (laptop, TV, camera or other)", "unknown", True),
    "Panasonic": ("Panasonic device (laptop, TV, camera or other)", "unknown", True),
    "Mobile Terminal": ("Mobile data terminal", "vehicle", False),
    "Govt laptop": ('Laptop searching for "govt"', "either", True),
    "Zebra Device": ("Zebra handheld / printer", "either", True),
    "Havis Dock": ("Vehicle laptop dock", "vehicle", False), "Gamber-Johnson": ("Vehicle laptop mount", "vehicle", False),
    # routers and uplinks: vehicles AND buildings use them
    **{l: (_E["router"], "either", False) for l in (
        "Cradlepoint", "Cradlepoint GW", "Cradlepoint HW", "Cradlepoint IBR", "Cradlepoint R1900", "Cradlepoint R2100",
        "Cradlepoint R920", "Cradlepoint R980", "Cradlepoint E-series", "Sierra AirLink", "Sierra AirLink HW",
        "Peplink Router", "Peplink HW", "Pepwave Router", "Pepwave HW")},
    **{l: (_E["router"], "either", True) for l in ("Sierra MG90?", "Sierra MP70?", "Sierra XR60?", "Sierra XR80?", "Sierra XR90?")},
    "FirstNet Uplink": ("FirstNet (public-safety cellular) network", "either", False),
    "CalAmp fleet unit?": ("Vehicle telematics (fleet tracking, Wi-Fi)", "vehicle", True),
    "GRTC/Henrico unit": ("Fleet network (GRTC / Henrico)", "vehicle", False),
    "Fire/EMS/school": ("Fire / EMS / school fleet", "vehicle", False),
    "Fire/EMS/school (silenced)": ("Fire / EMS / school fleet", "vehicle", False),
    "Commercial fleet": ("Commercial vehicle fleet", "vehicle", False),
    "Commercial fleet (silenced)": ("Commercial vehicle fleet", "vehicle", False),
    "Business router": ("Business backup router", "building", False),
    "Business router (silenced)": ("Business backup router", "building", False),
    # networks named after an agency: a building or a vehicle, the name alone can't say
    "VA State Police": (_E["agency"], "unknown", False), "VA State Police?": (_E["agency"], "unknown", True),
    "State Police": (_E["agency"], "unknown", False), "VA State Hotspot": (_E["agency"], "unknown", False),
    "VA State network": (_E["agency"], "unknown", False), "Govt network": (_E["agency"], "building", False),
    "LE site": (_E["agency"], "building", False), "Sheriff Dept": (_E["named"], "unknown", True),
    "Police Network": (_E["named"], "unknown", True), "Police Dept": (_E["named"], "unknown", False),
    "NextDVP unit?": ("Traffic-signal detection (NextDVP, roadside; no longer alerts)", "building", True),
    "E.F. Johnson radio": (_E["radio"], "either", True), "Tait radio": (_E["radio"], "either", True),
    "BK radio": (_E["radio"], "either", True),
    "PocketJet printer": ("In-car ticket printer (Brother PocketJet)", "vehicle", True),
    "Digi vehicle router": (_E["router"], "either", True),
    "Known police unit": ("Known police unit (this exact device was confirmed before)", "either", False),
    "Patrol Unit": (_E["named"], "unknown", False),
}
NAME_ONLY_FAMILIES = (_E["agency"], _E["named"])
# Identified for certain, but a kind of equipment that police use a lot and so do
# others (utilities, EMS, fire, the military): the device, not the agency.
FAMILY_ONLY = (_E["laptop"],)
KNOWN_UNIT_LABEL = "Known police unit"


def label_info(label):
    """(equipment, usually carried by, uncertain) for a firmware label."""
    return LABELS.get(label or "", ("Other (unmapped label)", "unknown", True))


def equipment(label):
    return label_info(label)[0]


def strength(tier, ev, label=None):
    """What the alert says about officers being near, kept apart from the
    signature tier: a direct police-equipment identifier is not the same as a
    network NAME (a State Police office's Wi-Fi is HIGH on the board but says
    nothing about an officer being here)."""
    eq, _, uncertain = label_info(label)
    if tier in ("QUIET", "IGNORED_FLEET", "SILENCED"):
        return "silenced"
    if ev == "echo only":
        return "indirect"            # only traffic sent to it was heard
    if eq == _E["agency"]:
        return "agency network"      # context: a site or an agency's Wi-Fi, not an officer by itself
    if eq == _E["named"]:            # "PD-R1900", "PatrolCar42": its police part is the name, even
        return "police-type name" if tier == "HIGH" else "possible"   # when its maker also matched
    if label == KNOWN_UNIT_LABEL and tier == "HIGH":
        return "known unit"          # learned from your own presses, not a police-specific signature
    if uncertain:
        return "possible"            # "Axon? (WNC)", "Motorola Solutions": the identification is the doubt
    ident = any(k in ev for k in ("address", "service", "WPS", "Remote ID")) or ev.startswith("BT name")
    if tier == "HIGH" and ident and eq in FAMILY_ONLY:
        return "equipment family"    # a Getac or Toughbook identified: police use them a lot, so do others
    if tier == "HIGH" and ident:
        return "police equipment ID"
    if tier == "HIGH" and ev == "BT company":
        return "maker code only"     # a Bluetooth company ID: the maker, not the device
    if tier == "HIGH":
        return "police-type name"    # matched on a name, not the device itself
    return "possible"


def vehicle_association(label, where):
    """Is it tied to a vehicle? From what the equipment usually is plus where it
    was. Movement is evidence that it is mobile, not that it is in a vehicle:
    the board only knows where along its own route it heard it, and a router,
    radio or laptop can be carried on foot. Only the kind of equipment (an
    in-car camera, a lights controller, a laptop dock) says "vehicle". A worn
    device (body camera, TASER) counts as an officer possibly nearby whether or
    not it moves."""
    _, carried, _ = label_info(label)
    if where == "fixed spot":
        return ("kept at a fixed spot (a station, a charging dock or a home)" if carried == "worn"
                else "fixed infrastructure")
    if carried == "building":
        return "a building's network"
    if where in ("moves", "travelled with you"):
        how = "travelled the same way as you" if where == "travelled with you" else "mobile"
        return {"worn": f"{how}: an officer on foot or in a car",
                "vehicle": f"{how}, and this kind of equipment is usually mounted in a vehicle"}.get(
            carried, f"{how}: in a vehicle or carried (movement alone doesn't show which)")
    return {"worn": "worn by an officer: on foot or in a car",
            "vehicle": "usually mounted in a vehicle (by its kind; not seen moving)",
            "either": "in a vehicle or carried", "unknown": "unknown"}[carried]


def wifi_names(ssid, frames, probes, joined, logs_joins):
    """Network names a Wi-Fi line shows the device joined / searched for.
    logs_joins: the firmware writes joined= (mark header has phone_shed=), so
    joins are taken from it alone. Older logs had no joined=: there a device
    seen sending other management frames (M) is taken to have joined its
    ssid=, which can also be just the last name it probed for."""
    frames = frames or ""
    names = set(joined.split("|")) if joined else set()
    if ssid and ("B" in frames or "R" in frames or ("M" in frames and not logs_joins)):
        names.add(ssid)
    searched = set(probes.split("|")) if probes else set()
    if ssid and frames.replace("D", "").replace("M", "") == "P":
        searched.add(ssid)
    return names, searched


def _span_m(pts, need_m):
    """Longest distance between any two of pts [(lat, lon, ...)], or 0 when it
    is certainly under need_m. Same answer as checking every pair, but the
    bounding box rules most devices out at once (the farthest pair can't be
    longer than the box's diagonal; 5% margin for the earth's curve)."""
    uniq = list({(p[0], p[1]) for p in pts})
    if len(uniq) < 2:
        return 0
    lats = [p[0] for p in uniq]
    lons = [p[1] for p in uniq]
    if dist_m(min(lats), min(lons), max(lats), max(lons)) * 1.05 < need_m:
        return 0
    return max(dist_m(a[0], a[1], b[0], b[1]) for i, a in enumerate(uniq) for b in uniq[i + 1:])


def cached(fn):
    """Read-only projections of the whole database (fixed spots, movers, the
    quiet lists, the finder ...) are kept until the next ingest: the database
    only changes there. Each caller gets its own copy, so nothing it does to
    the result reaches the cache. The copy is a pickle round trip: the same as
    a deep copy for this plain data, about 4x faster.

    One computation per key at a time: the review page asks for several of
    these at once, and after an upload every one of them is out of date - so
    callers wanting the same thing wait for the one already computing it
    rather than each repeating the same multi-second analysis."""
    @functools.wraps(fn)
    def wrapper(self, *args, **kwargs):
        key = (fn.__name__, repr(args), repr(sorted(kwargs.items())))
        while True:
            with self._cache_lock:
                stamp = (self._gen, getattr(self.vendors, "version", 0))
                hit = self._cache.get(key)
                if hit and hit[0] == stamp:
                    frozen = hit[1]
                    break
                busy = self._inflight.get(key)
                if busy is None or busy[0] != stamp:
                    done = threading.Event()
                    self._inflight[key] = (stamp, done)
                    busy = None
            if busy is not None:              # someone is computing it: wait, then look again
                busy[1].wait()
                continue
            try:
                value = fn(self, *args, **kwargs)
                frozen = pickle.dumps(value, pickle.HIGHEST_PROTOCOL)
                with self._cache_lock:
                    if len(self._cache) > 64:
                        self._cache.clear()
                    cur = self._cache.get(key)        # never replace a newer result with an older one
                    if not cur or cur[0] != (self._gen, getattr(self.vendors, "version", 0)):
                        self._cache[key] = (stamp, frozen)
            finally:                          # an error wakes the waiters too (they compute it themselves)
                with self._cache_lock:
                    if self._inflight.get(key, (None, None))[1] is done:
                        del self._inflight[key]
                done.set()
            break
        return pickle.loads(frozen)
    return wrapper


class _Grid:
    """Points bucketed into cells at least cell_m across, for "anything within
    cell_m of here?" without measuring against every point. The longitude
    cells are sized for the highest latitude given, where a degree is
    narrowest, so the 3x3 cells around a point always hold everything within
    cell_m of it - away from the poles (above ~84 degrees) and the 180th
    meridian, where it would miss some: nowhere this board drives."""
    def __init__(self, cell_m, max_abs_lat=60.0):
        self.dlat = cell_m / 111000.0
        self.dlon = cell_m / (111000.0 * max(0.05, math.cos(math.radians(min(85.0, abs(max_abs_lat) + 1.0)))))
        self.cells = {}

    def _cell(self, lat, lon):
        return int(math.floor(lat / self.dlat)), int(math.floor(lon / self.dlon))

    def add(self, lat, lon, item=None):
        self.cells.setdefault(self._cell(lat, lon), []).append((lat, lon, item))

    def near(self, lat, lon):
        ci, cj = self._cell(lat, lon)
        for i in (ci - 1, ci, ci + 1):
            for j in (cj - 1, cj, cj + 1):
                yield from self.cells.get((i, j), ())


class Store:
    def __init__(self, data_dir, vendors, log=print):
        self.data = data_dir
        self._gen = 0                     # +1 whenever the database changes (ingest)
        self._cache = {}
        self._inflight = {}               # key -> (stamp, Event): being computed right now (cached)
        self._cache_lock = threading.Lock()
        self._busy = 0                    # uploads accepted but not indexed yet (busy_enter/exit)
        self.unread = {}                  # upload file -> why it could not be indexed (see ingest)
        self._busy_cv = threading.Condition()
        # AIRWATCH_DB: keep the index on a local disk when data/ is on NFS or
        # SMB (SQLite's WAL mode needs local file locking). It is rebuilt from
        # the raw uploads whenever it is missing, so a plain Docker volume is fine.
        self.path = os.environ.get("AIRWATCH_DB") or os.path.join(data_dir, "airwatch.db")
        os.makedirs(os.path.dirname(self.path), exist_ok=True)
        self.vendors = vendors
        self.log = log
        self.lock = threading.Lock()
        self._conn_cv = threading.Condition()
        self._open = 0                    # connections open right now (db)
        self._rebuilding = False          # the index file is being replaced: db() waits
        self._rebuilt = False             # ... which happens once per run (_rebuild)
        self._mine = threading.local()    # .n: connections this thread has open (db)
        v, damaged = None, ""
        if os.path.exists(self.path):
            c = sqlite3.connect(self.path)
            try:
                v = c.execute("SELECT value FROM meta WHERE key='schema'").fetchone()
                # The first page being readable says nothing about the rest: one
                # damaged page in a table further in passed the line above and
                # stopped the start a moment later. This reads every page once
                # (a second or so per gigabyte), and what it cannot see - damage
                # that arrives later, or inside an index - is caught where the
                # index is written (_rebuild).
                bad = c.execute("PRAGMA quick_check(1)").fetchone()
                if not bad or bad[0] != "ok":
                    damaged = " ".join(str(bad[0] if bad else "no answer to the check").split())[:200]
            except sqlite3.OperationalError:
                pass
            except sqlite3.DatabaseError as e:
                # A damaged index ("file is not a database", "database disk image is
                # malformed"): this stopped the receiver at every start, with the boards
                # unable to upload, although everything in it comes from the uploads.
                # Rebuilt like a missing one. (Locked, unreadable or a disk error is an
                # OperationalError, caught above: that index may be healthy and is kept.)
                damaged = str(e)
            finally:
                c.close()
            if damaged:
                self._remove()
                log(f"index: {os.path.basename(self.path)} is damaged ({damaged}), rebuilding from the uploads")
            elif v and int(v[0]) != SCHEMA_VERSION:   # older layout: rebuild from the raw files
                self._remove()
                log(f"index: format changed (v{v[0]} -> v{SCHEMA_VERSION}), rebuilding from the uploads")
        self._create()

    def _remove(self):
        for suffix in ("", "-wal", "-shm"):       # WAL sidecars must go with it
            if os.path.exists(self.path + suffix):
                os.remove(self.path + suffix)

    def _create(self):
        """The tables, in a new file or one that has them. Its own connection,
        not db(): this also runs while db() is holding everyone else back."""
        c = sqlite3.connect(self.path, timeout=30)
        try:
            with c:
                c.execute("PRAGMA journal_mode=WAL")      # readers don't wait for an upload being indexed
                c.execute("PRAGMA synchronous=NORMAL")
                c.executescript(SCHEMA)
                c.execute("INSERT OR REPLACE INTO meta VALUES('schema', ?)", (str(SCHEMA_VERSION),))
        finally:
            c.close()

    @contextlib.contextmanager
    def db(self):
        """A connection that commits (or rolls back) and is always closed.

        A thread that has one open already is let in while the index is being
        replaced: the Journal used to keep its connection while it asked
        fixed() and moves(), each with one of their own, and held back here it
        never closed the first - the rebuild waited for it, it waited for the
        rebuild, and every page and upload waited behind both until the rebuild
        gave up. Nothing asks for a second one any more (see _summarise()),
        but one that did must still not stall everything."""
        depth = getattr(self._mine, "n", 0)
        with self._conn_cv:
            if not depth:
                self._conn_cv.wait_for(lambda: not self._rebuilding)
            self._open += 1
        self._mine.n = depth + 1
        try:
            c = sqlite3.connect(self.path, timeout=30)
            c.row_factory = sqlite3.Row
            try:
                with c:
                    yield c
            finally:
                c.close()
        finally:
            self._mine.n = depth
            with self._conn_cv:
                self._open -= 1
                self._conn_cv.notify_all()

    @staticmethod
    def _is_damage(e):
        """SQLite saying the file itself is broken ("database disk image is
        malformed", "file is not a database"). Exactly this class: locked, full
        or a disk error is an OperationalError and a broken rule an
        IntegrityError - both are kinds of DatabaseError, and after either the
        index may be healthy and is kept."""
        return type(e) is sqlite3.DatabaseError

    REBUILD_WAIT_S = 30                       # how long a rebuild waits for the readers to finish

    def _rebuild(self, why):
        """The index turned out damaged while running: a new one from the
        uploads, as at a start. Once per run - a disk that damages the new one
        too is not mended by building a third - and True when it was done now.
        The old file goes only when no connection is left on it: one closing
        afterwards would tidy away the write-ahead file by its name, which by
        then is the new index's. So if one is still open after the wait, the
        file stays and so does the damage, for the next upload or start to
        try again (None: not done, and not counted as this run's one go)."""
        with self.lock:                       # nothing is being written
            if self._rebuilt:
                return False
            with self._conn_cv:
                self._rebuilding = True       # nobody new comes in; those inside finish
                # (a connection of this thread's own would never close while it waits here)
                free = self._conn_cv.wait_for(lambda: self._open <= getattr(self._mine, "n", 0), self.REBUILD_WAIT_S)
                if not free or self._open:
                    self._rebuilding = False
                    self._conn_cv.notify_all()
                    self.log(f"index: {os.path.basename(self.path)} is damaged ({why}) but still being read: "
                             "left as it is, to be rebuilt at the next upload or start")
                    return None
            self._rebuilt = True
            try:
                self.log(f"index: {os.path.basename(self.path)} is damaged ({why}), rebuilding from the uploads")
                self._remove()
                self._create()
            except (OSError, sqlite3.Error) as e:
                self.log(f"index: could not rebuild it: {type(e).__name__}: {e}")
            finally:
                with self._conn_cv:
                    self._rebuilding = False
                    self._conn_cv.notify_all()
        with self._cache_lock:                # every cached answer came from the old one
            self._gen += 1
        n = sum(self.ingest(path) for path in self._uploads())
        self.log(f"index: rebuilt from {n} upload file(s)")
        return True

    # ---------------- when a drive was ----------------
    @cached
    def _drive_spans(self):
        """({drive: (first, last) clock time}, {drive: upload time}), in seconds
        since 1970. The second is only for the cars no record of which has a time,
        and only for the drives their upload files are named after (the drive the
        board was on when it sent them): the one clock there is then."""
        spans, uploaded = {}, {}

        def add(drive, a, b):
            a, b = (b if a is None else a), (a if b is None else b)     # whichever end reads
            if drive is not None and a is not None:
                old = spans.get(drive, (a, b))
                spans[drive] = (min(old[0], a), max(old[1], b))
        with self.db() as c:
            for r in c.execute("SELECT drive, MIN(time), MAX(time) FROM (SELECT drive, time FROM marks "
                               "UNION ALL SELECT drive, time FROM alerts) "
                               # whole times only: a cut one would be the MIN or MAX and lose the real one
                               "WHERE time LIKE '____-__-__T__:__:__Z' GROUP BY drive"):
                add(r[0], _epoch(r[1]), _epoch(r[2]))
            for r in c.execute("SELECT drive, MIN(t0 + start), MAX(t0 + start) FROM seen "
                               "WHERE t0 IS NOT NULL GROUP BY drive"):
                add(r[0], r[1], r[2])
            paths = [r[0] for r in c.execute("SELECT path FROM files")]
        dated = {d // CAR_SPAN for d in spans}
        for path in paths:
            m = re.search(r"_drive(\d+)_", os.path.basename(path))
            if not m or int(m.group(1)) // CAR_SPAN in dated:
                continue
            try:
                t = datetime.datetime.strptime(self._file_time(path)[:14], "%Y%m%d%H%M%S")
            except ValueError:
                continue
            t, drive = t.replace(tzinfo=_LOCAL_TZ).timestamp(), int(m.group(1))
            uploaded[drive] = min(t, uploaded.get(drive, t))
        return spans, uploaded

    def drive_when(self):
        """A function, drive -> (first, last) time it counts as (drive_stand_in).
        Ask for it before opening a connection of your own."""
        spans, uploaded = self._drive_spans()
        known = {}

        def carried(drive):
            """When a drive of a car that never had the time arrived. A file holds
            every drive not yet sent and is named after the last of them or a later
            one: the lowest name at or above this drive, else the car's highest."""
            named = [d for d in uploaded if d // CAR_SPAN == drive // CAR_SPAN]
            if not named:
                return float("inf")
            return uploaded[min((d for d in named if d >= drive), default=max(named))]

        def when(drive):
            if drive not in known:
                t = carried(drive)
                known[drive] = drive_stand_in(spans, drive) or (t, t)
            return known[drive]
        return when

    # ---------------- ingest ----------------
    @staticmethod
    def _file_time(path):
        """When a file was written, from its name: uploads are <date>/<HHMMSS>_...,
        review notes notes/<YYYYmmdd-HHMMSS-...>_review_marks.log. Replaying in
        this order keeps the newest correction of a mark the one that counts."""
        folder, name = os.path.basename(os.path.dirname(path)), os.path.basename(path)
        m = re.match(r"(\d{8})-(\d{6})", name)
        if m:
            return m.group(1) + m.group(2) + name
        if re.fullmatch(r"\d{4}-\d{2}-\d{2}", folder):
            return folder.replace("-", "") + name[:6] + name
        return "0" + name

    # An upload is acknowledged to the board before it is indexed; the quiet
    # list the board asks for next waits for that indexing (wait_idle), so it
    # includes the drive just uploaded.
    def busy_enter(self):
        with self._busy_cv:
            self._busy += 1

    def busy_exit(self):
        with self._busy_cv:
            self._busy = max(0, self._busy - 1)
            self._busy_cv.notify_all()

    def wait_idle(self, timeout):
        """True when nothing is waiting to be indexed (waits up to timeout s)."""
        with self._busy_cv:
            return self._busy_cv.wait_for(lambda: self._busy == 0, timeout)

    @property
    def generation(self):
        with self._cache_lock:
            return (self._gen, getattr(self.vendors, "version", 0))

    def _uploads(self):
        return sorted(glob.glob(os.path.join(self.data, "*", "*.log")), key=self._file_time)

    def ingest_all(self):
        n = 0
        for path in self._uploads():
            n += self.ingest(path)             # never raises: one unreadable file must not stop the start
        if n:
            self.log(f"index: read {n} new upload file(s)")
        try:
            with self.lock, self.db() as c:      # an index built before the repair existed
                fixed = self.repair_quiet_labels(c)
        except sqlite3.DatabaseError as e:
            # Damage the check at the start did not see, on a page this reads:
            # it used to end the start here, at every start. The new index
            # needs no repair (each file's labels were put right as it was read);
            # if it could not be made, the receiver still runs and takes uploads.
            if not self._is_damage(e):
                raise
            fixed = 0
            if self._rebuild(str(e)) is False:
                self.log(f"index: still damaged after rebuilding it ({e}): is the disk it is on failing?")
        if fixed:
            self.log(f"index: {fixed} quiet alert(s) given their own label back (was \"{QUIET_PLACEHOLDER}\")")
        if fixed:
            with self._cache_lock:
                self._gen += 1

    def _forget(self, mark_where, args, alerts_where, notes_where, nargs, emptied):
        with self.lock, self.db() as c:
            ids = [r[0] for r in c.execute(f"SELECT id FROM marks WHERE {mark_where}", args)]
            n = 0
            for i in range(0, len(ids), 500):
                part = ids[i:i + 500]
                q = ",".join("?" * len(part))
                n += c.execute(f"DELETE FROM lines WHERE mark_id IN ({q})", part).rowcount
                n += c.execute(f"DELETE FROM marks WHERE id IN ({q})", part).rowcount
            if alerts_where:
                n += c.execute(f"DELETE FROM alerts WHERE {alerts_where}", args).rowcount
                n += c.execute(f"DELETE FROM seen WHERE {alerts_where}", args).rowcount   # a whole drive: its full record
                c.execute(f"DELETE FROM seen_track WHERE {alerts_where}", args)
            n += c.execute(f"DELETE FROM notes WHERE {notes_where}", nargs).rowcount
            # a file the deletion left empty was removed: no longer counted as read
            c.executemany("DELETE FROM files WHERE path = ?", [(p,) for p in emptied])
        with self._cache_lock:
            self._gen += 1
        return n

    def forget_drive(self, drive, emptied=()):
        """A drive deleted from the review page (its records were moved out of the
        logs): its marks with their lines, its alerts and notes leave the index.
        Returns how many rows went."""
        return self._forget("drive = ?", (drive,), "drive = ?", "drive = ?", (drive,), emptied)

    def forget_mark(self, drive, mark, uptime=None, emptied=()):
        """One mark deleted from the review page: it, its lines and its notes."""
        if uptime is None:
            # the press only: a 3-minute sample has numbers of its own, and one with
            # the same number stayed in the logs while its row was deleted here
            return self._forget("drive = ? AND mark = ? AND saw IS NOT 'AUTO'", (drive, mark), None,
                                "drive = ? AND mark = ?", (drive, mark), emptied)
        return self._forget("drive = ? AND mark = ? AND uptime = ?", (drive, mark, uptime), None,
                            "drive = ? AND mark = ?", (drive, mark), emptied)

    def repair_quiet_labels(self, c):
        """Rows the board labelled QUIET_PLACEHOLDER: the device's own newest label
        from its alerts and its ALERT / EARLIER lines in marks that were not quiet.
        Returns how many rows changed. The raw text keeps what the board wrote."""
        rows = [("alerts", r["id"], r["mac"]) for r in
                c.execute("SELECT id, mac FROM alerts WHERE label = ?", (QUIET_PLACEHOLDER,))]
        rows += [("lines", r["id"], r["mac"]) for r in
                 c.execute("SELECT id, mac FROM lines WHERE label = ? AND kind IN ('ALERT','EARLIER')",
                           (QUIET_PLACEHOLDER,))]
        if not rows:
            return 0
        macs = sorted({m for _t, _i, m in rows})
        real = {}                                 # mac -> (time, label), newest wins
        for i in range(0, len(macs), 400):
            part = macs[i:i + 400]
            q = ",".join("?" * len(part))
            for r in c.execute(
                    f"SELECT mac, label, time FROM alerts WHERE mac IN ({q}) AND tier IN ('HIGH','LOW','ECHO') "
                    f"AND label IS NOT NULL AND label NOT IN ('', ?, 'LE site') "
                    f"UNION ALL SELECT l.mac, l.label, m.time FROM lines l JOIN marks m ON m.id = l.mark_id "
                    f"WHERE l.mac IN ({q}) AND l.kind IN ('ALERT','EARLIER') AND l.tier IN ('HIGH','LOW','ECHO') "
                    f"AND l.label IS NOT NULL AND l.label NOT IN ('', ?, 'LE site')",
                    (*part, QUIET_PLACEHOLDER, *part, QUIET_PLACEHOLDER)):
                t = r["time"] or ""
                if r["mac"] not in real or t >= real[r["mac"]][0]:
                    real[r["mac"]] = (t, r["label"])
        n = 0
        for table, rid, mac in rows:
            if mac in real:
                c.execute(f"UPDATE {table} SET label = ? WHERE id = ?", (real[mac][1], rid))
                n += 1
        return n

    def ingest(self, path):
        """Reads one upload file into the index. Returns 1 if it was new. A file
        that cannot be read is logged and listed in self.unread (the board has
        already deleted its copy, so this must be seen), and is tried again at
        the next start: the file itself is kept either way. If it is the index
        that is damaged, not the file, the index is rebuilt and the file read
        again: it used to be acknowledged to the board and left out, with
        every later one."""
        try:
            try:
                n = self._ingest(path)
            except sqlite3.DatabaseError as e:
                if not self._is_damage(e):
                    raise
                # True: this file went in with all the others, and the line
                # below finds it there. False: someone else rebuilt it, perhaps
                # just now and before this file was on the list - once more.
                self._rebuild(str(e))
                n = self._ingest(path)
        except Exception as e:
            first = path not in self.unread
            self.unread[path] = f"{type(e).__name__}: {e}"
            if first:
                self.log(f"index: could not read {path}: {self.unread[path]}")
                with self._cache_lock:        # the summary names it
                    self._gen += 1
            return 0
        self.unread.pop(path, None)
        return n

    def _ingest(self, path):
        name = os.path.basename(path)
        kind = ("marks" if "_marks" in name else "alerts" if "_alerts" in name
                else "samples" if "_samples" in name else "seen" if "_seen" in name else None)
        if not kind:
            return 0
        with self.lock, self.db() as c:
            if c.execute("SELECT 1 FROM files WHERE path=?", (path,)).fetchone():
                return 0
            with open(path, encoding="utf-8", errors="replace") as f:
                text = f.read()
            if kind == "seen":
                # A progress line (ongoing) is replaced by a later, longer one for the same stay.
                rows = []
                for r in logparse.parse_seen(text):
                    r = dict(r, probes="|".join(r["probes"]) if r["probes"] else None,
                             joined="|".join(r["joined"]) if r["joined"] else None,
                             hidden=int(r["hidden"]), phone=int(r["phone"]),
                             ongoing=int(r["ongoing"]), cut=int(r["cut"]))
                    rows.append(tuple(r[k] for k in SEEN_COLS))
                cols = ",".join(SEEN_COLS)
                upd = ",".join(f"{k}=excluded.{k}" for k in SEEN_COLS if k not in ("drive", "kind", "mac", "start"))
                c.executemany(f"INSERT INTO seen({cols}) VALUES({','.join('?' * len(SEEN_COLS))}) "
                              f"ON CONFLICT(drive, kind, mac, start) DO UPDATE SET {upd} "
                              f"WHERE excluded.dur >= seen.dur", rows)
                for part in _parts(sorted({r[0] for r in rows})):          # where these drives went (seen_track)
                    c.execute(SEEN_TRACK_FILL.format(f" AND drive IN ({_qs(part)})"), part * 2)
            elif kind in ("marks", "samples"):
                marks, notes = logparse.parse_marks(text)
                for m in marks:
                    cur = c.execute(
                        "INSERT OR IGNORE INTO marks(drive,mark,saw,type,uptime,heard,time,lat,lon,mph,"
                        "alerting,lead,last_alert,followup_of,header) VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)",
                        (m["drive"], m["mark"], m["saw"], m["type"], m["uptime"], m["heard"], m["time"],
                         m["lat"], m["lon"], m["mph"], m["alerting"], m["lead"], m["last_alert"],
                         m["followup_of"], m["header"]))
                    if cur.rowcount == 0:      # same mark uploaded twice
                        continue
                    mid = cur.lastrowid
                    bad_ie = bad_ie_trailer(m["header"])
                    c.executemany(
                        "INSERT INTO lines(mark_id,kind,mac,rssi,best,ch,ssid,name,cid,svc,wps,vie,frames,peer,"
                        "secs,first_ms,addr,adv,alerted,tier,src,label,why,at_lat,at_lon,at_mph,ago_ms,tl,"
                        "from_lat,from_lon,to_lat,to_lon,probes,joined,fp,net,apch,hidden,raw,beeped,shown) "
                        "VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)",
                        [(mid, l["kind"], l["mac"], l["rssi"], l["best"], l["ch"], l["ssid"], l["name"],
                          l["cid"], l["svc"], l["wps"], l["vie"], l["frames"], l["peer"], l["secs"],
                          l["first_ms"], l["addr"], l["adv"], l["alerted"], l["tier"], l["src"], l["label"],
                          l["why"], l["at_lat"], l["at_lon"], l["at_mph"], l["ago_ms"],
                          json.dumps(l["tl"]) if l["tl"] else None, *l["from"], *l["to"],
                          "|".join(l["probes"]) if l["probes"] else None,
                          "|".join(l["joined"]) if l["joined"] else None,
                          None if bad_ie else l["fp"], l["net"], l["apch"],
                          0 if bad_ie else int(l["hidden"]), l["raw"],
                          None if l["beeped"] is None else int(l["beeped"]),
                          None if l["shown"] is None else int(l["shown"]))
                         for l in m["lines"]])
                c.executemany("INSERT OR IGNORE INTO notes(drive,mark,saw,text,raw,src,line) VALUES(?,?,?,?,?,?,?)",
                              [(n["drive"], n["mark"], n["saw"], n["text"], n["raw"], path, n["line"])
                               for n in notes])
            else:
                c.executemany(
                    # REPLACE: an alert journaled again (it came back, or rose to HIGH) keeps its latest line
                    "INSERT OR REPLACE INTO alerts(drive,up,time,tier,src,mac,best,ch,dur,seen,label,ssid,"
                    "lat,lon,mph,muted,ongoing,ended,why,tl,from_lat,from_lon,to_lat,to_lon,moved,cluster,asked,wps,raw,"
                    "hushed,sound_off) VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)",
                    [(a["drive"], a["up"], a["time"], a["tier"], a["src"], a["mac"], a["best"], a["ch"],
                      a["dur"], a["seen"], a["label"], a["ssid"], a["lat"], a["lon"], a["mph"],
                      int(a["muted"]), a["ongoing"], a["ended"], a["why"],
                      json.dumps(a["tl"]) if a["tl"] else None, *a["from"], *a["to"], a["moved"],
                      int(a["cluster"]), a["asked"], a["wps"], a["raw"], int(a["hushed"]), int(a["sound_off"]))
                     for a in logparse.parse_alerts(text)])
            c.execute("INSERT INTO files VALUES(?,?,?,?)", (path, kind, os.path.getsize(path), time.time()))
            self.repair_quiet_labels(c)       # this upload's quiet rows, or older ones it now has a label for
        with self._cache_lock:            # cached projections are out of date
            self._gen += 1
        return 1

    # ---------------- helpers ----------------
    def _saw(self, c):
        """Effective answer per (drive, mark): the latest note that set saw= wins."""
        out = {}
        for r in c.execute("SELECT drive, mark, saw FROM notes WHERE saw IS NOT NULL AND saw != '' ORDER BY rowid"):
            out[(r["drive"], r["mark"])] = r["saw"]
        return out

    def _kind(self, saw, typ):
        return KINDS.get((saw, typ), "unknown")

    def vendor(self, mac, cid=None, adv=None):
        v = self.vendors.for_mac(mac)
        if cid:
            name = self.vendors.for_cid(cid)
            if name:
                v = (v + " · " if v and v != "(random)" else "") + name
        kind = ble_ms_device(adv) if cid and cid.upper() == "0006" else ""
        if kind:
            v = (v + " · " if v and v != "(random)" else "") + kind
        return v

    def _marks(self, c, samples=False):
        """Marks in drive order. Background samples (saw=AUTO) only when asked."""
        saw = self._saw(c)
        rows = []
        q = "SELECT * FROM marks" + ("" if samples else " WHERE saw IS NOT 'AUTO'") + " ORDER BY drive, mark"
        for r in c.execute(q):
            d = dict(r)
            # a correction is for a mark; a background sample with the same number is not it
            d["saw_effective"] = d["saw"] if d["saw"] == "AUTO" else saw.get((d["drive"], d["mark"]), d["saw"])
            d["kind"] = self._kind(d["saw_effective"], d["type"])
            rows.append(d)
        return rows

    # ---------------- pages ----------------
    def summary(self):
        with self.db() as c:
            marks = self._marks(c)
            counts = {}
            for m in marks:
                counts[m["kind"]] = counts.get(m["kind"], 0) + 1
            return {
                "marks": len(marks), "by_kind": counts,
                "alerts": c.execute(f"SELECT COUNT(*) FROM alerts WHERE tier IN {BEEP_SQL}").fetchone()[0],
                "drives": c.execute("SELECT COUNT(DISTINCT drive) FROM (SELECT drive FROM marks "
                                    "UNION SELECT drive FROM alerts)").fetchone()[0],
                "files": c.execute("SELECT COUNT(*) FROM files").fetchone()[0],
                "samples": c.execute("SELECT COUNT(*) FROM marks WHERE saw='AUTO'").fetchone()[0],
                "vendors_loaded": bool(self.vendors.mac),
                # uploads saved but not in the index (name only: the folder is the server's business)
                "unread": sorted(os.path.basename(p) for p in self.unread),
            }

    # A helper board's capture over a drive is incomplete (the review page says so,
    # and the drive is not read as full coverage) past any of these.
    HELPER_DOWN_S = 10          # gone or not listening, once it had been heard
    HELPER_LOSS = 0.005         # share of its items lost on the way (link busy, damaged frames)

    @staticmethod
    def _times(n):
        return "once" if n == 1 else f"{n} times"

    @staticmethod
    def _helper_verdict(h, name):
        """Reasons a helper's capture over a drive was incomplete (empty: complete)."""
        why = []
        if h.get("missing"):
            return [f"{name} never connected (it did on the drives before)"]
        if h["setup"] != "ok":
            why.append(f"{name} setup failed ({h['setup']})")
        if h["down_s"] >= Store.HELPER_DOWN_S:
            why.append(f"{name} gone or not listening {h['down_s']} s (gone {Store._times(h['gone'])})")
        total = h["sent"] + h["lost"] + h["bad"]
        if total and (h["lost"] + h["bad"]) / total >= Store.HELPER_LOSS:
            why.append(f"{name} lost {100 * (h['lost'] + h['bad']) / total:.1f}% of what it heard on the way")
        if h.get("chfail"):
            why.append(f"{name} could not tune to channel{'s' if ',' in h.get('chfail_ch', '') else ''} "
                       f"{h.get('chfail_ch') or '?'} ({Store._times(h['chfail'])}): those were not covered then")
        return why

    @staticmethod
    def _partial(e):
        """Items that reached matching only in part (not missing coverage): what was cut and how much was read."""
        out = []
        bt, c5 = e.get("bt") or {}, e.get("c5") or {}
        if bt.get("cut"):
            out.append(f"{bt['cut']} Bluetooth advert{'s' if bt['cut'] > 1 else ''} longer than 255 bytes: only the "
                       f"first 255 bytes were checked (the rest never reached the main board)")
        if c5.get("cut"):
            out.append(f"{c5['cut']} 5 GHz frame{'s' if c5['cut'] > 1 else ''} over the link's limit: only the part "
                       f"that fits (header and the first 1,028 bytes of details) was checked")
        if e.get("ie_over"):
            out.append(f"{e['ie_over']} Wi-Fi frame{'s' if e['ie_over'] > 1 else ''} on the main board too long to "
                       f"read whole: only the first part was checked")
        return out

    @cached
    def fleet_names(self):
        """Every network name in the logs that the board's fleet rules silence (as
        Fire / EMS / transit / school), with the rule that caught it: the devices
        that broadcast it, on how many drives, their makers, whether the board
        actually silenced an alert for it, and whether the fleet word runs on into
        more letters ("TRANSITION": maybe not a fleet). Police names in the same
        network name win, so they never appear here."""
        per = {}
        with self.db() as c:
            silenced = {r["mac"] for r in c.execute(
                "SELECT DISTINCT mac FROM lines WHERE alerted = 'IGNORED_FLEET' OR tier = 'IGNORED_FLEET' "
                "UNION SELECT DISTINCT mac FROM alerts WHERE ended = 'fleet' OR tier = 'IGNORED_FLEET'")}
            # names a device broadcast itself (beacon B / probe answer R): what the board checks
            for r in c.execute("SELECT l.ssid, l.mac, l.frames, m.drive, m.time FROM lines l "
                               "JOIN marks m ON m.id = l.mark_id WHERE l.kind = 'WIFI' AND l.ssid IS NOT NULL "
                               "AND l.ssid != '' AND (l.frames LIKE '%B%' OR l.frames LIKE '%R%')"):
                verdict, rule = fleet.decide(r["ssid"])
                if verdict != "fleet":
                    continue
                e = per.setdefault(r["ssid"], {"name": r["ssid"], "rule": rule, "macs": set(), "drives": set(),
                                               "last": None})
                e["macs"].add(r["mac"])
                e["drives"].add(r["drive"])
                if r["time"] and (e["last"] is None or r["time"] > e["last"]):
                    e["last"] = r["time"]
        out = []
        for e in per.values():
            vendors = sorted({self.vendor(m) for m in e["macs"]} - {"", "(random)"})
            out.append({"name": e["name"], "rule": e["rule"], "devices": len(e["macs"]), "drives": len(e["drives"]),
                        "last": e["last"], "silenced": bool(e["macs"] & silenced),
                        "word_continues": fleet.word_continues(e["name"], e["rule"]),
                        "vendors": vendors[:3],
                        "police_maker": any(h in v.upper() for v in vendors for h in POLICE_HINTS)})
        out.sort(key=lambda e: (not e["silenced"], not e["word_continues"], -e["drives"], e["name"]))
        return out[:300]

    def drops(self, drive=None):
        """The newest 30 drives of each car (the Board tab), from _drops_all().
        drive: that one drive's row (or none), however old it is. The drive page
        and the MCP server looked a drive up in the Board tab's list, so a drive
        older than the newest 30 showed no capture health at all: a miss on a
        drive where Bluetooth never started read as a gap in the signatures."""
        if drive is not None:
            return [e for e in self._drops_all() if e["drive"] == drive]
        rows = {}
        for e in self._drops_all():
            rows.setdefault(e["drive"] // CAR_SPAN, []).append(e)
        return [e for car in sorted(rows, reverse=True) for e in rows[car][:30]]

    @cached
    def _drops_all(self):
        """Per drive, the highest drop counters any mark or sample header
        reported (they count up from power-on): target frames lost (drops,
        ble_drops) and background observations lost (obs_dropped). Three-board
        build: each helper's capture over the drive (bt_* / c5_*, which the main
        board adds up), and whether it was complete."""
        per = {}
        with self.db() as c:
            for r in c.execute("SELECT drive, header FROM marks"):
                d = logparse.kv(r["header"] or "")
                e = per.setdefault(r["drive"], {"drive": r["drive"], "drops": 0, "ble_drops": 0, "obs_dropped": 0,
                                                "phone_shed": 0, "ie_over": 0, "evicted": 0, "recent_evicted": 0,
                                                "seen_lost": 0, "queues": {}, "health": False,
                                                "ble": None, "ble_ext": 0, "ble_coded": 0, "loop_stack": None})
                if d.get("ble"):                 # newer firmware: was Bluetooth running at all?
                    e["health"] = True
                    if e["ble"] != "off":        # any mark with it off flags the drive
                        e["ble"] = d["ble"]
                for k in ("drops", "ble_drops", "obs_dropped", "phone_shed", "ie_over", "evicted", "recent_evicted",
                          "seen_lost", "ble_ext", "ble_coded"):
                    try:
                        e[k] = max(e[k], int(d.get(k, 0)))
                    except ValueError:
                        pass
                # the main task's lowest free stack since power-on (it only goes down)
                if d.get("loop_stack", "").isdigit():
                    left = int(d["loop_stack"])
                    e["loop_stack"] = left if e["loop_stack"] is None else min(e["loop_stack"], left)
                # the helpers (they count up over the drive too; "setup" keeps any failure)
                for tag in ("bt", "c5"):
                    if f"{tag}_sent" not in d:
                        continue
                    e["health"] = True
                    h = e.setdefault(tag, {"heard": 0, "sent": 0, "lost": 0, "cut": 0, "down_s": 0, "gone": 0,
                                           "bad": 0, "setup": "ok", "chfail": 0, "chfail_ch": ""})
                    for k in ("heard", "sent", "lost", "cut", "down_s", "gone", "bad", "chfail"):
                        try:
                            h[k] = max(h[k], int(d.get(f"{tag}_{k}", 0)))
                        except ValueError:
                            pass
                    if d.get(f"{tag}_setup", "ok") != "ok":
                        h["setup"] = d[f"{tag}_setup"]
                    chs = d.get(f"{tag}_chfail_ch", "-")
                    if chs not in ("", "-"):           # the channels it could not tune to, over the drive
                        h["chfail_ch"] = ",".join(sorted(set(filter(None, (h["chfail_ch"] + "," + chs).split(","))),
                                                         key=lambda x: int(x) if x.isdigit() else 999))
                # the main board's own Wi-Fi listening: re-arms after silence, and any that failed
                if "wifi_rearms" in d:
                    e["health"] = True
                    w = e.setdefault("wifi", {"rearms": 0, "rearm_fail": 0, "rearm_step": "ok", "ch_err": 0})
                    for k in ("rearms", "rearm_fail", "ch_err"):
                        try:
                            w[k] = max(w[k], int(d.get(f"wifi_{k}", 0)))
                        except ValueError:
                            pass
                    if d.get("wifi_rearm_step", "ok") != "ok":
                        w["rearm_step"] = d["wifi_rearm_step"]
                # queue peaks "used/size" (capture health, newer firmware)
                for q in ("q_ie", "q_hdr", "q_ble"):
                    m = re.fullmatch(r"(\d+)/(\d+)", d.get(q, ""))
                    if m:
                        e["health"] = True
                        used, size = int(m.group(1)), int(m.group(2))
                        if used >= e["queues"].get(q, (0, size))[0]:
                            e["queues"][q] = (used, size)
        # a helper that was there on the same car's drives just before, but not on this one
        by_car = {}
        for n in sorted(per):
            by_car.setdefault(n // CAR_SPAN, []).append(n)
        for drives in by_car.values():
            for i, n in enumerate(drives):
                for tag in ("bt", "c5"):
                    if tag not in per[n] and any(tag in per[m] and not per[m][tag].get("missing")
                                                 for m in drives[max(0, i - 3):i]):
                        per[n][tag] = {"heard": 0, "sent": 0, "lost": 0, "cut": 0, "down_s": 0, "gone": 0,
                                       "bad": 0, "setup": "ok", "missing": True}
        out = []
        for e in per.values():
            if not (e["drops"] or e["ble_drops"] or e["obs_dropped"] or e["health"] or "bt" in e or "c5" in e):
                continue
            why = []
            w = e.get("wifi")
            if w and w["rearm_fail"]:
                why.append(f"main board's Wi-Fi listening went silent and could not be fully restarted "
                           f"({self._times(w['rearm_fail'])}; {w['rearm_step']} failed)")
            for tag, name in (("bt", "Bluetooth board"), ("c5", "5 GHz board")):
                if tag in e:
                    e[tag]["incomplete"] = self._helper_verdict(e[tag], name)
                    why += e[tag]["incomplete"]
            e["incomplete"] = why
            e["partial"] = self._partial(e)
            # the fullest queue, as a share of its size: near 100% = frames were about to be lost
            worst = max(e["queues"].items(), key=lambda kv: kv[1][0] / max(kv[1][1], 1), default=None)
            e["queue_peak"] = (f"{ {'q_ie': 'details', 'q_hdr': 'headers', 'q_ble': 'Bluetooth'}[worst[0]]} "
                               f"{worst[1][0]}/{worst[1][1]}") if worst else None
            e["queue_full"] = bool(worst and worst[1][0] >= worst[1][1])
            del e["queues"]
            out.append(e)
        out.sort(key=lambda e: -e["drive"])
        return out                               # every drive, newest first: drops() shows 30 of each car

    def marks(self):
        """Every mark, newest first by time: by drive number all of a second car's came above the first's."""
        when = self.drive_when()
        with self.db() as c:
            out = []
            alerts, notes = {}, {}
            for l in c.execute(f"SELECT mark_id, kind, mac, tier, label, ssid, rssi, best, beeped, {SHOWN_SQL} AS was_shown "
                               "FROM lines WHERE kind IN ('ALERT','EARLIER') ORDER BY kind, best DESC"):
                d = dict(l)
                # (a QUIET or silenced line says by its tier why it was not an alert: neither flag)
                alert, shown, beeped = d["tier"] in ALERT_TIERS, d.pop("was_shown"), d.pop("beeped")
                d["tracked_only"] = alert and not shown          # matched, not announced yet: never shown or heard
                d["unheard"] = alert and bool(shown) and beeped == 0   # on the screen, no sound
                alerts.setdefault(d.pop("mark_id"), []).append(d)
            for n in c.execute("SELECT drive, mark, saw, text FROM notes ORDER BY rowid"):
                notes.setdefault((n["drive"], n["mark"]), []).append({"saw": n["saw"], "text": n["text"]})
            for m in sorted(self._marks(c), reverse=True,
                            key=lambda m: newest_key(when, m["time"], m["drive"], m["mark"])):
                m.pop("header", None)
                m["alert_lines"] = alerts.get(m["id"], [])
                m["notes"] = notes.get((m["drive"], m["mark"]), [])
                out.append(m)
            return out

    def mark(self, mark_id):
        with self.db() as c:
            m = c.execute("SELECT * FROM marks WHERE id=?", (mark_id,)).fetchone()
            if not m:
                return None
            m = dict(m)
            # a correction is for a mark: the background sample with the same number in
            # that drive (they count separately) was shown as the corrected police press
            saw = m["saw"] if m["saw"] == "AUTO" else self._saw(c).get((m["drive"], m["mark"]), m["saw"])
            m["saw_effective"], m["kind"] = saw, self._kind(saw, m["type"])
            # how often each transmitter was heard in other marks: rare = interesting
            seen_elsewhere = {r["mac"]: r["n"] for r in c.execute(
                "SELECT mac, COUNT(DISTINCT mark_id) AS n FROM lines WHERE kind IN ('WIFI','BLE') "
                "AND mac IN (SELECT mac FROM lines WHERE mark_id=?) AND mark_id != ? GROUP BY mac",
                (mark_id, mark_id))}
            lines = []
            for l in c.execute(f"SELECT *, {SHOWN_SQL} AS was_shown FROM lines WHERE mark_id=? "
                               "ORDER BY kind IN ('ALERT','EARLIER') DESC, COALESCE(best, rssi) DESC", (mark_id,)):
                l = _decode(dict(l))
                l["vendor"] = self.vendor(l["mac"], l["cid"], l["adv"])
                l["ms_device"] = ble_ms_device(l["adv"]) if (l["cid"] or "").upper() == "0006" else ""
                l["elsewhere"] = seen_elsewhere.get(l["mac"], 0)
                # clock times from the mark's GPS time: first heard / last heard
                l["first_at"] = iso_minus(m["time"], l["first_ms"])
                l["since_start"] = since_start(l["first_ms"], m["uptime"])   # came with you
                l["last_at"] = iso_minus(m["time"], l["ago_ms"])
                alert, shown = l["kind"] in ("ALERT", "EARLIER") and l["tier"] in ALERT_TIERS, l.pop("was_shown")
                l["tracked_only"] = alert and not shown
                l["unheard"] = alert and bool(shown) and l["beeped"] == 0
                l.pop("raw", None)
                lines.append(l)
            m["lines"] = lines
            m["notes"] = [dict(n) for n in c.execute(
                "SELECT saw, text FROM notes WHERE drive=? AND mark=? ORDER BY rowid", (m["drive"], m["mark"]))]
            if m["saw"] == "AUTO":
                m["notes"] = []                   # those are the notes of the mark with this number
            self._mark_context(c, m, lines)
            return m

    def _mark_context(self, c, m, lines, same_spot_m=300, far_m=1609):
        """Adds to each line of one mark (review only, nothing reaches the board):
        pn = [police, nothing] encounters it was heard at on other drives;
        names = the same for each network name it broadcast / searched for;
        spot = heard on another drive at this same spot (a house, a parked car)
               or at least far_m (a mile) away (it moves: a line is placed where the
               mark was, and a strong router carries over half a mile);
        aps = access points that broadcast a name it searched for;
        home = home / store gear by maker or name;
        consumer = a phone / earbuds / speaker on Bluetooth (CONSUMER_BLE_CIDS);
        sibling_of = the named network of the same router, for a hidden one."""
        here = (m["lat"], m["lon"]) if m["lat"] is not None else None
        logs_joins = "phone_shed=" in (m["header"] or "")
        marks = {r["id"]: r for r in self._marks(c)}
        police = {i for i, r in marks.items() if r["saw_effective"] == "POLICE"}
        nothing = {i for i, r in marks.items() if r["saw_effective"] == "NOTHING"}
        same_drive = {i for i, r in marks.items() if r["drive"] == m["drive"]}   # follow-ups would double count
        enc = encounters(marks.values())                                       # quick presses: one sighting
        pn = lambda ids: [len({enc[i] for i in (ids - same_drive) & police}),
                          len({enc[i] for i in (ids - same_drive) & nothing})]
        heard = [l for l in lines if l["kind"] in ("WIFI", "BLE") and l["mac"]]
        macs = sorted({l["mac"] for l in heard})
        if not macs:
            return
        q = ",".join("?" * len(macs))
        by_mac = {}
        for r in c.execute(f"SELECT DISTINCT mac, mark_id FROM lines WHERE mac IN ({q})", macs):
            if r["mark_id"] != m["id"]:
                by_mac.setdefault(r["mac"], set()).add(r["mark_id"])
        # network names: what each line broadcast or searched for
        own = {}
        for l in heard:
            if l["kind"] == "WIFI":
                probes = "|".join(l["probes"]) if isinstance(l["probes"], list) else l["probes"]
                joined = "|".join(l["joined"]) if isinstance(l["joined"], list) else l["joined"]
                nm, sr = wifi_names(l["ssid"], l["frames"], probes, joined, logs_joins)
                own[l["id"]] = (nm, sr)
        names = set().union(*[a | b for a, b in own.values()]) if own else set()
        by_name, aps = {}, {}
        if names:
            for r in c.execute("SELECT l.mark_id, l.mac, l.ssid, l.frames, l.probes, l.joined, m.header, m.lat, m.lon, m.drive "
                               "FROM lines l JOIN marks m ON m.id = l.mark_id WHERE l.kind = 'WIFI' AND "
                               "(l.probes IS NOT NULL OR l.joined IS NOT NULL OR l.ssid IS NOT NULL)"):
                nm, sr = wifi_names(r["ssid"], r["frames"], r["probes"], r["joined"], "phone_shed=" in (r["header"] or ""))
                for x in (nm | sr) & names:
                    if r["mark_id"] != m["id"]:
                        by_name.setdefault(x, set()).add(r["mark_id"])
                for x in nm & names:    # broadcast it: an access point
                    if r["lat"] is not None:
                        aps.setdefault(x, {}).setdefault(r["mac"], (r["lat"], r["lon"], r["drive"]))
            for r in c.execute("SELECT mac, ssid, lat, lon, drive FROM alerts WHERE ssid IS NOT NULL AND lat IS NOT NULL"):
                if r["ssid"] in names:
                    aps.setdefault(r["ssid"], {}).setdefault(r["mac"], (r["lat"], r["lon"], r["drive"]))
        # where else each address was heard (same rules as moves())
        pts = {}
        for r in c.execute(f"SELECT drive, mac, lat, lon FROM alerts WHERE mac IN ({q}) AND lat IS NOT NULL", macs):
            pts.setdefault(r["mac"], []).append((r["drive"], r["lat"], r["lon"]))
        for r in c.execute(f"SELECT m.drive, l.mac, COALESCE(l.at_lat, m.lat) AS lat, COALESCE(l.at_lon, m.lon) AS lon "
                           f"FROM lines l JOIN marks m ON m.id = l.mark_id WHERE l.mac IN ({q}) "
                           "AND COALESCE(l.at_lat, m.lat) IS NOT NULL AND (l.at_lat IS NOT NULL OR m.mph IS NULL "
                           "OR l.ago_ms IS NULL OR m.mph * 0.44704 * l.ago_ms / 1000.0 <= 150)", macs):
            pts.setdefault(r["mac"], []).append((r["drive"], r["lat"], r["lon"]))
        for l in heard:
            l["pn"] = pn(by_mac.get(l["mac"], set()))
            nm, sr = own.get(l["id"], (set(), set()))
            l["names"] = [{"name": x, "searched": x in sr and x not in nm, "pn": pn(by_name.get(x, set()))}
                          for x in sorted(nm | sr)]
            links = []
            for x in sorted(sr - nm):
                ap = {k: v for k, v in aps.get(x, {}).items() if k != l["mac"]}
                if ap and here:
                    near = min(ap.items(), key=lambda kv: dist_m(here[0], here[1], kv[1][0], kv[1][1]))
                    links.append({"name": x, "count": len(ap), "mac": near[0], "vendor": self.vendor(near[0]),
                                  "m": round(dist_m(here[0], here[1], near[1][0], near[1][1])), "drive": near[1][2]})
            l["aps"] = links
            l["spot"] = None
            other = [p for p in pts.get(l["mac"], []) if p[0] != m["drive"]]
            rnd = (l.get("addr") != "public") if l["kind"] == "BLE" else is_random(l["mac"])
            if here and other and (not rnd or l["alerted"]):
                d = [(dist_m(here[0], here[1], p[1], p[2]), p[0]) for p in other]
                far, near = max(d), min(d)
                if far[0] >= far_m:
                    l["spot"] = {"moves": True, "m": round(far[0]), "drive": far[1]}
                elif near[0] <= same_spot_m:
                    l["spot"] = {"moves": False, "m": round(near[0]), "drive": near[1],
                                 "drives": len({p[0] for p in other})}
            v = (l.get("vendor") or "").upper()
            l["home"] = (any(h in v for h in HOME_VENDOR) or any(h in v for h in HOME_VENDOR_VIEW)
                         or bool(HOME_WPS.search(l["wps"] or "")) or (bool(HOME_SSID.match(l["ssid"] or "")) and any(f in (l["frames"] or "") for f in "BR"))
                         or (l["kind"] == "BLE" and bool(HOME_BLE_NAME.match(l["name"] or ""))))
            l["consumer"] = l["kind"] == "BLE" and (l["cid"] or "").upper() in CONSUMER_BLE_CIDS
        # A hidden extra network of a router whose named network is also in this
        # mark (Xfinity, Deco, Verizon ... second networks): a private address on
        # the same channel that is a sibling radio of it. The named network stays
        # listed, so the router itself never drops out of view.
        named = [l for l in heard if l["kind"] == "WIFI" and l["ssid"] and any(f in (l["frames"] or "") for f in "BR")]
        for l in heard:
            l["sibling_of"] = None
            if l["kind"] == "WIFI" and not l["ssid"] and is_random(l["mac"]) and "B" in (l["frames"] or ""):
                p = next((a for a in named if a["ch"] == l["ch"] and mac_siblings(a["mac"], l["mac"])), None)
                if p:
                    l["sibling_of"] = {"mac": p["mac"], "ssid": p["ssid"]}

    def journal(self, drive=None):
        """The alert journal, newest first, and the devices that alerted on several
        drives. drive: that drive's alerts only (the page's drive view and the MCP
        server ask for one drive; they used to be sent every alert ever logged and
        pick theirs out). One drive is quick and not kept: a copy per drive looked
        at would push the slow analyses out of the cache."""
        return self._journal_all() if drive is None else self._journal(drive)

    @cached
    def _journal_all(self):
        return self._journal(None)

    def _journal(self, drive):
        with self.db() as c:
            where, args = ("WHERE drive = ? ", (drive,)) if drive is not None else ("", ())
            rows = [_decode(dict(r)) for r in c.execute(f"SELECT * FROM alerts {where}", args)]
            for r in rows:
                r["vendor"] = self.vendor(r["mac"])
                r["end"] = iso_plus_s(r["time"], r["dur"])
                # its new-alert beep was held back: stopped where it had beeped already (newer firmware)
                r["hushed"] = bool(r["hushed"])
                r["sound_off"] = bool(r["sound_off"])      # that car only sounds sure things
                r.pop("raw", None)
            freq = [dict(r) for r in c.execute(
                "SELECT mac, MAX(label) AS label, MAX(ssid) AS ssid, COUNT(*) AS alerts, COUNT(DISTINCT drive) AS drives, "
                f"MAX(time) AS last, MAX(best) AS best FROM alerts WHERE tier IN {BEEP_SQL} GROUP BY mac HAVING drives > 1 "
                "ORDER BY drives DESC, alerts DESC LIMIT 50")]
        # by time, newest first; an alert without a clock time used to sort below every
        # dated one. The drives' times are only worked out if there is such an alert.
        when = self.drive_when() if any(_epoch(r["time"]) is None for r in rows) else None
        rows.sort(key=lambda r: newest_key(when, r["time"], r["drive"], r["up"] or 0), reverse=True)
        self._summarise(rows)                 # only now, the connection closed: see there
        for r in freq:
            r["vendor"] = self.vendor(r["mac"])
        return {"alerts": rows, "frequent": freq}

    def _summarise(self, rows, with_s=60, with_m=305):
        """One plain summary per alert, kept apart: WHAT it is (equipment),
        HOW strong the evidence is, and WHERE it was - a fixed spot, something
        that moves, travelled with you, you were stopped, or you drove past
        (which says nothing either way). Plus the other kinds of police gear
        alerting on the same drive within with_s seconds: independent families
        of equipment together say more than any one. Review only.

        Never call this with a connection open. fixed() and moves() may be
        being worked out by another request, and then this thread waits for
        that one's answer. If the index is being rebuilt meanwhile, that
        request is held back until the rebuild is done, and the rebuild waits
        for every open connection: with one open here the three wait on each
        other until the rebuild gives up, and the upload that found the damage
        is left out of the index."""
        fixed = {f["mac"]: f for f in self.fixed() if f["stationary"]}
        movers = {m["mac"]: m for m in self._all_moves() if m["places"] >= 3}
        by_drive = {}
        for r in rows:
            ev = evidence(r["why"], r["src"], r["best"])
            label = r["label"]
            if label == "Govt laptop" and ev == "Wi-Fi network name":
                label = "Govt network"         # older builds: an access point named "govt"
            eq, _, uncertain = label_info(label)
            r["summary"] = {"equipment": eq, "uncertain": uncertain, "evidence": ev,
                            "strength": strength(r["tier"], ev, label), "_label": label}
            by_drive.setdefault(r["drive"], []).append(r)
        for r in rows:
            sm, mac = r["summary"], r["mac"]
            if mac in fixed:
                sm["where"] = "fixed spot"
                sm["where_note"] = f"same spot on {len(fixed[mac]['drives'])} drives"
            elif mac in movers:
                m = movers[mac]
                sm["where"] = "moves"
                sm["where_note"] = f"heard in {m['places']} places" + (
                    f", went {m['with_you'][0]['km'] / 1.60934:.1f} mi with you on drive {m['with_you'][0]['drive']}"
                    if m["with_you"] else "")
            elif (r["moved"] or 0) >= 1200:
                sm["where"] = "travelled with you"
                sm["where_m"] = r["moved"]
            elif r["mph"] is not None and r["mph"] < 3:
                sm["where"] = "you were stopped"
            elif r["moved"] is not None:
                sm["where"] = "drove past"
                sm["where_m"] = r["moved"]
            else:
                sm["where"] = "unknown"
            sm["vehicle"] = vehicle_association(sm.pop("_label"), sm["where"])
        for r in rows:
            sm = r["summary"]
            # other kinds of police gear alerting at the same time: not silenced,
            # not a fixed spot, not an agency site's own Wi-Fi
            t0 = r["up"] or 0
            other = set()
            for o in by_drive.get(r["drive"], []):
                if (o is r or o["tier"] not in ALERT_TIERS or o["summary"]["equipment"] == sm["equipment"]
                        or o["summary"].get("where") == "fixed spot" or o["summary"]["equipment"] in NAME_ONLY_FAMILIES
                        or o["summary"]["strength"] in ("indirect", "silenced")):
                    continue
                o0, o1 = o["up"] or 0, (o["up"] or 0) + (o["dur"] or 0)
                if not (o0 - with_s <= t0 <= o1 + with_s or t0 - with_s <= o0 <= t0 + (r["dur"] or 0) + with_s):
                    continue
                # and close enough that the board could hear both from about the
                # same spot: at 70 mph a minute is over a mile. Strongest points
                # within with_m (1,000 ft); without positions, within 20 s.
                if None not in (r["lat"], o["lat"]):
                    if dist_m(r["lat"], r["lon"], o["lat"], o["lon"]) > with_m:
                        continue
                elif abs(o0 - t0) > 20:
                    continue
                other.add(o["summary"]["equipment"])
            sm["with"] = sorted(other)

    def device(self, mac):
        """Everything about one address: its alerts (with summaries), every mark /
        sample it was heard in, and whether it looks fixed or moving."""
        mac = (mac or "").upper()
        with self.db() as c:
            alerts = [_decode(dict(r)) for r in c.execute("SELECT * FROM alerts WHERE mac=? ORDER BY time", (mac,))]
            saw = self._saw(c)
            heard = []
            for r in c.execute("SELECT l.*, m.drive AS m_drive, m.mark AS m_mark, m.saw AS m_saw, m.type AS m_type, "
                               "m.time AS m_time, m.lat AS m_lat, m.lon AS m_lon, m.mph AS m_mph FROM lines l "
                               "JOIN marks m ON m.id = l.mark_id WHERE l.mac=? ORDER BY m.time", (mac,)):
                r = _decode(dict(r))
                r.pop("raw", None)
                if r["m_saw"] != "AUTO":          # a sample is not the mark of the same number (see mark())
                    r["m_saw"] = saw.get((r["m_drive"], r["m_mark"]), r["m_saw"])
                heard.append(r)
        for a in alerts:
            a.pop("raw", None)
            a["hushed"], a["sound_off"] = bool(a["hushed"]), bool(a["sound_off"])
            a["vendor"] = self.vendor(mac)
        if alerts:
            self._summarise(alerts)
        fixed = next((f for f in self.fixed() if f["mac"] == mac), None)
        moving = next((m for m in self._all_moves() if m["mac"] == mac), None)
        totals = self.seen_totals(mac=mac)      # of every stay: "seen" is the newest 1,000 only
        return {"mac": mac, "vendor": self.vendor(mac), "alerts": alerts, "heard_in": heard,
                "fixed": fixed, "moves": moving, "seen_total": totals["total"], "seen_drives": totals["drives"],
                "seen": self.seen(mac=mac, limit=1000)}

    @staticmethod
    def _seen_where(drive, mac, q):
        """The full record's filter, for the rows and for counting them."""
        where, args = [], []
        if drive is not None:
            where.append("drive = ?")
            args.append(drive)
        if mac:
            m = mac.upper().strip()
            if len(m) == 17:
                where.append("mac = ?")
                args.append(m)
            else:                                   # a prefix: "00:30:44" (a maker), or part of one
                where.append("mac LIKE ?")
                args.append(m + "%")
        if q:
            where.append("(ssid LIKE ? OR name LIKE ? OR probes LIKE ? OR joined LIKE ? OR wps LIKE ?)")
            args += [f"%{q}%"] * 5
        return (" WHERE " + " AND ".join(where) if where else ""), args

    def seen_totals(self, drive=None, mac=None, q=None):
        """How many stays match, and on which drives: counted over all of them,
        not only the newest ones seen() hands out."""
        cond, args = self._seen_where(drive, mac, q)
        with self.db() as c:
            per = c.execute("SELECT drive, COUNT(*) AS n FROM seen" + cond + " GROUP BY drive ORDER BY drive",
                            args).fetchall()
        return {"total": sum(r["n"] for r in per), "drives": [r["drive"] for r in per]}

    def seen(self, drive=None, mac=None, q=None, limit=2000):
        """The full record: one row per device per stay in range, newest first.
        time = when the stay began (from the board's clock; None without one),
        lat / lon = where its signal was strongest, from_* = where it began."""
        cond, args = self._seen_where(drive, mac, q)
        # by time before the limit: by drive number, a later car's old stays came
        # ahead of everything the first car heard since (newest_key)
        sql = ("SELECT * FROM seen" + cond + " ORDER BY COALESCE(t0 + start, drive_first(drive)) DESC, "
               "drive DESC, start DESC LIMIT ?")
        when = self.drive_when()
        with self.db() as c:
            c.create_function("drive_first", 1, lambda d: when(d)[0])
            rows = [dict(r) for r in c.execute(sql, (*args, max(1, min(int(limit), 20000))))]
        for r in rows:
            r["time"] = (datetime.datetime.fromtimestamp(r["t0"] + r["start"], datetime.timezone.utc)
                         .strftime("%Y-%m-%dT%H:%M:%SZ") if r["t0"] is not None else None)
            r["vendor"] = self.vendor(r["mac"])
            r["probes"] = r["probes"].split("|") if r["probes"] else None
            r["joined"] = r["joined"].split("|") if r["joined"] else None
        return rows

    @cached
    def seen_counts(self):
        """Per drive: stays in the full record and distinct addresses. Cached:
        it scans the whole record, and the drive list asks for it every time."""
        with self.db() as c:
            return {r["drive"]: {"stays": r["n"], "devices": r["d"]} for r in c.execute(
                "SELECT drive, COUNT(*) AS n, COUNT(DISTINCT mac || kind) AS d FROM seen GROUP BY drive")}

    @cached
    def repeat(self):
        when = self.drive_when()
        with self.db() as c:
            marks = {m["id"]: m for m in self._marks(c)}
            # Devices that beeped on two or more DRIVES (several taps on one drive
            # count once), and what you said on each drive: confirmed (a police
            # mark while it was alerting), false alarm, or no mark at all.
            # Only devices that actually beeped: silenced Fire/EMS/school and
            # quiet routers are not alerts.
            by_mac = {}

            def dev(mac, label, ssid, tier):
                e = by_mac.setdefault(mac, {"mac": mac, "label": label, "ssid": ssid, "tiers": set(), "drives": {}})
                e["label"] = e["label"] or label
                e["ssid"] = e["ssid"] or ssid
                if tier:
                    e["tiers"].add(tier)
                return e
            for a in c.execute(f"SELECT mac, drive, label, ssid, tier FROM alerts WHERE tier IN {BEEP_SQL}"):
                dev(a["mac"], a["label"], a["ssid"], a["tier"])["drives"].setdefault(a["drive"], set())
            for l in c.execute(f"SELECT mark_id, kind, mac, label, ssid, tier FROM lines WHERE kind IN ('ALERT','EARLIER') "
                               f"AND tier IN {BEEP_SQL} AND {SHOWN_SQL}"):
                m = marks.get(l["mark_id"])
                if m:
                    said = dev(l["mac"], l["label"], l["ssid"], l["tier"])["drives"].setdefault(m["drive"], set())
                    # "nothing there" is about what was alerting at the press, not
                    # an alert that had ended before it (EARLIER)
                    if not (m["kind"] == "false" and l["kind"] == "EARLIER"):
                        said.add(m["kind"])
            alerting = []
            for e in by_mac.values():
                if len(e["drives"]) < 2:
                    continue
                per = [{"drive": d, "said": "hit" if "hit" in k else "false" if "false" in k else "none"}
                       # oldest first, by time: the page shows the last 15
                       for d, k in sorted(e["drives"].items(), key=lambda kv: (when(kv[0])[1], kv[0]))]
                e.update(drives=per, n_drives=len(per), confirmed=sum(p["said"] == "hit" for p in per),
                         false=sum(p["said"] == "false" for p in per), tiers=sorted(e["tiers"]),
                         vendor=self.vendor(e["mac"]))
                alerting.append(e)
            alerting.sort(key=lambda e: (-e["confirmed"], e["false"], -e["n_drives"]))
            # any transmitter heard at police sightings in two or more different
            # places (500 m apart): the same park twice is one place, and its
            # houses would otherwise all qualify
            police_ids = {i for i, m in marks.items() if m["saw_effective"] == "POLICE"}
            heard = {}
            for l in c.execute("SELECT mark_id, mac, ssid, name, rssi FROM lines WHERE kind IN ('WIFI','BLE')"):
                m = marks.get(l["mark_id"])
                if not m:
                    continue
                e = heard.setdefault(l["mac"], {"mac": l["mac"], "ssid": l["ssid"] or l["name"], "police": [],
                                                "other": set(), "best": -127})
                if l["mark_id"] in police_ids:
                    e["police"].append(m)
                else:
                    e["other"].add(m["drive"])
                e["best"] = max(e["best"], l["rssi"] or -127)
            sightings = []
            for e in heard.values():
                places = []
                for m in e["police"]:
                    if m["lat"] is None:
                        continue
                    if all(dist_m(m["lat"], m["lon"], p[0], p[1]) > 500 for p in places):
                        places.append((m["lat"], m["lon"]))
                if len(places) >= 2 and len({m["drive"] for m in e["police"]}) >= 2:
                    sightings.append({"mac": e["mac"], "ssid": e["ssid"], "vendor": self.vendor(e["mac"]),
                                      "places": len(places),
                                      "police_drives": sorted({m["drive"] for m in e["police"]}),
                                      "other_drives": sorted(e["other"]), "best": e["best"]})
            sightings.sort(key=lambda e: (len(e["other_drives"]), -e["places"]))
            return {"alerting": alerting[:100], "sightings": sightings[:200],
                    "police_drive_count": len({marks[i]["drive"] for i in police_ids})}

    def police_near(self, mac, lat, lon, police_spot_m=500):
        """Before an address is quieted at lat, lon: was it (or another radio of the
        same router) heard at a mark you answered POLICE, or is that spot within
        police_spot_m of one? fixed() says so only for a device that alerted on two
        drives or more, and measures from the device's average position: one that
        had alerted on a single drive, at your own police press, was quieted right
        there with no warning. The same police marks as fixed() (corrections count)."""
        mac = (mac or "").upper()
        with self.db() as c:
            saw = self._saw(c)
            police = [r for r in c.execute("SELECT id, drive, mark, saw, lat, lon FROM marks WHERE saw IS NOT 'AUTO'")
                      if saw.get((r["drive"], r["mark"]), r["saw"]) == "POLICE"]
            if any(r["lat"] is not None and dist_m(lat, lon, r["lat"], r["lon"]) <= police_spot_m for r in police):
                return True
            for part in _parts(sorted(r["id"] for r in police)):
                for r in c.execute(f"SELECT DISTINCT mac FROM lines WHERE mark_id IN ({','.join('?' * len(part))})", part):
                    if r[0] == mac or mac_siblings(r[0], mac):
                        return True
        return False

    @cached
    def fixed(self, radius_m=300, min_drives=3, police_spot_m=500):
        """Transmitters that alerted and keep turning up at the same spot on different drives.
        Stationary needs min_drives separate drives (two can be coincidence or a habit). Anything
        within police_spot_m of a place you marked police can't be quieted: officers park in the
        same spots (a radar spot in the median, a station lot), so "stationary" there may be them."""
        with self.db() as c:
            # only things that beeped (silenced / quiet ones need no quieting)
            alerted = {r[0] for r in c.execute(f"SELECT mac FROM alerts WHERE tier IN {BEEP_SQL} UNION SELECT mac FROM lines "
                                               f"WHERE (kind IN ('ALERT','EARLIER') AND tier IN {BEEP_SQL} AND {SHOWN_SQL}) "
                                               f"OR alerted IN {BEEP_SQL}")}
            pos = {}   # mac -> list of (drive, lat, lon)
            for r in c.execute("SELECT drive, mac, lat, lon FROM alerts WHERE lat IS NOT NULL"):
                pos.setdefault(r["mac"], []).append((r["drive"], r["lat"], r["lon"]))
            # Only places where the device itself was located (an alert's at=). A
            # line without at= was merely heard in the 30 s before a mark or a
            # background sample: the mark's position can be ~1 km of driving away,
            # which made routers on buildings look like they move.
            for r in c.execute("SELECT m.drive, l.mac, l.at_lat AS lat, l.at_lon AS lon "
                               "FROM lines l JOIN marks m ON m.id = l.mark_id WHERE l.at_lat IS NOT NULL"):
                if r["mac"] in alerted:
                    pos.setdefault(r["mac"], []).append((r["drive"], r["lat"], r["lon"]))
            # heard at a mark where you said police were there: never offer to quiet it
            saw = self._saw(c)
            police_marks = {r["id"] for r in c.execute("SELECT id, drive, mark, saw FROM marks WHERE saw IS NOT 'AUTO'")
                            if saw.get((r["drive"], r["mark"]), r["saw"]) == "POLICE"}
            # only the police marks' lines, through the mark index (not the whole table)
            at_police = set()
            ids = sorted(police_marks)
            for i in range(0, len(ids), 500):
                part = ids[i:i + 500]
                at_police |= {r[0] for r in c.execute(
                    f"SELECT DISTINCT mac FROM lines WHERE mark_id IN ({','.join('?' * len(part))})", part)}
            police_spots = {(r["lat"], r["lon"])                         # the same spot pressed again: once
                            for r in c.execute("SELECT id, lat, lon FROM marks WHERE lat IS NOT NULL")
                            if r["id"] in police_marks}
            info = {}
            # newest label / network name (by time), not the alphabetically last
            for r in c.execute("SELECT mac, label, ssid, tier, time AS t FROM alerts UNION ALL SELECT l.mac, l.label, "
                               "l.ssid, l.tier, m.time AS t FROM lines l JOIN marks m ON m.id = l.mark_id "
                               "WHERE l.kind IN ('ALERT','EARLIER') ORDER BY t"):
                e = info.setdefault(r["mac"], {"label": None, "ssid": None, "tiers": set()})
                e["label"] = r["label"] or e["label"]
                e["ssid"] = r["ssid"] or e["ssid"]
                e["tiers"].add(r["tier"])
            for e in info.values():
                e["tier"] = strongest_tier(e["tiers"] & {"HIGH", "LOW", "ECHO"}) or strongest_tier(e["tiers"])
        # near_police_m is only reported up to police_spot_m: the police spots
        # within that of a device are all in the 3x3 cells around it
        grid = _Grid(police_spot_m, max((abs(p[0]) for p in police_spots), default=0.0))
        for la, lo in police_spots:
            grid.add(la, lo)
        out = []
        for mac, pts in pos.items():
            if mac not in alerted:
                continue
            drives = sorted({p[0] for p in pts})
            if len(drives) < 2:
                continue
            lat = sum(p[1] for p in pts) / len(pts)
            lon = sum(p[2] for p in pts) / len(pts)
            spread = max(dist_m(lat, lon, p[1], p[2]) for p in pts)
            i = info.get(mac, {})
            quiet = f"{mac}@{lat:.5f},{lon:.5f};"     # one QUIET_ROUTERS entry (secrets.h)
            near = min((dist_m(lat, lon, p[0], p[1]) for p in grid.near(lat, lon)), default=None)
            out.append({"mac": mac, "label": i.get("label"), "ssid": i.get("ssid"), "tier": i.get("tier"),
                        "vendor": self.vendor(mac), "drives": drives, "lat": round(lat, 5), "lon": round(lon, 5),
                        "spread_m": round(spread), "stationary": spread <= radius_m and len(drives) >= min_drives,
                        "watching": spread <= radius_m and len(drives) < min_drives, "quiet": quiet,
                        "at_police": mac in at_police,
                        "near_police_m": round(near) if near is not None and near <= police_spot_m else None})
        out.sort(key=lambda e: (not e["stationary"], not e["watching"], -len(e["drives"])))
        return out

    @cached
    def _passes(self):
        """(where the drives went: {(lat, lon): the drives that were there}, the
        drives that could hear 5 GHz, the devices only ever heard on 5 GHz).
        A drive without a working 5 GHz board (a one-board car, or before it was
        fitted) says nothing about a 5 GHz router it passed.
        Worked out once per upload and shared: the automatic quiet list and the
        LE sites each read the whole full record for it, which with a year of
        drives was most of the time the board's quiet list took to build."""
        where, c5, chs = {}, {}, {}
        with self.db() as c:
            # The full record has a position for every device heard: where the car
            # went, about every 100 m of it (rounded here, or a year of drives is
            # millions of rows). Without it a drive past the spot that did NOT hear
            # the router only counted if a mark or a 3-minute sample happened to
            # fall within the radius, so "heard on 80% of passes" was nearly always 100%.
            # (seen_track: those rounded positions, kept as the record is read.)
            for r in c.execute("SELECT drive, la, lo FROM seen_track"):
                where.setdefault((r["la"], r["lo"]), set()).add(r["drive"])
            for r in c.execute("SELECT drive, mac, ch, lat, lon, from_lat, from_lon, to_lat, to_lon FROM alerts"):
                if r["ch"]:
                    chs.setdefault(r["mac"], set()).add(r["ch"] > 14)
                for la, lo in ((r["lat"], r["lon"]), (r["from_lat"], r["from_lon"]), (r["to_lat"], r["to_lon"])):
                    if la is not None:
                        where.setdefault((la, lo), set()).add(r["drive"])
            for r in c.execute("SELECT drive, uptime, lat, lon, header FROM marks"):
                if r["lat"] is not None:
                    where.setdefault((r["lat"], r["lon"]), set()).add(r["drive"])
                if "c5_sent=" in (r["header"] or ""):        # all of them count up over the drive
                    d = logparse.kv(r["header"])
                    e = c5.setdefault(r["drive"], [0, 0, 0])
                    for i, v in enumerate((d.get("c5_sent"), d.get("c5_down_s"), r["uptime"])):
                        if str(v or "").isdigit():
                            e[i] = max(e[i], int(v))
        # down for up to a tenth of the drive (or a minute) still counts as listening
        hears5 = {d for d, (sent, down, up) in c5.items() if sent > 0 and down <= max(60, up / 10)}
        return where, hears5, {m for m, over in chs.items() if over == {True}}

    def _pass_grid(self, radius_m):
        """_passes() with its places in cells radius_m across: (grid, hears5, only5).
        Each fixed device was measured against every point of every drive (millions
        of distances with a year of drives); now against the places in the cells
        around it, each once however many drives went through it."""
        where, hears5, only5 = self._passes()
        grid = _Grid(radius_m, max((abs(p[0]) for p in where), default=0.0))
        for (la, lo), drives in where.items():
            grid.add(la, lo, drives)
        return grid, hears5, only5

    @staticmethod
    def _heard_of_passed(f, passes, radius_m):
        """(drives that heard this fixed device, drives that passed its spot and could have).
        passes: _pass_grid(radius_m), or wider cells."""
        grid, hears5, only5 = passes
        on, near = set(f["drives"]), set()
        for la, lo, drives in grid.near(f["lat"], f["lon"]):
            if not drives <= near and dist_m(f["lat"], f["lon"], la, lo) <= radius_m:
                near |= drives
        passed = {d for d in near if d in on or d in hears5 or f["mac"] not in only5}
        return on & passed, passed

    def _movers(self):
        """Devices no automatic rule may silence as a fixed router: heard at 3
        separate places, or on one drive along a kilometre or more of road (it
        came along: a router that leaves its spot with the car it is in used to
        stay quiet until it had been seen at a third place)."""
        return {m["mac"] for m in self._all_moves() if m["places"] >= 3 or m["with_you"]}

    def _led_police(self, c):
        """Devices that were the only one alerting under the lead label when the
        owner pressed "police" (ALERT lines only: alerting at the press).
        This is a guard (what led is not quieted as a site), so a line that cannot
        be told from a shown alert (MAYBE_SHOWN_SQL) is protected too, as long as
        no more than one device was certainly shown under the lead. The radios of
        one router (mac_siblings) are one device: a patrol car's hotspot on 2.4 and
        5 GHz used to be two, so neither led and both were silenced as an LE site.
        A line that was cut before its tier or the end of its label (logparse.
        cut_short) may have been under the lead: protected as well, and it is not
        one of the "certainly shown" that make two."""
        marks = {m["id"]: m for m in self._marks(c)}
        at_hit = {}
        for r in c.execute(f"SELECT mark_id, mac, label, raw, {SHOWN_SQL} AS was_shown FROM lines "
                           f"WHERE kind = 'ALERT' AND (tier IN ('HIGH','LOW') OR tier IS NULL) AND {MAYBE_SHOWN_SQL}"):
            if r["mark_id"] in marks and marks[r["mark_id"]]["kind"] == "hit":
                at_hit.setdefault(r["mark_id"], []).append(r)
        led = set()
        for mid, rows in at_hit.items():
            lead = marks[mid].get("lead")
            if not lead:
                continue
            sure, cands = set(), set()
            for r in rows:
                if r["raw"] and logparse.cut_short(r["raw"]):
                    said = logparse.cut_said(r["raw"])
                    if said["label"] == lead:
                        cands.add(r["mac"])
                    elif said["label"] is None and lead.startswith(said["label_part"] or ""):
                        cands.add(r["mac"])            # as far as the line goes, it may be the lead
                elif r["label"] == lead:
                    cands.add(r["mac"])
                    if r["was_shown"]:
                        sure.add(r["mac"])
            if len(_devices(sure)) <= 1:
                led |= cands
        return led

    def _said(self, c):
        """Every label, why= and network name each device alerted under, and the days
        it was journaled on: what the rules that silence a fixed router go by
        (auto_quiet(), le_sites()). A line that was cut (logparse.cut_short) says
        only what it certainly said: its label if that was whole, and in "part" the
        start of the label or why= the cut fell in. A missing label or why= on such
        a line is unknown, not "none": counted as none, one cut line kept a plain
        router alerting for good. The start of a label can still rule a device out
        ("State Pol" is no plain router's); it can never rule one in."""
        labels, whys, ssids, days, part = {}, {}, {}, {}, {}
        rows = itertools.chain(
            c.execute("SELECT mac, label, why, ssid, time, raw FROM alerts"),
            c.execute("SELECT mac, label, why, ssid, NULL AS time, raw FROM lines WHERE kind IN ('ALERT','EARLIER')"))
        for r in rows:
            mac = r["mac"]
            if r["time"]:
                days.setdefault(mac, set()).add(local_day(r["time"]))
            if r["raw"] and logparse.cut_short(r["raw"]):
                said = logparse.cut_said(r["raw"])
                if said["label"] is not None:
                    labels.setdefault(mac, set()).add(said["label"])
                for k in ("label_part", "why_part"):
                    if said[k]:
                        part.setdefault(mac, {"label_part": set(), "why_part": set()})[k].add(said[k])
                continue
            labels.setdefault(mac, set()).add(r["label"] or "")
            whys.setdefault(mac, set()).add(r["why"] or "")
            ssids.setdefault(mac, set()).add(r["ssid"] or "")
        return labels, whys, ssids, days, part

    @cached
    def auto_quiet(self, keep=(), min_days=2, min_ratio=0.8, radius_m=300):
        """Stationary MAYBE routers that quiet themselves (the owner's choice: it is
        often too dark to confirm "nothing there" with the button). All of:
        generic router family only (GENERIC_ROUTER_LABELS, its other radios too),
        or a home cable modem known for certain (CABLE_MODEM_*);
        never POLICE; stationary (fixed(): 3+ drives within radius_m); on
        min_days different days; heard on min_ratio of the drives that passed its
        spot and could hear its band (_passes: a car that parks there only
        sometimes fails this); not heard at or within 500 m of a POLICE mark -
        unless it was heard on AT_POLICE_MIN_PASSES or more passes at its spot;
        never what alerted at any police press, wherever that was (a cruiser
        parked in the same place would be); never seen moving; not on the keep
        list.
        All of these are asked of the router, not of the one address (_or_radio):
        the board silences an entry's other radios with it, so a radio that
        came along, was kept or led a press must keep the one beside it off the
        list too - also when it was journaled on one drive only, and so is not
        in fixed() at all.
        Silent only within radius_m of its spot on the board, still logged, and
        it drops off by itself as soon as any of this stops being true."""
        keep = {k.upper() for k in keep}
        fx = self.fixed()
        movers = self._movers()
        with self.db() as c:
            labels, whys, ssids, days, part = self._said(c)
            # What was alerting when "police" was pressed: never quieted, nor its other radios
            # (not one the board says it was only tracking: that was never shown. A line that
            # cannot be told from an alert shown without sound counts: MAYBE_SHOWN_SQL, and so
            # does one cut before its tier: no whole line is without one)
            police_ids = [m["id"] for m in self._marks(c) if m["saw_effective"] == "POLICE"]
            alerted_at_police = set()
            for ids in _parts(police_ids):
                alerted_at_police |= {r[0] for r in c.execute(
                    f"SELECT DISTINCT mac FROM lines WHERE kind = 'ALERT' AND (tier IN ('HIGH','LOW') OR tier IS NULL) "
                    f"AND {MAYBE_SHOWN_SQL} AND mark_id IN ({_qs(ids)})", ids)}
            # Everything heard at a police press, alerting or not (what fixed() calls
            # at_police, here for every address: fixed() knows only those that alerted
            # on two drives), and everything that ever alerted POLICE
            heard_at_police = set()
            for ids in _parts(police_ids):
                heard_at_police |= {r[0] for r in c.execute(
                    f"SELECT DISTINCT mac FROM lines WHERE mark_id IN ({_qs(ids)})", ids)}
            high = {r[0] for r in c.execute("SELECT mac FROM alerts WHERE tier = 'HIGH' UNION SELECT mac FROM lines "
                                            "WHERE kind IN ('ALERT','EARLIER') AND tier = 'HIGH'")}
        passes = self._pass_grid(radius_m)

        def led_police(mac):
            return _or_radio(mac, alerted_at_police)

        def near_police_ok(f):
            """Heard at / near a police press, but only as background: enough passes,
            and never what alerted there."""
            if not (f["at_police"] or f["near_police_m"] is not None):
                return True
            if led_police(f["mac"]):
                return False
            heard, _passed = self._heard_of_passed(f, passes, radius_m)
            return len(heard) >= AT_POLICE_MIN_PASSES
        # Another radio of the router blocks it when it is POLICE or led a police press
        # (always: asked in the loop below of every address on record, since the radio
        # that led a press 11 km from the spot was journaled on that one drive and is
        # not in fixed()), or when it was heard near one on too few passes - unless the
        # router being quieted has enough passes of its own (its 5 GHz radio, heard by
        # a newer board on 2 drives, kept E110-dbf's 21 drives alerting).
        weak = {f["mac"] for f in fx if (f["at_police"] or f["near_police_m"] is not None) and not near_police_ok(f)}
        in_fx = {f["mac"] for f in fx}
        # ... and a radio heard at a police press that fixed() does not list at all
        # cannot have its passes counted: too few, like the ones above
        weak |= heard_at_police - in_fx
        def cut_ok(mac, names):
            """Nothing a cut line of it began to say rules it out: the start of a label
            that is none of names, or of a why= with more in it than a modem's WPS."""
            p = part.get(mac)
            return not p or (all(any(n.startswith(l) or l.startswith(n) for n in names) for l in p["label_part"])
                             and (names is GENERIC_ROUTER_LABELS or not any(
                                 t in w for w in p["why_part"] for t in ("PRF_", "SSID_", "BLE_", "PROBE", "_HI"))))

        def cable_modem(mac):
            ls, ws, ns = labels.get(mac, set()), whys.get(mac, set()), ssids.get(mac, set()) - {""}
            return (ls == {CABLE_MODEM_LABEL} and cut_ok(mac, (CABLE_MODEM_LABEL,))
                    and all("WPS_LO" in w and not any(t in w for t in ("PRF_", "SSID_", "BLE_", "PROBE", "_HI"))
                            for w in ws)
                    and bool(ns) and all(CABLE_MODEM_SSID.match(n) for n in ns)
                    and (self.vendor(mac) or "").lower().startswith(CABLE_MODEM_VENDORS))

        def generic(mac):
            ls = labels.get(mac, set())
            return (bool(ls) and all(l.startswith(GENERIC_ROUTER_LABELS) for l in ls)
                    and cut_ok(mac, GENERIC_ROUTER_LABELS)) or cable_modem(mac)
        out = []
        for f in fx:
            mac = f["mac"]
            if (not f["stationary"] or f["tier"] != "LOW" or not generic(mac) or led_police(mac)
                    or not near_police_ok(f) or _or_radio(mac, keep) or _or_radio(mac, movers)):
                continue
            sibs = [m for m in labels if m != mac and mac_siblings(m, mac)]
            if any(not generic(m) for m in sibs) or _or_radio(mac, high):       # (not HIGH itself: LOW, above)
                continue
            if len(days.get(mac, ())) < min_days:
                continue
            heard, passed = self._heard_of_passed(f, passes, radius_m)
            if len(heard) < AT_POLICE_MIN_PASSES and _or_radio(mac, weak):   # (not weak itself: near_police_ok)
                continue
            ratio = len(heard) / max(len(passed), 1)
            if ratio < min_ratio:
                continue
            out.append({"mac": mac, "lat": f["lat"], "lon": f["lon"], "ssid": f["ssid"], "label": f["label"],
                        "drives": len(f["drives"]), "days": len(days[mac]), "passed": len(passed),
                        "ratio": round(ratio, 2), "spread_m": f["spread_m"]})
        out.sort(key=lambda e: (-e["drives"], e["mac"]))
        return out

    @cached
    def police_spots(self, min_days=3, radius_m=300, max_spots=16):
        """Known police spots: places (within radius_m, ~1,000 ft) where the
        owner pressed "police" on min_days or more different days (Eastern
        dates; several presses on one day count once). Unsure marks don't
        count. The board shows them silently - "POLICE SPOT" and a yellow
        flash - and while there gives a MAYBE alert the POLICE sound."""
        with self.db() as c:
            marks = [m for m in self._marks(c) if m["saw_effective"] == "POLICE" and m["lat"] is not None]
        spots = []
        for m in sorted(marks, key=lambda m: m["time"] or ""):
            day = local_day(m["time"]) or f"drive {m['drive']}"   # local date (EST / EDT)
            near = [s for s in spots if dist_m(s["lat"], s["lon"], m["lat"], m["lon"]) <= radius_m]
            if near:
                s = min(near, key=lambda s: dist_m(s["lat"], s["lon"], m["lat"], m["lon"]))
            else:
                s = {"pts": [], "days": set(), "drives": set()}
                spots.append(s)
            s["pts"].append((m["lat"], m["lon"]))
            s["days"].add(day)
            s["drives"].add(m["drive"])
            s["lat"] = sum(p[0] for p in s["pts"]) / len(s["pts"])
            s["lon"] = sum(p[1] for p in s["pts"]) / len(s["pts"])
        out = [{"lat": round(s["lat"], 5), "lon": round(s["lon"], 5), "days": sorted(s["days"]),
                "drives": sorted(s["drives"]), "presses": len(s["pts"])}
               for s in spots if len(s["days"]) >= min_days]
        out.sort(key=lambda s: -len(s["days"]))
        return out[:max_spots]

    def _fire_askers(self, c, macs):
        """Those of macs that are a fire department's by what they searched for or joined,
        as the board judges it (fireAsks, airwatch_track.h): their network, or a journal row
        the board already silenced for it (quiet=fire), and never a police agency's network.
        The board logs such a MAYBE as QUIET; a known unit is announced as POLICE, which
        would lift that. This address only: the silence is the device's own."""
        names, silenced = {}, set()
        for part in _parts(macs):
            q = _qs(part)
            for r in c.execute(f"SELECT mac, asked, raw FROM alerts WHERE mac IN ({q})", part):
                if r["asked"]:
                    names.setdefault(r["mac"], set()).add(r["asked"])
                raw = r["raw"] or ""
                if "quiet=fire" in raw:      # no column for it; read the field, not the text
                    d = logparse.cut_fields(raw[2:])[0] if logparse.cut_short(raw) else logparse.kv(raw[2:])
                    if d.get("quiet") == "fire":
                        silenced.add(r["mac"])
            for table in ("lines", "seen"):
                for r in c.execute(f"SELECT DISTINCT mac, ssid, frames, probes, joined FROM {table} "
                                   f"WHERE kind = 'WIFI' AND mac IN ({q})", part):
                    searched = wifi_names(r["ssid"], r["frames"], r["probes"], None, True)[1]
                    joined = set((r["joined"] or "").split("|"))
                    names.setdefault(r["mac"], set()).update(searched | joined)
        return {m for m in set(names) | silenced
                if (m in silenced or any(fleet.fire_search_name(n) for n in names.get(m, ())))
                and not any(fleet.beats_fleet(n) for n in names.get(m, ()))}

    @cached
    def known_units(self, forget=(), moved_m=1609, max_units=16):
        """Known police units: one exact device that was alerting at an encounter
        where the owner saw police, and that has since been heard at least
        moved_m (a mile) away - it moves, so it is in a vehicle or carried, not
        a building's router that happens to sit near a spot where police park.
        Alerting at the press is what counts (ALERT lines). One that had ended up
        to 90 s before (EARLIER: a camera passed a mile back, no longer in range
        when the owner saw the police car) counts less: it can be the second
        sighting of a device that was alerting at the press of another, never
        the only evidence, and never the device that "led". One the board was
        only tracking does not count at all; one that cannot be told from an
        alert shown without sound (see SHOWN_SQL) is no evidence for itself, but
        is still a second device under the lead, and still weighs against at a
        "nothing there" press.
        Never: a device silenced as Fire/EMS, a fire department's laptop (the
        journal says quiet=fire, or it searched for or joined their network, and
        for no police agency's: _fire_askers), one alerting at as many "nothing
        there" encounters as confirmed ones (at the press, both, and both counted
        for the router: all its radios together), a changing
        (random) address, or one on the forget list. The board
        alerts on these exact addresses (and their other radios) as POLICE,
        whatever signature they match. So the radios of one router are one
        device here too (mac_siblings): two of them under the lead are one unit
        that led, not two that cannot be told apart (one router as the board
        sees one, _one_router: three of a fleet's batch, addresses chained a
        few apart, are still three that cannot be told apart); and a router is no unit
        when any radio of it was silenced as Fire/EMS or is on the forget list
        (a fire engine's hidden 5 GHz radio was announced as POLICE while its
        named 2.4 GHz radio was on record as a fleet's)."""
        forget = {f.upper() for f in forget}
        when = self.drive_when()
        with self.db() as c:
            marks = {m["id"]: m for m in self._marks(c)}
            hit = {i for i, m in marks.items() if m["kind"] == "hit"}
            false = {i for i, m in marks.items() if m["kind"] == "false"}
            enc = encounters(marks.values())
            seen, bad, label, at_hit, at_false, at_press, under = {}, set(), {}, {}, {}, {}, {}
            fleets = set()      # silenced as Fire / EMS / transit: these, and their other radios, are never units
            for r in c.execute(f"SELECT mark_id, kind, mac, tier, label, best, rssi, {SHOWN_SQL} AS was_shown, "
                               f"{MAYBE_SHOWN_SQL} AS maybe_shown FROM lines WHERE kind IN ('ALERT','EARLIER')"):
                announced, maybe = r["was_shown"], r["maybe_shown"]    # only tracked: neither
                if maybe and r["kind"] == "ALERT" and r["tier"] in ("HIGH", "LOW") and r["mark_id"] in hit:
                    under.setdefault(r["mark_id"], []).append(r)      # alerting at the press, or may have been
                if announced and r["tier"] in ("HIGH", "LOW") and r["mark_id"] in hit:
                    seen.setdefault(r["mac"], set()).add(r["mark_id"])
                    label.setdefault(r["mac"], r["label"])
                    if r["kind"] == "ALERT":           # alerting at the press, not ended before it
                        at_press.setdefault(r["mac"], set()).add(r["mark_id"])
                        at_hit.setdefault(r["mark_id"], []).append(r)
                # "Nothing there" is about what was alerting when it was pressed
                # (ALERT), not what ended up to 90 s before (EARLIER: a camera
                # passed a mile back); and one such press weighs against the
                # confirmed encounters, it does not cancel them all (below).
                if r["mark_id"] in false and r["kind"] == "ALERT" and maybe and r["tier"] in ("HIGH", "LOW", "ECHO"):
                    at_false.setdefault(r["mac"], set()).add(enc[r["mark_id"]])
                if r["tier"] == "IGNORED_FLEET":           # a Fire / EMS / transit fleet: never a police unit
                    fleets.add(r["mac"])
            for r in c.execute("SELECT DISTINCT mac FROM lines WHERE alerted = 'IGNORED_FLEET'"):
                fleets.add(r["mac"])
            # Merely alerting alongside the real thing is not enough (a fleet
            # router passing at the same moment): the device must have LED the
            # encounter - the only device alerting under the mark's lead label
            # (with several, say "Cradlepoint GW" twice, which one was police
            # can't be told) - or have alerted at two separate confirmed encounters,
            # at one of them at least still alerting at the press.
            led = set()
            led_at = {}
            for mid, rows in at_hit.items():
                lead = marks[mid].get("lead")
                cands = {r["mac"] for r in rows if lead and r["label"] == lead}
                # ... counting one that may have been shown too: it is not promoted, but it
                # makes two, and which of the two was police can't be told
                rivals = {r["mac"] for r in under.get(mid, ()) if lead and r["label"] == lead}
                # (one device, not one address: a patrol car's hotspot on 2.4 and 5 GHz is
                # two addresses under the lead and one car, as in _led_police)
                # - every two of them radios of each other, not a chain of a fleet's batch
                if cands and _one_router(cands | rivals):
                    led |= cands
                    for m in cands:
                        led_at.setdefault(m, set()).add(mid)
            seen = {m: ids for m, ids in seen.items()
                    if m in led or (m in at_press and len({enc[i] for i in ids}) >= 2)}
            # As many "nothing there" encounters as confirmed ones: not a unit. Counted for
            # the router, all its radios together, like everything else here: with its two
            # radios promoted from one press, the three "nothing there" presses at which
            # only the 2.4 GHz one was alerting left the 5 GHz one a unit with nothing
            # against it, and the board announces both as POLICE from either entry.
            against = {}
            for m in seen:
                encs = set().union(*(at_false[r] for r in _radios(m, at_false)))
                against[m] = len(encs)
                if encs and len(encs) >= len({enc[i] for r in _radios(m, at_press) for i in at_press[r]}):
                    bad.add(m)
            if not seen:
                return []
            # Silenced as Fire / EMS mid-alert: the journal says tier=LOW ended=fleet (it
            # never writes IGNORED_FLEET), or the name it broadcast is a fleet's by the
            # rules. Asked of every address in the journal, not only the candidates: the
            # radio on record as a fleet's is usually the named one, the candidate the
            # hidden one beside it.
            fleets |= {r[0] for r in c.execute("SELECT DISTINCT mac FROM alerts "
                                               "WHERE tier IN ('IGNORED_FLEET','SILENCED') OR ended = 'fleet'")}
            is_fleet = {}       # each name is judged once
            for r in c.execute("SELECT DISTINCT mac, ssid FROM alerts WHERE ssid IS NOT NULL AND ssid != ''"):
                if r["ssid"] not in is_fleet:
                    is_fleet[r["ssid"]] = fleet.decide(r["ssid"])[0] == "fleet"
                if is_fleet[r["ssid"]]:
                    fleets.add(r["mac"])
            fire = self._fire_askers(c, list(seen))
            q = ",".join("?" * len(seen))
            pts, last, latest, ssid = {}, {}, {}, {}
            for r in c.execute(f"SELECT mac, drive, time, tier, ended, ssid, lat, lon, from_lat, from_lon, to_lat, to_lon "
                               f"FROM alerts WHERE mac IN ({q})", list(seen)):
                for la, lo in ((r["lat"], r["lon"]), (r["from_lat"], r["from_lon"]), (r["to_lat"], r["to_lon"])):
                    if la is not None:
                        pts.setdefault(r["mac"], []).append((la, lo, r["drive"]))
                last[r["mac"]] = max(filter(None, (last.get(r["mac"]), r["time"])), default=None)
                # for the order only: an alert with no clock time is not thereby the oldest
                latest[r["mac"]] = max(latest.get(r["mac"], (0,)), newest_key(when, r["time"], r["drive"], 0))
                if r["ssid"]:
                    ssid[r["mac"]] = r["ssid"]
            # A Bluetooth random address is marked by addr= in the log, not by the Wi-Fi
            # "locally administered" bit is_random() tests: half of them passed as fixed
            # addresses and one that led a single police press became a known unit, though
            # it changes and is never heard again. What the log says wins, from a mark's
            # device line or from the full record; an alert heard over Bluetooth with no
            # addr= anywhere (pressed after the device line was gone, or it was lost) is
            # judged by is_random() as before, so a real unit with a maker's address is
            # not dropped for want of that line.
            public_ble = {r["mac"] for r in c.execute(
                f"SELECT DISTINCT mac FROM lines WHERE mac IN ({q}) AND kind='BLE' AND addr='public' "
                f"UNION SELECT DISTINCT mac FROM seen WHERE mac IN ({q}) AND kind='BLE' AND addr='public'", list(seen) * 2)}
            ble_random = {r["mac"] for r in c.execute(
                f"SELECT DISTINCT mac FROM lines WHERE mac IN ({q}) AND kind='BLE' AND addr IS NOT NULL AND addr != 'public' "
                f"UNION SELECT DISTINCT mac FROM seen WHERE mac IN ({q}) AND kind='BLE' AND addr IS NOT NULL "
                "AND addr != 'public'", list(seen) * 2)}
        out = []
        for mac, mids in seen.items():
            if (mac in bad or mac in fire or _or_radio(mac, fleets) or _or_radio(mac.upper(), forget)
                    or ((is_random(mac) or mac in ble_random) and mac not in public_ble)):
                continue
            p = pts.get(mac, [])
            span = _span_m(p, moved_m) if len(p) > 1 else 0
            if span < moved_m:
                continue
            n_enc = len({enc[i] for i in mids})
            out.append({"mac": mac, "label": label.get(mac), "ssid": ssid.get(mac), "vendor": self.vendor(mac),
                        # of the confirmed sightings: at how many it had ended before the press
                        "ended_before": n_enc - len({enc[i] for i in at_press.get(mac, ())}),
                        "confirmed": n_enc, "confirmed_drives": sorted({marks[i]["drive"] for i in mids}),
                        # why it was promoted: the presses, and the rule that let it in
                        "presses": sorted((marks[i]["drive"], marks[i]["mark"]) for i in mids),
                        "leads": sorted({marks[i].get("lead") or "" for i in mids} - {""}),
                        "why": "alerted at 2+ police sightings" if n_enc >= 2 else "the only alert under the lead at one police sighting",
                        "one_press": n_enc < 2,
                        "against": against[mac],     # "nothing there" sightings it (any radio of it) was alerting at
                        "drives": sorted({x[2] for x in p}), "span_m": round(span), "last": last.get(mac)})
        out.sort(key=lambda e: latest.get(e["mac"], (0,)), reverse=True)     # newest first ...
        out.sort(key=lambda e: -e["confirmed"])                  # ... within the most confirmed
        return out[:max_units]

    @cached
    def le_sites(self, keep=(), min_days=2, min_ratio=0.8, radius_m=300):
        """Agency networks that are always at the same spot: an LE site (a State
        Police office, a campus police building). The owner's choice: no beep for
        one that is stationary and always there. All of: every label it alerted
        under is an agency network name (SITE_LABELS; an old "Govt laptop" that
        broadcast rather than searched counts); it alerted on its network NAME
        only - never its address, WPS or Bluetooth; stationary (fixed(): 3+
        drives within radius_m); on min_days different days; heard on min_ratio
        of the drives that passed its spot and could hear its band; never seen moving; not on the keep
        list (neither it nor another radio of it, both). Unlike auto_quiet(), a police mark nearby does not stop it: police
        near a police site is expected. But never one that was the only device
        alerting under the lead when the owner pressed "police" (_led_police),
        nor another radio of it: a
        patrol car's hotspot at its usual spot looks just like a building's
        network to everything above, and the press says which it was. (It can
        still be quieted by hand from the alert journal.) The board silences that one radio (and
        its siblings) at that spot only: anything else there - an Axon camera, a
        radio - alerts as usual, and the same name anywhere else alerts."""
        keep = {k.upper() for k in keep}
        movers = self._movers()
        with self.db() as c:
            labels, whys, _ssids, days, part = self._said(c)
            led = self._led_police(c)
        passes = self._pass_grid(radius_m)

        def agency_name_only(mac):
            ls, ws = labels.get(mac, set()), whys.get(mac, set())
            cut = part.get(mac, {"label_part": (), "why_part": ()})     # what its cut lines began to say
            if not ls or any(t in w for w in ws | set(cut["why_part"]) for t in ("PRF_", "WPS_", "BLE_", "PROBE")):
                return False
            if not all(any(n.startswith(l) for n in SITE_LABELS + ("Govt laptop",)) for l in cut["label_part"]):
                return False
            return all(l in SITE_LABELS or l == "Govt laptop" for l in ls)
        out = []
        for f in self.fixed():
            mac = f["mac"]
            # (led, or another radio of what led: the board silences a site's siblings with it,
            # so listing the 5 GHz radio silenced the 2.4 GHz one that led the press)
            # The same for "never seen moving" and the keep list: one radio heard
            # travelling 5 km, or kept alerting by the owner, and the router is no site.
            if (not f["stationary"] or not agency_name_only(mac) or _or_radio(mac, keep)
                    or _or_radio(mac, movers) or _or_radio(mac, led)):
                continue
            if len(days.get(mac, ())) < min_days:
                continue
            heard, passed = self._heard_of_passed(f, passes, radius_m)
            ratio = len(heard) / max(len(passed), 1)
            if ratio < min_ratio:
                continue
            out.append({"mac": mac, "lat": f["lat"], "lon": f["lon"], "ssid": f["ssid"], "label": f["label"],
                        "drives": len(f["drives"]), "days": len(days[mac]), "passed": len(passed),
                        "ratio": round(ratio, 2), "spread_m": f["spread_m"],
                        "near_police_m": f["near_police_m"]})
        out.sort(key=lambda e: (-e["drives"], e["mac"]))
        return out

    def moves(self, place_m=500, min_places=3, with_you_m=1000):
        """Devices heard in several separate places: a vehicle, not a building.
        place_m apart counts as another place; min_places needed to be listed.
        'with you' = on one drive it was heard at places with_you_m or more apart
        (it travelled the same way you did, for a while). Randomised addresses
        (phones) are left out unless they alerted. Review only: changes nothing.
        The device page asks for 2 places, the rest for 3: both come from one
        computation (for 2), filtered here."""
        base = self._moves(place_m, min(min_places, 2), with_you_m)
        return [e for e in base if e["places"] >= min_places][:MOVES_SHOWN]

    def _all_moves(self):
        """Every device heard at 2 or more places, however many there are. moves()
        is cut to MOVES_SHOWN rows for the page, and the first to fall off are the
        ones with the fewest places: a router that left its spot once. The rules
        that must never silence a mover (_movers) and the notes on a device read
        this instead. The same computation as moves() asks for: nothing is done twice."""
        return self._moves(500, 2, 1000)

    @cached
    def _moves(self, place_m, min_places, with_you_m):
        when = self.drive_when()
        with self.db() as c:
            pts = {}    # mac -> [(drive, time, lat, lon)]
            for r in c.execute("SELECT drive, time, mac, lat, lon, from_lat, from_lon, to_lat, to_lon FROM alerts"):
                for la, lo in ((r["lat"], r["lon"]), (r["from_lat"], r["from_lon"]), (r["to_lat"], r["to_lon"])):
                    if la is not None:
                        pts.setdefault(r["mac"], []).append((r["drive"], r["time"], la, lo))
            # A line without its own at= is placed where the mark / sample was
            # saved - only if the board had driven at most 150 m since it last heard
            # the device (it can be heard up to 30 s, ~1 km, earlier).
            for r in c.execute("SELECT m.drive, m.time, l.mac, COALESCE(l.at_lat, m.lat) AS lat, "
                               "COALESCE(l.at_lon, m.lon) AS lon FROM lines l JOIN marks m ON m.id = l.mark_id "
                               "WHERE l.kind IN ('WIFI','BLE','ALERT','EARLIER') AND COALESCE(l.at_lat, m.lat) IS NOT NULL "
                               "AND (l.at_lat IS NOT NULL OR m.mph IS NULL OR l.ago_ms IS NULL "
                               "     OR m.mph * 0.44704 * l.ago_ms / 1000.0 <= 150)"):
                pts.setdefault(r["mac"], []).append((r["drive"], r["time"], r["lat"], r["lon"]))
            alerted = {}
            for r in c.execute("SELECT mac, tier FROM alerts WHERE tier IN ('HIGH','LOW','ECHO')"):
                alerted[r["mac"]] = strongest_tier((alerted.get(r["mac"]), r["tier"]))
            # The full record, for what alerted or was at a police press (all of
            # it would be every house on every drive): where each was strongest.
            police = [m["id"] for m in self._marks(c) if m["saw_effective"] == "POLICE"]
            ask = set(alerted)
            for part in _parts(police):
                ask |= {r[0] for r in c.execute("SELECT DISTINCT mac FROM lines WHERE kind IN ('WIFI','BLE') "
                                                f"AND mark_id IN ({_qs(part)})", part)}
            # (Their times stay numbers until the end: writing each of a fixed router's
            # hundreds of stays as text took longer than everything else here.)
            for mac, rows in self._record_of(c, ask).items():
                for r in rows:
                    t = r["t0"] + r["start"] if r["t0"] is not None else None
                    if r["lat"] is not None:
                        pts.setdefault(mac, []).append((r["drive"], t, r["lat"], r["lon"]))
                    if r["from_lat"] is not None:     # where the stay began: the other end of it
                        pts.setdefault(mac, []).append((r["drive"], t, r["from_lat"], r["from_lon"]))
            # the ones that qualify (heard in enough places), before anything else is looked up
            # Places: in order, a point more than place_m from every place so far
            # starts a new one. The same as before, but only the places in the
            # cells around a point are measured, and a position already seen
            # (many lines share their mark's) is skipped: it can't start a place.
            keep = {}
            for mac, p in pts.items():
                vendor = self.vendor(mac)
                if vendor == "(random)" and mac not in alerted:
                    continue
                spots = list(dict.fromkeys((la, lo) for _d, _t, la, lo in p))   # in order, once each
                if len(spots) < min_places:
                    continue
                places = []
                grid = _Grid(place_m, max(abs(x[0]) for x in spots))
                for la, lo in spots:
                    if all(dist_m(la, lo, q[0], q[1]) > place_m for q in grid.near(la, lo)):
                        places.append((la, lo))
                        grid.add(la, lo)
                if len(places) >= min_places:
                    keep[mac] = (vendor, places)
            # the newest label / name / network name each of those showed, and which radio
            # (kind is also ALERT / EARLIER, so MAX(kind) made a BLE device "WIFI"); only
            # their lines, through the mac index, not the whole table
            info = {}
            macs = list(keep)
            for i in range(0, len(macs), 500):
                part = macs[i:i + 500]
                qs = ",".join("?" * len(part))
                for r in c.execute(f"SELECT mac, label, ssid, name FROM lines WHERE mac IN ({qs}) "
                                   "AND (label IS NOT NULL OR ssid IS NOT NULL OR name IS NOT NULL) ORDER BY id", part):
                    e = info.setdefault(r["mac"], {"mac": r["mac"], "label": None, "ssid": None, "name": None, "kind": "WIFI"})
                    for k in ("label", "ssid", "name"):
                        if r[k]:
                            e[k] = r[k]
                # every Bluetooth one, named or not (an unnamed beacon has no row above)
                for r in c.execute(f"SELECT DISTINCT mac FROM lines WHERE mac IN ({qs}) AND (kind = 'BLE' OR src = 'BLE')", part):
                    info.setdefault(r["mac"], {"mac": r["mac"], "label": None, "ssid": None, "name": None})["kind"] = "BLE"
        out = []
        for mac, (vendor, places) in keep.items():
            p = pts[mac]
            by_drive = {}
            for d, t, la, lo in p:
                by_drive.setdefault(d, []).append((la, lo, t))
            with_you = []
            for d, q in by_drive.items():
                span = _span_m(q, with_you_m)
                if span >= with_you_m:
                    with_you.append({"drive": d, "km": round(span / 1000, 1)})
            i = info.get(mac, {})
            hint = any(h in vendor.upper() for h in POLICE_HINTS)
            times = sorted(t for _, t, _, _ in p if t and isinstance(t, str))
            nums = [t for _, t, _, _ in p if t is not None and not isinstance(t, str)]
            if nums:                              # the full record's: the first and last as the logs write them
                times = sorted(times + [_iso(min(nums), 0), _iso(max(nums), 0)])
            out.append({"mac": mac, "vendor": vendor, "label": i.get("label"), "ssid": i.get("ssid") or i.get("name"),
                        "radio": "BLE" if i.get("kind") == "BLE" else "WIFI", "places": len(places),
                        # oldest first, by time: the page shows the last 6
                        "drives": sorted(by_drive, key=lambda d: (when(d)[1], d)), "with_you": sorted(with_you, key=lambda x: -x["km"]),
                        "alerted": alerted.get(mac), "hint": hint, "first": times[0] if times else None,
                        "last": times[-1] if times else None,
                        "lat": places[0][0], "lon": places[0][1]})
        out.sort(key=lambda e: (not (e["alerted"] or e["hint"]), not e["with_you"], -e["places"]))
        return out

    @staticmethod
    def _record_of(c, macs):
        """The full record's stays of these devices: {mac: [row]}, in time order."""
        out = {}
        for part in _parts(sorted(macs)):
            for r in c.execute("SELECT mac, drive, t0, start, dur, lat, lon, from_lat, from_lon FROM seen "
                               f"WHERE mac IN ({_qs(part)}) ORDER BY drive, start", part):
                out.setdefault(r["mac"], []).append(r)
        return out

    @staticmethod
    def _spots(rows, lengths, near_m=300, place_m=500):
        """Where the full record had one device, for _elsewhere(): worked out once per
        device. rows = its stays (_record_of), lengths = {drive: how long it was, s}.
        A drive it came along on is left out of the places: in range from the start, and
        for ten minutes or a quarter of the drive in all. In range only as you left is
        not that: a neighbour's car can be parked there and be met elsewhere too."""
        by_drive = {}
        for r in rows:
            by_drive.setdefault(r["drive"], []).append(r)
        mine = set()
        for d, rs in by_drive.items():
            total = sum(r["dur"] or 0 for r in rs)
            if min(r["start"] for r in rs) < SINCE_START_S and total >= min(600, lengths.get(d, 0) / 4):
                mine.add(d)
        pts = list(dict.fromkeys((round(r["lat"], 4), round(r["lon"], 4), r["drive"])      # ~10 m: once each
                                 for r in rows if r["lat"] is not None and r["drive"] not in mine))
        lat = max((abs(p[0]) for p in pts), default=0)
        centres, places = _Grid(place_m, lat), []         # places: [(lat, lon, drive)] of each
        for la, lo, d in pts:
            i = next((q[2] for q in centres.near(la, lo) if dist_m(la, lo, q[0], q[1]) <= place_m), None)
            if i is None:
                i = len(places)
                places.append([])
                centres.add(la, lo, i)
            places[i].append((la, lo, d))
        return {"rows": rows, "drives": set(by_drive), "mine": mine, "pts": pts, "places": places,
                "near_m": near_m, "place_m": place_m}

    @staticmethod
    def _elsewhere(spots, drive, uptimes, at, off_m=0.0):
        """What the full record says about a device heard at a press on this drive:
        spots = where it was (_spots), at = where the press (or the device's own line)
        was, give or take off_m (how far you drove since it was heard). Its other
        drives; on how many of those it was at this same spot (a house, a parked car),
        in how many other places it was heard (it moves), and whether it usually comes
        with you."""
        if not spots:
            return {"record_drives": 0, "same_spot_drives": 0, "other_places": 0, "with_you": False}
        for r in spots["rows"]:  # where the record had it strongest around the press: closer than the press itself
            if (r["drive"] == drive and r["lat"] is not None
                    and any(u is not None and r["start"] - 30 <= u <= r["start"] + (r["dur"] or 0) + 60 for u in uptimes)):
                at, off_m = (r["lat"], r["lon"]), 0.0
        others, mine = spots["drives"] - {drive}, spots["mine"] - {drive}
        if at and at[0] is not None:
            away = lambda p: dist_m(at[0], at[1], p[0], p[1])
            same = {p[2] for p in spots["pts"] if p[2] != drive and away(p) <= spots["near_m"] + off_m}
            places = sum(any(p[2] != drive and away(p) > spots["place_m"] + off_m for p in pl) for pl in spots["places"])
        else:                    # no position here: one of its places may be this one
            same = ()
            places = max(0, sum(any(p[2] != drive for p in pl) for pl in spots["places"]) - 1)
        return {"record_drives": len(others), "same_spot_drives": len(same), "other_places": places,
                "with_you": len(mine) >= 2 and 2 * len(mine) > len(others)}

    @cached
    def police(self):
        """For each police sighting: what was heard there that is rarely heard
        anywhere else: at other presses, and in the full record of other drives."""
        when = self.drive_when()
        with self.db() as c:
            marks = self._marks(c)
            total = len(marks)
            # per transmitter: distinct snapshots it was heard in, and how many of
            # those were "nothing there" marks (after corrections)
            enc = encounters(marks)
            # counted in encounters: several presses at one sighting are one
            nothing_e = {enc[m["id"]] for m in marks if m["saw_effective"] == "NOTHING"}
            seen_in = {}
            for r in c.execute("SELECT DISTINCT mac, mark_id FROM lines WHERE kind IN ('WIFI','BLE')"):
                if r["mark_id"] in enc:
                    seen_in.setdefault(r["mac"], set()).add(enc[r["mark_id"]])
            counts = {mac: (len(ids), len(ids & nothing_e)) for mac, ids in seen_in.items()}
            groups = {}
            for m in marks:
                if m["saw_effective"] == "POLICE":
                    groups.setdefault(enc[m["id"]], []).append(m)
            out = []
            at_police = set()
            for part in _parts([m["id"] for ms in groups.values() for m in ms]):
                at_police |= {r[0] for r in c.execute("SELECT DISTINCT mac FROM lines WHERE kind IN ('WIFI','BLE') "
                                                      f"AND mark_id IN ({_qs(part)})", part)}
            lengths = dict(c.execute("SELECT drive, MAX(start + COALESCE(dur, 0)) FROM seen GROUP BY drive").fetchall())
            record = {mac: self._spots(rows, lengths) for mac, rows in self._record_of(c, at_police).items()}
            for ms in sorted(groups.values(), reverse=True,
                             key=lambda g: newest_key(when, g[0]["time"], g[0]["drive"], g[0]["uptime"] or 0)):
                m = ms[0]
                best = {}
                ids = ",".join(str(x["id"]) for x in ms)
                up = {x["id"]: x["uptime"] for x in ms}
                for l in c.execute(f"SELECT * FROM lines WHERE mark_id IN ({ids}) AND kind IN ('WIFI','BLE')"):
                    if not l["alerted"] and since_start(l["first_ms"], up.get(l["mark_id"])):
                        continue                 # it came with you (SINCE_START_S)
                    n, nothing = counts.get(l["mac"], (1, 0))
                    vendor = self.vendor(l["mac"], l["cid"], l["adv"])
                    hint = any(h in vendor.upper() for h in POLICE_HINTS) or l["alerted"] in ALERT_TIERS
                    home = bool(HOME_SSID.match(l["ssid"] or "")) or any(h in vendor.upper() for h in HOME_VENDOR)
                    # rare = heard in few other marks; strong = close to you; home gear ranks down;
                    # heard for a while WHILE MOVING = more likely in the vehicle than a house
                    # you passed (a 1 s blip). Stopped, everything nearby is heard long: no weight.
                    move_w = min(1.0, max(0.0, ((m["mph"] or 0) - 5) / 15))
                    heard = min(l["secs"] or 0, 15) / 3 * move_w
                    # The full record of other drives. Only ever at this same spot: a house you
                    # pass, so less rare. Not for police-type gear (officers park in the same
                    # spots), and never for being heard in several places: a patrol car on your
                    # route is, so that is a lead, not a reason to rank it lower.
                    # (A line without its own position was heard up to 30 s, ~1 km, before the press.)
                    own = l["at_lat"] is not None
                    rec = self._elsewhere(record.get(l["mac"]), m["drive"], up.values(),
                                          (l["at_lat"], l["at_lon"]) if own else (m["lat"], m["lon"]),
                                          0.0 if own else (m["mph"] or 0) * 0.44704 * (l["ago_ms"] or 0) / 1000)
                    known = 0
                    if not hint:
                        known = (4 if rec["with_you"] else
                                 rec["same_spot_drives"] if not rec["other_places"] else 0)
                    score = ((3.0 if hint else 0) - (3.0 if home and not hint else 0)
                             + max(0, 4 - (n - 1) - known) + max(0, ((l["rssi"] or -100) + 90) / 10) + heard)
                    if l["mac"] in best and best[l["mac"]]["score"] >= score:
                        continue          # the press where it scored best
                    best[l["mac"]] = {"mac": l["mac"], "kind": l["kind"], "rssi": l["rssi"], "ssid": l["ssid"],
                                      "name": l["name"], "vendor": vendor, "frames": l["frames"], "peer": l["peer"],
                                      "alerted": l["alerted"], "other_marks": n - 1, "nothing_marks": nothing or 0,
                                      "secs": l["secs"], "hint": hint, "score": round(score, 1), **rec,
                                      # at a police sighting and in other places, and nothing alerts on it
                                      "lead": bool(rec["other_places"] and not rec["with_you"] and not home
                                                   and l["alerted"] not in ALERT_TIERS and not is_random(l["mac"]))}
                cand = sorted(best.values(), key=lambda x: -x["score"])
                kinds = {x["kind"] for x in ms}
                out.append({"id": m["id"], "drive": m["drive"], "mark": m["mark"],
                            "presses": [x["mark"] for x in ms],
                            "kind": "hit" if "hit" in kinds else m["kind"],
                            "time": m["time"], "lat": m["lat"], "lon": m["lon"], "mph": m["mph"],
                            "lead": m["lead"], "alerting": m["alerting"], "candidates": cand[:25]})
            return {"sightings": out, "total_marks": total, "encounters": len(set(enc.values()))}

    @cached
    def performance(self):
        """How the detector did against your presses, counted in encounters (presses
        within 2 minutes on one drive that say the same thing are one): police
        sightings with an alert (hit) or without (miss), "nothing there" presses
        with an alert (false alarm) or without; split by what was listening (both
        helper boards, or the main board alone) and, for hits, by the radio the
        alert came on. From the full record: how long after a device was first heard
        it alerted. Counts, not a probability: misses are only known where you pressed."""
        # Every drive's capture health, not the Board tab's newest 30 of each car:
        # with those, an older drive read as "unknown (older firmware)" and a miss
        # while a helper board was down as "nothing police-type heard".
        health = {r["drive"]: r for r in self._drops_all()}
        when = self.drive_when()

        def setup(drive):
            h = health.get(drive)
            if not h or not h.get("health"):
                return "unknown (older firmware)"
            both = all(t in h and not h[t].get("missing") for t in ("bt", "c5"))
            # no helper fields: a one-board build, or firmware from before helpers reported
            name = "three boards" if both else "no helper data" if not ("bt" in h or "c5" in h) else "helper missing"
            return name + ("" if not h.get("incomplete") else ", incomplete")

        def band(src, ch):
            return "Bluetooth" if src == "BLE" else "5 GHz" if (ch or 0) > 14 else "2.4 GHz"

        with self.db() as c:
            marks = [m for m in self._marks(c) if m["kind"] in ("hit", "miss", "false", "none")]
            enc = encounters(marks)
            groups = {}
            for m in marks:
                groups.setdefault(enc[m["id"]], []).append(m)
            alert_lines = {}
            for l in c.execute("SELECT mark_id, mac, label, src, ch, rssi, best, beeped FROM lines WHERE kind = 'ALERT' "
                               f"AND tier IN {BEEP_SQL} AND {SHOWN_SQL}"):
                alert_lines.setdefault(l["mark_id"], []).append(l)
            # at a miss: was police-type gear heard that nothing alerted on (a vendor hint)?
            miss_ids = [m["id"] for m in marks if m["kind"] == "miss"]
            # ... or had something alerted until moments before? At a press with nothing alerting,
            # the board writes what it heard in the last 30 s as ALERT and older as EARLIER (both
            # with ago = since last heard): either kind.
            ended = {}
            for part in _parts(miss_ids):
                for l in c.execute(f"SELECT mark_id, label, ago_ms FROM lines WHERE kind IN ('ALERT', 'EARLIER') "
                                   f"AND tier IN {BEEP_SQL} AND {SHOWN_SQL} AND mark_id IN ({_qs(part)})", part):
                    if l["ago_ms"] is not None and (l["mark_id"] not in ended or l["ago_ms"] < ended[l["mark_id"]][0]):
                        ended[l["mark_id"]] = (l["ago_ms"], l["label"])
            hinted = {}
            for part in _parts(miss_ids):
                for l in c.execute(f"SELECT mark_id, mac, cid, adv FROM lines WHERE kind IN ('WIFI','BLE') "
                                   f"AND mark_id IN ({_qs(part)})", part):
                    v = self.vendor(l["mac"], l["cid"], l["adv"]).upper()
                    if any(h in v for h in POLICE_HINTS):
                        hinted.setdefault(l["mark_id"], set()).add(self.vendor(l["mac"], l["cid"], l["adv"]))
            # Alerts the journal says made no sound: held back while stopped (it had beeped
            # there already) or this car's ALERT_SOUND setting. {(drive, device): [(up, end)]}
            silent = {}
            for a in c.execute("SELECT drive, mac, up, dur FROM alerts WHERE hushed = 1 OR sound_off = 1"):
                silent.setdefault((a["drive"], a["mac"]), []).append((a["up"] or 0, (a["up"] or 0) + (a["dur"] or 0)))
            with_record = c.execute("SELECT COUNT(DISTINCT drive) FROM seen").fetchone()[0]
            # each alert with the start of its device's stay (the latest one begun by then):
            # only alerting devices' rows, matched in SQLite (seen_mac index)
            alerts = c.execute(f"SELECT a.src, a.ch, a.up, MAX(s.start) AS start FROM alerts a "
                               f"JOIN seen s ON s.drive = a.drive AND s.mac = a.mac AND s.start <= COALESCE(a.up, 0) + 2 "
                               f"WHERE a.tier IN {BEEP_SQL} GROUP BY a.id").fetchall()

        def unheard(m, l):
            """This device's alert made no sound: the mark's own line says so (beeped=no on a
            line that was shown: also the board muted, which the journal's two flags do not
            cover), or the journal's line for it around the press does."""
            u = m["uptime"]
            return l["beeped"] == 0 or any(u is None or up - 5 <= u <= end + MARK_REACH_S for up, end in silent.get((m["drive"], l["mac"]), ()))

        tot = {"police": 0, "hit": 0, "miss": 0, "nothing": 0, "false": 0, "quiet": 0, "hit_silent": 0}
        by_setup, by_band, misses, falses, silent_hits = {}, {}, [], [], []
        for ms in groups.values():
            m0 = min(ms, key=lambda m: (m["uptime"] or 0, m["mark"]))
            kinds = {m["kind"] for m in ms}
            police = kinds & {"hit", "miss"}
            kind = ("hit" if "hit" in kinds else "miss") if police else ("false" if "false" in kinds else "quiet")
            row = by_setup.setdefault(setup(m0["drive"]), {"police": 0, "hit": 0, "miss": 0, "nothing": 0, "false": 0,
                                                           "quiet": 0, "hit_silent": 0})
            for t in (tot, row):
                t["police" if police else "nothing"] += 1
                t[kind] += 1
            info = {"drive": m0["drive"], "mark": m0["mark"], "presses": sorted(m["mark"] for m in ms),
                    "time": m0["time"], "mph": m0["mph"], "lead": m0["lead"], "setup": setup(m0["drive"])}
            if kind == "hit":
                # Detected, but was it heard? Every device alerting at the presses had its
                # sound held back: the board showed it, and the driver was not told in time.
                at = [(m, l) for m in ms for l in alert_lines.get(m["id"], [])]
                if at and all(unheard(m, l) for m, l in at):
                    tot["hit_silent"] += 1
                    row["hit_silent"] += 1
                    silent_hits.append(info)
                lines = [l for m in ms for l in alert_lines.get(m["id"], [])]
                lead = [l for l in lines if m0["lead"] and l["label"] == m0["lead"]] or lines
                if lead:
                    l = max(lead, key=lambda l: l["best"] if l["best"] is not None else (l["rssi"] or -127))
                    b = band(l["src"], l["ch"])
                    by_band[b] = by_band.get(b, 0) + 1
            elif kind == "miss":
                makers = sorted(set().union(*(hinted.get(m["id"], set()) for m in ms)))
                st = info["setup"]
                last = min((ended[m["id"]] for m in ms if m["id"] in ended), default=None)
                info["ended_s"] = round(last[0] / 1000) if last else None
                info["ended_label"] = last[1] if last else None
                info["why"] = (f"just missed: an alert ended {JUST_MISSED_S} s or less before the press"
                               if last and last[0] <= JUST_MISSED_S * 1000
                               else "capture incomplete: can't be judged" if "incomplete" in st or "missing" in st
                               else "police-type maker heard, nothing alerted" if makers
                               else "nothing police-type heard")
                info["makers"] = makers[:6]
                misses.append(info)
            elif kind == "false":
                falses.append(info)

        delays = {}
        for a in alerts:
            delays.setdefault(band(a["src"], a["ch"]), []).append(max(0, (a["up"] or 0) - (a["start"] or 0)))

        def pct(a, b):
            return round(100 * a / b) if b else None

        def spread(v):
            v = sorted(v)
            return {"alerts": len(v), "median_s": v[len(v) // 2], "p90_s": v[min(len(v) - 1, (len(v) * 9) // 10)],
                    "over_5s": sum(x > 5 for x in v)}
        why = {}
        for e in misses:
            why[e["why"]] = why.get(e["why"], 0) + 1
        return {"police": tot["police"], "hit": tot["hit"], "miss": tot["miss"], "hit_rate": pct(tot["hit"], tot["police"]),
                # of the hits: shown on the board but not sounded (the mark's beeped=no, the journal's hushed= / sound=off)
                "hit_silent": tot["hit_silent"], "hit_heard": tot["hit"] - tot["hit_silent"],
                "silent_hits": newest_of_each_car(silent_hits, when),
                "miss_why": why,
                "nothing": tot["nothing"], "false": tot["false"], "quiet": tot["quiet"],
                "false_rate": pct(tot["false"], tot["nothing"]),
                "by_setup": [dict(setup=k, hit_rate=pct(v["hit"], v["police"]), false_rate=pct(v["false"], v["nothing"]), **v)
                             for k, v in sorted(by_setup.items(), key=lambda kv: -(kv[1]["police"] + kv[1]["nothing"]))],
                "hits_by_band": by_band,
                "delay": {"drives": with_record, "by_band": {k: spread(v) for k, v in sorted(delays.items())}},
                "misses": newest_of_each_car(misses, when),
                "false_alarms": newest_of_each_car(falses, when)}

    @cached
    def channels(self):
        """Wi-Fi channels heard: for devices that say which channel they are on
        (apch=), how many, and how many were caught while the board was tuned
        to a different channel (off-centre). Decides the channel plan from data."""
        out = {}
        with self.db() as c:
            for r in c.execute("SELECT apch, ch, mac FROM lines WHERE kind = 'WIFI' AND apch IS NOT NULL"):
                e = out.setdefault(r["apch"], {"channel": r["apch"], "macs": set(), "off": set()})
                e["macs"].add(r["mac"])
                if r["ch"] is not None and r["ch"] != r["apch"]:
                    e["off"].add(r["mac"])
        return [{"channel": k, "band": "2.4" if k <= 14 else "5", "devices": len(v["macs"]),
                 "off_centre": len(v["off"])}
                for k, v in sorted(out.items()) if 1 <= k <= 177]

    @cached
    def scorecard(self):
        """Per signature label: how often it alerted, and how its alerts lined up
        with what you marked. For keeping, demoting or deleting signatures."""
        with self.db() as c:
            marks = {m["id"]: m for m in self._marks(c)}
            rows = {}

            enc = encounters(marks.values())

            # one row per label AND what it rested on: a direct Axon Wi-Fi address,
            # an Axon Bluetooth service and traffic merely sent to an Axon address
            # are different evidence and get their own hit rates
            def row(label, tier, ev):
                key = (label or "(no label)", ev)
                e = rows.setdefault(key, {
                    "label": key[0], "evidence": ev, "tiers": set(), "alerts": 0, "drives": set(),
                    "cluster": 0, "moved": [], "hit": set(), "false": set(), "hit_presses": 0,
                    "false_presses": 0, "macs": set()})
                if tier:
                    e["tiers"].add(tier)
                return e
            for a in c.execute(f"SELECT label, tier, drive, mac, moved, cluster, why, src, best FROM alerts "
                               f"WHERE tier IN {BEEP_SQL}"):
                e = row(a["label"], a["tier"], evidence(a["why"], a["src"], a["best"]))
                e["alerts"] += 1
                e["drives"].add(a["drive"])
                e["macs"].add(a["mac"])
                e["cluster"] += a["cluster"] or 0
                if a["moved"] is not None:
                    e["moved"].append(a["moved"])
            # only lines that actually made a sound: silenced Fire/EMS and quiet routers
            # can't be a false alarm (or a confirmation)
            # A confirmation may be an alert that had ended just before the press
            # (EARLIER, a late press); a false alarm only one still alerting at it
            for l in c.execute("SELECT mark_id, kind, label, tier, why, src, best, rssi FROM lines WHERE kind IN ('ALERT','EARLIER') "
                               f"AND tier IN ('HIGH','LOW','ECHO') AND {SHOWN_SQL}"):
                m = marks.get(l["mark_id"])
                if m and (m["kind"] == "hit" or (m["kind"] == "false" and l["kind"] == "ALERT")):
                    e = row(l["label"], l["tier"], evidence(l["why"], l["src"], l["best"] if l["best"] is not None else l["rssi"]))
                    if enc[m["id"]] not in e[m["kind"]]:
                        e[m["kind"]].add(enc[m["id"]])      # one encounter, however many presses
                    e[m["kind"] + "_presses"] += 1
        out = []
        for e in rows.values():
            mv = sorted(e["moved"])
            hit, false = len(e["hit"]), len(e["false"])
            top = next((t for t in ("HIGH", "LOW", "ECHO") if t in e["tiers"]), None)
            eq, _, unsure = label_info(e["label"])
            out.append({"label": e["label"], "evidence": e["evidence"], "tiers": sorted(e["tiers"]), "alerts": e["alerts"],
                        "equipment": eq, "uncertain": unsure,
                        "strength": strength(top, e["evidence"], e["label"]) if top else None,
                        "hit_presses": e["hit_presses"], "false_presses": e["false_presses"],
                        "drives": len(e["drives"]), "devices": len(e["macs"]), "cluster": e["cluster"],
                        "moved_median": mv[len(mv) // 2] if mv else None, "confirmed": hit, "false": false,
                        "hit_rate": round(100 * hit / (hit + false)) if hit + false else None})
        out.sort(key=lambda r: (-r["alerts"], r["label"]))
        return out

    def map(self):
        with self.db() as c:
            marks = [{"id": m["id"], "drive": m["drive"], "mark": m["mark"], "kind": m["kind"], "time": m["time"],
                      "lat": m["lat"], "lon": m["lon"], "lead": m["lead"]}
                     for m in self._marks(c) if m["lat"] is not None]
            alerts = [dict(r) for r in c.execute(
                "SELECT drive, time, tier, mac, label, ssid, asked, wps, best, lat, lon, from_lat, from_lon, to_lat, to_lon "
                f"FROM alerts WHERE lat IS NOT NULL AND tier IN {BEEP_SQL}")]
        return {"marks": marks, "alerts": alerts, "fixed": [f for f in self.fixed() if f["stationary"]]}

    def drives(self):
        """One row per drive: first / last time anything was logged (marks, background
        samples, alerts), and how many marks, alerts and samples."""
        with self.db() as c:
            rows = [dict(r) for r in c.execute(
                "SELECT drive, MIN(time) AS first, MAX(time) AS last, COUNT(*) AS n, SUM(kind='m') AS marks, "
                "SUM(kind='a') AS alerts, SUM(kind='s') AS samples FROM ("
                " SELECT drive, time, CASE WHEN saw IS 'AUTO' THEN 's' ELSE 'm' END AS kind FROM marks"
                " UNION ALL SELECT drive, time, 'a' FROM alerts"
                ") GROUP BY drive HAVING SUM(kind IN ('m','a')) > 0 ORDER BY drive DESC")]
            # What the drive list shows of each: its alerts by tier and what its marks
            # said. The page used to download the whole journal and every mark for it.
            tiers, kinds = {}, {}
            for r in c.execute("SELECT drive, tier, COUNT(*) AS n FROM alerts GROUP BY drive, tier"):
                tiers.setdefault(r["drive"], {})[r["tier"] or ""] = r["n"]
            for m in self._marks(c):
                kinds.setdefault(m["drive"], []).append(m["kind"])
        seen = self.seen_counts()
        for r in rows:            # the full record (newer boards): how many devices the drive passed
            s = seen.get(r["drive"])
            r["seen_stays"], r["seen_devices"] = (s["stays"], s["devices"]) if s else (None, None)
            r["tiers"], r["mark_kinds"] = tiers.get(r["drive"], {}), kinds.get(r["drive"], [])
        return rows

    def track(self, drive):
        """Where one drive went, as far as the logs tell: background samples (every
        3 min), marks, and where each alert was first heard / strongest / last heard,
        in time order. For the drive map on the review page."""
        pts = []
        with self.db() as c:
            for r in c.execute("SELECT time, lat, lon, mph, saw FROM marks WHERE drive=? AND lat IS NOT NULL", (drive,)):
                pts.append({"time": r["time"], "lat": r["lat"], "lon": r["lon"], "mph": r["mph"],
                            "kind": "sample" if r["saw"] == "AUTO" else "mark"})
            for r in c.execute("SELECT time, dur, lat, lon, from_lat, from_lon, to_lat, to_lon, mph FROM alerts "
                               "WHERE drive=? AND time IS NOT NULL", (drive,)):
                end = iso_plus_s(r["time"], r["dur"]) or r["time"]
                for t, la, lo in ((r["time"], r["from_lat"], r["from_lon"]), (r["time"], r["lat"], r["lon"]),
                                  (end, r["to_lat"], r["to_lon"])):
                    if la is not None:
                        pts.append({"time": t, "lat": la, "lon": lo, "mph": r["mph"], "kind": "alert"})
        pts.sort(key=lambda p: p["time"] or "")
        return pts

    def _feature_keys(self, l, joins_logged):
        """Every detail of one heard device the finder counts: (type, value) pairs.
        l: a mark / sample line row, or a full-record row (same field names)."""
        keys = []
        ssid, frames = l["ssid"], l["frames"] or ""
        if l["kind"] == "WIFI":
            joined, searched = wifi_names(ssid, frames, l["probes"], l["joined"], joins_logged)
            keys += [("Network name", x) for x in joined]
            keys += [("Searched-for name", x) for x in searched]
            for nm in ({ssid} if ssid else set()) | searched | joined:
                pat = name_pattern(nm)
                if pat:
                    keys.append(("Name pattern", pat))
            if l["wps"] and l["wps"].strip(" /"):
                keys.append(("WPS device", l["wps"].strip()))
            for o in (l["vie"] or "").split(","):
                if len(o) == 6:
                    keys.append(("Beacon vendor code", o.upper()))
            if l["fp"]:
                keys.append(("Wi-Fi fingerprint", l["fp"]))
            if l["net"]:
                # The maker with how its network is set up: "Cradlepoint: 5 GHz 20/psk, hidden".
                # Axon tells agencies to set the in-car camera network up as 5 GHz, 20 MHz,
                # WPA2 with a password. An extra network of a router has the same address
                # with the "local" bit set: its maker is read without it.
                mac = l["mac"]
                v = self.vendors.for_mac(mac)
                if v == "(random)":
                    v = self.vendors.for_mac(f"{int(mac[:2], 16) & ~2:02X}{mac[2:]}")
                ch = l["apch"] or l["ch"]
                if v and v != "(random)" and ch:
                    keys.append(("Router settings", f"{v}: {'5' if ch > 14 else '2.4'} GHz {l['net']}"
                                                    + (", hidden" if l["hidden"] else "")))
        else:
            if l["name"] and len(re.sub(r"[^0-9A-Za-z]", "", l["name"])) >= 3:   # not "." junk
                keys.append(("Bluetooth name", l["name"]))
            if l["cid"] and l["cid"].upper() not in ("FFFF", "0000"):   # placeholder IDs
                keys.append(("Bluetooth company", l["cid"].upper()))
            keys += [("Bluetooth service", f"{u:04X}") for u in ble_services(l["adv"])]
            keys += [("Bluetooth maker data", x) for x in ble_maker_data(l["adv"])]
            keys += [("Bluetooth maker data (long)", x) for x in ble_maker_long(l["adv"])]
            keys += [("Bluetooth maker text", x) for x in ble_maker_text(l["adv"])]
            keys += [("Bluetooth service data", x) for x in ble_service_data(l["adv"])]
            keys += [("Bluetooth service (128-bit)", x) for x in ble_services128(l["adv"])]
            if (l["cid"] or "").upper() == "0006" and ble_ms_device(l["adv"]):
                keys.append(("Microsoft device", ble_ms_device(l["adv"])))
        v = self.vendors.for_mac(l["mac"])
        if v and v != "(random)":
            keys.append(("Vendor", v))
        return keys

    def _seen_baseline(self, c, drives, snaps, police, unsure, nothing, wanted, own=frozenset()):
        """The finder's "everywhere else" from the full record: each 30 s window of
        a drive the board was listening in (any stay overlaps it), leaving out the
        5 minutes either side of a police or not-sure press, alerts (with 15 s
        either side) and the 30 s a "nothing there" press covers (it counts as a
        snapshot of its own). Stays that began in the first 2 minutes came with
        you and are left out. Only the wanted features (those heard at a police
        press) are kept: the rest can't be candidates, and with them the memory
        grew with every drive. Windows are bits of one number per drive.
        own: (drive, device) heard at a police or not-sure press of that drive -
        the rest of its stays on that drive are not "elsewhere" (finder()).
        Returns ({drive: windows counted}, {feature key: windows it was in})."""
        W = SEEN_WINDOW_S
        bad = {}                     # drive -> bits of the windows left out
        def bits(first_s, last_s):
            a, b = max(0, first_s // W), last_s // W
            return ((1 << (b - a + 1)) - 1) << a if b >= a else 0
        for i in police | unsure | nothing:
            m = snaps[i]
            if m["drive"] in drives and m["uptime"] is not None:
                u, gap = m["uptime"], SEEN_PRESS_GAP_S
                bad[m["drive"]] = (bad.get(m["drive"], 0)
                                   | (bits(u - W, u) if i in nothing else bits(u - gap, u + gap)))
        for a in c.execute("SELECT drive, up, dur FROM alerts WHERE tier IN ('HIGH','LOW','ECHO') AND up IS NOT NULL"):
            if a["drive"] in drives:
                bad[a["drive"]] = bad.get(a["drive"], 0) | bits(a["up"] - 15, a["up"] + (a["dur"] or 0) + 15)
        windows, feats, memo = {}, {}, {}
        for r in c.execute("SELECT drive, kind, mac, start, dur, ssid, name, cid, svc, adv, wps, vie, fp, frames, "
                           "probes, joined, phone, addr, net, ch, apch, hidden FROM seen WHERE start >= ?", (SINCE_START_S,)):
            ws = bits(r["start"], r["start"] + (r["dur"] or 0)) & ~bad.get(r["drive"], 0)
            if not ws:
                continue
            windows[r["drive"]] = windows.get(r["drive"], 0) | ws
            if (r["drive"], r["mac"]) in own:
                continue
            sig = (r["kind"], r["mac"], r["ssid"], r["name"], r["cid"], r["adv"], r["wps"], r["vie"], r["fp"],
                   r["frames"], r["probes"], r["joined"], r["net"], r["ch"], r["apch"], r["hidden"])
            keys = memo.get(sig)
            if keys is None:                 # probes / joined stay "|"-joined, as in lines
                if len(memo) >= 20000:       # mostly addresses never heard again: don't keep them all
                    memo.clear()
                keys = memo[sig] = [k for k in self._feature_keys(r, True) if k in wanted]
            for k in keys:
                per = feats.setdefault(k, {})
                per[r["drive"]] = per.get(r["drive"], 0) | ws
        count = lambda per: sum(bin(b).count("1") for b in per.values())
        return ({d: count({d: b}) for d, b in windows.items()}, {k: count(per) for k, per in feats.items()})

    @staticmethod
    def _own_places(own, place_of, snaps):
        """own: (police mark id, address) pairs. How many separate places they show;
        one device on one drive is one, however many places you pressed at: it came
        along with you (a car in the next lane)."""
        return min(len({place_of[i] for i, _ in own}), len({(snaps[i]["drive"], mac) for i, mac in own}))

    @staticmethod
    def _police_places(snaps, police):
        """police mark id -> its place (a number; 500 m apart is another place).
        The presses of one sighting are one place: where the first was made. Marks
        without a GPS fix count together as one place (-1)."""
        spots, out, first = [], {}, {}
        enc = encounters(snaps.values())
        for mid in sorted(police, key=lambda i: (snaps[i]["drive"], snaps[i]["uptime"] or 0, snaps[i]["mark"])):
            m = snaps[mid]
            if enc[mid] in first and out[first[enc[mid]]] != -1:
                out[mid] = out[first[enc[mid]]]
                continue
            first[enc[mid]] = mid
            if m["lat"] is None:
                out[mid] = -1
                continue
            for n, p in enumerate(spots):
                if dist_m(m["lat"], m["lon"], p[0], p[1]) <= 500:
                    out[mid] = n
                    break
            else:
                out[mid] = len(spots)
                spots.append((m["lat"], m["lon"]))
        return out

    @staticmethod
    def _passes_without_police(snaps, police, skip=()):
        """police mark id -> the other snapshots taken within PLACE_NEAR_M of it when
        no police were marked (another drive, or PLACE_APART_S from the press).
        These are the passes. Whether a device heard on one of them belongs to the
        place is _part_of_place's question, and it asks more of the press's own drive."""
        others = [(i, m) for i, m in snaps.items() if i not in police and i not in skip and m["lat"] is not None]
        near = {}
        for mid in police:
            p = snaps[mid]
            near[mid] = set() if p["lat"] is None else {
                i for i, m in others
                if not (m["drive"] == p["drive"] and abs((m["uptime"] or 0) - (p["uptime"] or 0)) <= PLACE_APART_S)
                and dist_m(p["lat"], p["lon"], m["lat"], m["lon"]) <= PLACE_NEAR_M}
        return near

    def _part_of_place(self, c, snaps, police, near, at):
        """The (police mark, address) pairs where that exact device was also heard
        near the same spot when no police were marked: a router in a building there,
        not something that came with the police. at: mark id -> addresses heard.
        Random addresses change, so they can't be told and are left alone.
        Only a drive with no police (or not-sure) press that heard it can say so, or
        a "nothing there" press (there you looked). Hearing it again later on such a
        press's own drive says nothing: a parked cruiser passed again on the way
        back is still there, and that made it part of the place and its sighting
        count for nothing, at this press and at another drive's there. A house's
        router heard at the press and on the way back therefore counts as the
        police's own until another drive passes it: the same trade the "everywhere
        else" count makes (finder(): own_devs)."""
        macs = {m for ms in at.values() for m in ms if m and not is_random(m)}
        by_snap = {}
        for part in _parts(sorted(macs)):
            for r in c.execute(f"SELECT DISTINCT mark_id, mac FROM lines WHERE mac IN ({_qs(part)})", part):
                by_snap.setdefault(r["mac"], set()).add(r["mark_id"])
        # (drive, address) heard at a police or not-sure press of that drive: the drive's
        # other hearings of it are the police's own, also for a press of another drive at
        # the same place (the same cruiser at the same trap on two drives, passed again on
        # the way back on each, made each drive's return pass the other's "without police")
        own = {(snaps[i]["drive"], mac) for mac, ids in by_snap.items() for i in ids
               if i in snaps and snaps[i]["saw_effective"] in ("POLICE", "UNSURE")}
        presses = {}
        for i in police:
            presses.setdefault(snaps[i]["drive"], []).append(snaps[i]["uptime"] or 0)
        stays = {}
        for part in _parts(sorted(macs)):
            for r in c.execute(f"SELECT mac, drive, start, dur, lat, lon FROM seen WHERE lat IS NOT NULL "
                               f"AND mac IN ({_qs(part)})", part):
                end = r["start"] + (r["dur"] or 0)
                if all(r["start"] - PLACE_APART_S > u or end + PLACE_APART_S < u for u in presses.get(r["drive"], ())):
                    stays.setdefault(r["mac"], []).append((r["drive"], r["lat"], r["lon"]))
        out = set()
        for mid, ms in at.items():
            p = snaps[mid]
            for mac in ms:
                if mac not in macs:
                    continue
                without = any((snaps[i]["drive"], mac) not in own or snaps[i]["saw_effective"] == "NOTHING"
                              for i in by_snap.get(mac, set()) & near.get(mid, set()))
                if without or p["lat"] is not None and any(
                        (drive, mac) not in own and dist_m(p["lat"], p["lon"], la, lo) <= PLACE_NEAR_M
                        for drive, la, lo in stays.get(mac, ())):
                    out.add((mid, mac))
        return out

    @cached
    def finder(self):
        """Signature finder: every detail logged about the devices in each
        snapshot, counted where you saw police versus everywhere else (other
        marks and background samples). What turns up at police sightings in
        several places and rarely otherwise is a candidate signature.
        Counted by place, not by sighting: police often sit at the same spots, and
        what is always there (a house's router beside one) was heard at every one
        of them. A place counts only through a device that was not also heard there
        without police, and the detail must be more common at police than both
        everywhere else and on the drives past those same places. Moving or parked
        makes no difference: a cruiser running radar counts like one driving."""
        with self.db() as c:
            snaps = {m["id"]: m for m in self._marks(c, samples=True)}
            police = {i for i, m in snaps.items() if m["saw_effective"] == "POLICE"}
            # Background samples taken while something was alerting are left out of
            # the baseline: they would count the alerting device against itself.
            during = {i for i, m in snaps.items() if m["saw"] == "AUTO" and m["type"] == "DURING_ALERT"}
            unsure = {i for i, m in snaps.items() if m["saw_effective"] == "UNSURE"}
            base = set(snaps) - police - during - unsure      # "not sure" is not evidence either way
            # Drives with a full record: their baseline is its 30 s windows instead of
            # their samples. "Nothing there" presses stay: most were made at an alert,
            # which the windows leave out, and they are the best evidence against a
            # signature there is.
            nothing = {i for i in base if snaps[i]["saw_effective"] == "NOTHING"}
            seen_drives = {r[0] for r in c.execute("SELECT DISTINCT drive FROM seen")}
            base = {i for i in base if i in nothing or snaps[i]["drive"] not in seen_drives}
            logs_joins = {i for i, m in snaps.items() if "phone_shed=" in (m["header"] or "")}
            place_of = self._police_places(snaps, police)
            near = self._passes_without_police(snaps, police, during | unsure)
            local = set().union(*near.values()) if near else set()
            at = {}      # police mark -> the addresses heard there
            feats = {}   # (type, value) -> {"police": set(mark ids), "base": set(mark ids), "ex": [...], "caught": bool}
            cols = ("SELECT mark_id, kind, mac, rssi, ssid, name, cid, svc, adv, wps, vie, frames, probes, "
                    "joined, fp, alerted, addr, first_ms, net, ch, apch, hidden, secs, ago_ms FROM lines WHERE kind IN ('WIFI','BLE')")
            # The police presses first: only what was heard there can be a candidate,
            # so the rest is counted for those features alone.
            at_police = (l for p in _parts(sorted(police))
                         for l in c.execute(f"{cols} AND mark_id IN ({_qs(p)}) ORDER BY id", p))
            # The devices heard at a police (or not-sure) press are not also "everywhere
            # else" on that same drive. A parked cruiser passed again on the way back,
            # or one that stayed behind you past the 5 minutes left out around a press,
            # was counted against its own details: in the record's windows, and in the
            # 3-minute samples of drives without one. Nor do they make the place's "heard
            # here without police" count, or the device part of the place. Other drives
            # still count, and so does a "nothing there" press: there you looked.
            own_devs = set()
            for p in _parts(sorted(police | unsure)):
                for l in c.execute(f"SELECT mark_id, mac FROM lines WHERE kind IN ('WIFI','BLE') AND mark_id IN ({_qs(p)})", p):
                    own_devs.add((snaps[l["mark_id"]]["drive"], l["mac"]))
            for l in itertools.chain(at_police, (l for l in c.execute(cols)
                                                  if l["mark_id"] in base or l["mark_id"] in local)):
                mid = l["mark_id"]
                # (nor "here without police" below, and _part_of_place leaves the same hearings out)
                not_elsewhere = mid not in police and mid not in nothing and (snaps[mid]["drive"], l["mac"]) in own_devs
                if not l["alerted"] and since_start(l["first_ms"], snaps[mid]["uptime"]):
                    continue                     # it came with you: says nothing about this place
                keys = self._feature_keys(l, mid in logs_joins)
                q = self._evidence_quality(l) if mid in police else 0.0
                if mid in police:
                    at.setdefault(mid, set()).add(l["mac"])
                for k in keys:
                    if mid in police:
                        feats.setdefault(k, {"police": set(), "base": set(), "ex": [], "caught": False, "macs": set(),
                                             "phone": False, "q": {}, "local": set(), "at": {}, "own_local": set()})
                    elif k not in feats:
                        continue
                    e = feats[k]
                    if not_elsewhere:            # heard at a police press of this drive: not "everywhere else",
                        if mid in local:         # and not "at the place without police" either
                            e["own_local"].add(mid)
                        continue
                    if mid in local:
                        e["local"].add(mid)
                        if mid not in base:
                            continue             # a sample of a drive with a full record: only for its place
                    # The board keeps phone-type adverts (a random address with an
                    # Apple / Microsoft / Samsung ID, no signature) out of background
                    # samples, so they may only be compared with other marks.
                    e["phone"] |= (l["kind"] == "BLE" and l["addr"] != "public" and not l["alerted"]
                                   and ((l["cid"] or "").upper() in PHONE_TYPE_CIDS
                                        or (l["svc"] or "").upper() in PHONE_TYPE_SVCS))
                    (e["police"] if mid in police else e["base"]).add(mid)
                    if mid in police:          # the best it was at that sighting (presses at one count once)
                        e["q"][mid] = max(e["q"].get(mid, 0.0), q)
                        e["at"].setdefault(mid, set()).add(l["mac"])
                    e["caught"] |= l["alerted"] in ALERT_TIERS
                    e["macs"].add(l["mac"])
                    if mid in police and len(e["ex"]) < 3:
                        m = snaps[mid]
                        e["ex"].append({"mac": l["mac"], "rssi": l["rssi"], "drive": m["drive"], "mark": m["mark"]})
            resident = self._part_of_place(c, snaps, police, near, at)
            seen_w, seen_feats = self._seen_baseline(c, seen_drives, snaps, police, unsure, nothing, feats, own_devs)
            # Boards log net= from some version on: router settings are compared among those drives only
            net_drives = {r[0] for r in c.execute("SELECT DISTINCT m.drive FROM lines l JOIN marks m ON m.id = l.mark_id "
                                                  "WHERE l.net IS NOT NULL UNION SELECT DISTINCT drive FROM seen WHERE net IS NOT NULL")}
        enc = encounters(snaps.values())
        n_pol, n_base = len({enc[i] for i in police}), len({enc[i] for i in base})
        n_places = len(set(place_of.values()))
        n_nothing = len({enc[i] for i in nothing})
        base_marks = {i for i in base if snaps[i]["saw"] != "AUTO"}
        n_base_marks = len({enc[i] for i in base_marks})
        n_seen_w = sum(seen_w.values())
        on_net = lambda ids: len({enc[i] for i in ids if snaps[i]["drive"] in net_drives})
        net_pol, net_base, net_nothing = on_net(police), on_net(base), on_net(nothing)
        net_seen_w = sum(n for d, n in seen_w.items() if d in net_drives)
        out = []
        for (typ, val), e in feats.items():
            pol_e = {enc[i] for i in e["police"]}
            if e["phone"]:                     # marks only: samples never hold these (the full record does)
                base_e, n_b = {enc[i] for i in e["base"] & base_marks}, n_base_marks
            else:
                base_e, n_b = {enc[i] for i in e["base"]}, n_base
            base_hits = len(base_e) + seen_feats.get((typ, val), 0)   # the record's windows, counted with the snapshots
            n_b += n_seen_w
            n_p, n_no = n_pol, n_nothing
            if typ == "Router settings":
                n_p, n_b, n_no = net_pol, net_base + net_seen_w, net_nothing
            nothing_e = {enc[i] for i in e["base"] & nothing}         # you looked, and there was no police
            # Separate places among the police sightings it was heard at, and those where
            # at least one device showing it does not simply belong to the place.
            places = {place_of[i] for i in e["police"]}
            pairs = {(i, mac) for i, ms in e["at"].items() for mac in ms} - resident
            own = {i for i, _ in pairs}
            own_places = self._own_places(pairs, place_of, snaps)
            drives, own_drives = ({snaps[i]["drive"] for i in ids} for ids in (e["police"], own))
            # Past those same places without police: how often was it there anyway?
            by = set().union(*(near[i] for i in e["police"])) if e["police"] else set()
            if e["phone"]:
                by &= {i for i in by if snaps[i]["saw"] != "AUTO"}
            # a pass that heard it only on a device from the press of that drive is no pass
            # "without police" for this detail: the police may well still have been there
            by -= e["own_local"] - e["local"]
            here_of, here_hits = len({enc[i] for i in by}), len({enc[i] for i in by & e["local"]})
            n_pl = len({place_of[i] for i in police if snaps[i]["drive"] in net_drives}) if typ == "Router settings" else n_places
            rate_p = own_places / max(n_pl, 1)
            rate_b = (base_hits + 0.5) / (n_b + 1)
            # few passes at a place say little: worth PLACE_PRIOR passes at the usual rate
            rate_here = (here_hits + PLACE_PRIOR * rate_b) / (here_of + PLACE_PRIOR)
            lift = rate_p / max(rate_b, rate_here)
            # How much MORE common at police sightings than elsewhere, then how
            # many places: something every car or house has (lift ~1) scores ~0
            # however many places it turns up in, instead of topping the list.
            # Fewer than 3 drives ranks lower: two can be a coincidence.
            # "Nothing there" presses it was heard at weigh as much as police ones:
            # among hundreds of other stretches a few of them would not show.
            common, why_common = common_hint(typ, val)
            # How it was heard at the sightings (_evidence_quality): close and at the press
            # beats faint and a while before. The best per sighting, averaged over
            # sightings: x0.5 (a faint house router) to x1.5.
            per_enc = {}
            for mid, qv in e["q"].items():
                per_enc[enc[mid]] = max(per_enc.get(enc[mid], 0.0), qv)
            quality = sum(per_enc.values()) / len(per_enc) if per_enc else 0.0
            score = ((max(0.0, math.log2(lift)) if lift > 0 else 0.0) * math.log2(1 + own_places)
                     * (1.0 if len(own_drives) >= 3 else 0.5 if len(own_drives) == 2 else 0.3)
                     * (0.5 if common == "consumer" else 1.0)
                     * len(pol_e) / (len(pol_e) + len(nothing_e))
                     * (0.5 + quality))
            # randomized (locally administered) addresses: a phone or hotspot changes it
            # now and then, so several of them can be one device; counted apart
            rnd = sum(1 for m in e["macs"] if is_random(m))
            out.append({"type": typ, "value": val, "label": self._feature_label(typ, val),
                        "places": len(places), "own_places": own_places, "places_of": n_pl,
                        "here_hits": here_hits, "here_of": here_of,
                        "drives": sorted(drives), "police_marks": len(pol_e),
                        "police_presses": len(e["police"]), "base_hits": base_hits, "base_of": n_b,
                        "nothing_marks": len(nothing_e), "nothing_of": n_no,
                        "lift": round(lift, 1), "score": round(score, 2), "quality": round(quality, 2),
                        "caught": e["caught"], "devices": len(e["macs"]) - rnd, "random_addresses": rnd,
                        "common": common, "common_why": why_common, "examples": e["ex"],
                        "early": len(drives) < 3,      # fewer than 3 drives: could be coincidence
                        "suggest": self._suggest(typ, val, e["macs"])})
        out.sort(key=lambda x: -x["score"])
        return {"candidates": out[:1000], "police_snapshots": n_pol, "baseline_snapshots": n_base + n_seen_w,
                "baseline_windows": n_seen_w, "baseline_record_drives": len(seen_drives)}

    @staticmethod
    def _evidence_quality(l):
        """0..1, how a line at a police press says "this was the police": its signal
        (-95 dBm 0 to -60 dBm 1) and how near the press it was last heard (10 s or
        less 1, 30 s 0.2). Weights 0.55 / 0.45. Not how long it stayed with us: that
        favored cars driving along over officers parked at the roadside."""
        rssi = l["rssi"]
        close = 0.3 if rssi is None else min(1.0, max(0.0, (rssi + 95) / 35))
        ago = l["ago_ms"]
        recent = 0.5 if ago is None else 1.0 if ago <= 10000 else max(0.2, 1.0 - (ago - 10000) / 25000)
        return 0.55 * close + 0.45 * recent

    def backtest(self, kind, value, mode="exact"):
        """A proposed signature replayed against everything logged. kind: a finder
        detail type ("Network name", "Bluetooth service data", ...) or "Address" (a
        prefix of the address); mode: exact / prefix / substring (case ignored).
        Says, in encounters (presses within 2 minutes that say the same are one):
        police sightings it was heard at (already detected, or new: nothing alerted
        there), "nothing there" presses it was heard at, background samples it was
        in, and in the full record how many stays, devices and drives, and stays per
        hour of recorded driving. Heard, not alerted: a new rule's alerts would be
        these, before any quiet list or fleet rule. places: separate places among
        those police sightings, how many of them had it on a device that is not part
        of the place (own), and how often it was heard passing the same places
        without police (here)."""
        v = (value or "").strip().upper()
        if not v or mode not in ("exact", "prefix", "substring"):
            return {"error": "need a value, and mode exact, prefix or substring"}
        hexv = re.sub(r"[^0-9A-F]", "", v)
        if kind == "Address" and len(hexv) < 6:
            return {"error": "an address prefix needs at least its maker's six hex digits"}

        def same(x):
            x = str(x).upper()
            return x == v if mode == "exact" else x.startswith(v) if mode == "prefix" else v in x

        memo = {}
        when = self.drive_when()

        def hit(r, joins):
            if kind == "Address":
                return (r["mac"] or "").upper().replace(":", "").startswith(hexv)
            sig = tuple(r[k] for k in ("kind", "mac", "ssid", "name", "cid", "adv", "wps", "vie", "fp",
                                       "frames", "probes", "joined", "net", "ch", "apch", "hidden"))
            got = memo.get(sig)
            if got is None:
                if len(memo) >= 20000:
                    memo.clear()
                got = memo[sig] = any(t == kind and same(x) for t, x in self._feature_keys(r, joins))
            return got

        with self.db() as c:
            snaps = {m["id"]: m for m in self._marks(c, samples=True)}
            logs_joins = {i for i, m in snaps.items() if "phone_shed=" in (m["header"] or "")}
            best, heard = {}, {}
            for l in c.execute("SELECT mark_id, kind, mac, rssi, ssid, name, cid, svc, adv, wps, vie, frames, probes, "
                               "joined, fp, alerted, addr, first_ms, net, ch, apch, hidden FROM lines "
                               "WHERE kind IN ('WIFI','BLE')"):
                m = snaps.get(l["mark_id"])
                if m is None or (not l["alerted"] and since_start(l["first_ms"], m["uptime"])):
                    continue
                if hit(l, l["mark_id"] in logs_joins):
                    r = l["rssi"] if l["rssi"] is not None else -127
                    best[l["mark_id"]] = max(best.get(l["mark_id"], -127), r)
                    heard.setdefault(l["mark_id"], set()).add(l["mac"])
            stays, devices, drives = 0, set(), set()
            for r in c.execute("SELECT drive, kind, mac, start, ssid, name, cid, svc, adv, wps, vie, fp, frames, "
                               "probes, joined, phone, addr, net, ch, apch, hidden FROM seen WHERE start >= ?",
                               (SINCE_START_S,)):
                if hit(r, True):
                    stays += 1
                    devices.add(r["mac"])
                    drives.add(r["drive"])
            lengths = dict(c.execute("SELECT drive, MAX(start + COALESCE(dur, 0)) FROM seen GROUP BY drive").fetchall())
            police = {i for i, m in snaps.items() if m["saw_effective"] == "POLICE"}
            skip = {i for i, m in snaps.items() if m["saw_effective"] == "UNSURE"}
            place_of = self._police_places(snaps, police)
            near = self._passes_without_police(snaps, police, skip)
            at = {i: ms for i, ms in heard.items() if i in police}
            resident = self._part_of_place(c, snaps, police, near, at)
        enc = encounters(snaps.values())
        by = set().union(*(near[i] for i in at)) if at else set()
        # As in finder(): a device heard at a police (or not-sure) press is not "here
        # without police" when the same drive hears it again, unless you looked.
        own_devs = {(snaps[i]["drive"], m) for i, ms in heard.items() if i in police or i in skip for m in ms}
        here = {i for i in by if i in best and (snaps[i]["saw_effective"] == "NOTHING" or any(
            (snaps[i]["drive"], m) not in own_devs for m in heard[i]))}
        places = {"of": len(set(place_of.values())), "matched": len({place_of[i] for i in at}),
                  "own": self._own_places({(i, m) for i, ms in at.items() for m in ms} - resident, place_of, snaps),
                  # (a pass that heard it only on such a device is not counted as a pass at all)
                  "here": len({enc[i] for i in here}),
                  "here_of": len({enc[i] for i in by if i in here or i not in best})}
        groups = {}
        for i, m in snaps.items():
            if m["saw"] != "AUTO" and m["saw_effective"] in ("POLICE", "NOTHING"):
                groups.setdefault(enc[i], []).append(m)
        pol = {"encounters": 0, "matched": 0, "already_detected": 0, "new_catches": 0, "examples": []}
        nothing = {"encounters": 0, "matched": 0}
        for ms in groups.values():
            police = ms[0]["saw_effective"] == "POLICE"
            seen_here = [m for m in ms if m["id"] in best]
            if police:
                pol["encounters"] += 1
                if seen_here:
                    detected = any(m["kind"] == "hit" for m in ms)
                    pol["matched"] += 1
                    pol["already_detected" if detected else "new_catches"] += 1
                    m0 = min(ms, key=lambda m: (m["uptime"] or 0, m["mark"]))
                    pol["examples"].append({"drive": m0["drive"], "presses": sorted(m["mark"] for m in ms),
                                            "time": m0["time"], "detected": detected,
                                            "rssi": max(best[m["id"]] for m in seen_here)})
            else:
                nothing["encounters"] += 1
                nothing["matched"] += bool(seen_here)
        pol["examples"].sort(key=lambda e: newest_key(when, e["time"], e["drive"], e["presses"]), reverse=True)
        samples = [i for i, m in snaps.items() if m["saw"] == "AUTO"]
        hours = sum(v or 0 for v in lengths.values()) / 3600
        return {"rule": {"kind": kind, "value": value, "mode": mode}, "police": pol, "places": places, "nothing": nothing,
                "samples": {"total": len(samples), "matched": sum(1 for i in samples if i in best)},
                "record": {"drives": len(lengths), "hours": round(hours, 1), "stays": stays, "devices": len(devices),
                           "drives_heard": len(drives), "per_hour": round(stays / hours, 2) if hours else None}}

    def _feature_label(self, typ, val):
        if typ == "Bluetooth company":
            return self.vendors.for_cid(val)
        if typ == "Beacon vendor code":
            return self.vendors.for_mac(val + "000000")
        if typ in ("Bluetooth maker data", "Bluetooth maker data (long)", "Bluetooth maker text"):
            return self.vendors.for_cid(re.split(r"[: ]", val)[0])
        if typ in ("Bluetooth service", "Bluetooth service data") and hasattr(self.vendors, "for_svc"):
            return self.vendors.for_svc(val.split(":")[0])
        return ""

    def _suggest(self, typ, val, macs):
        """A line to add to the firmware's tables (start every new one at MAYBE)."""
        q = lambda x: x.upper().replace('"', "'")
        if typ in ("Network name", "Searched-for name"):
            return f'{{"{q(val)}", "<label>", CAT_LOW_CONF, MATCH_EXACT}},   // ssidTargets'
        if typ == "Name pattern":
            prefix = val.replace("###", "")
            return f'{{"{q(prefix)}", "<label>", CAT_LOW_CONF, MATCH_PREFIX}},   // ssidTargets'
        if typ == "WPS device":
            part = val.split("/")[0].strip() or val
            return f'{{"{q(part)}", "<label>", CAT_LOW_CONF, MATCH_SUBSTRING}},   // wpsTargets'
        if typ == "Bluetooth company":
            return f'{{0x{val}, "<label>", CAT_LOW_CONF}},   // bleCompanyTargets'
        if typ == "Bluetooth service":
            return f'{{0x{val}, "<label>", CAT_LOW_CONF}},   // bleServiceTargets'
        if typ == "Bluetooth name":
            return f'{{"{q(val)}", "<label>", CAT_LOW_CONF, MATCH_SUBSTRING}},   // bleNameTargets'
        if typ == "Microsoft device":
            return "(review hint only: the address changes, so the board cannot alert on it)"
        if typ == "Router settings":
            return "(logged for comparison only: no table for it; ask Claude)"
        if typ in ("Bluetooth maker data", "Bluetooth maker data (long)", "Bluetooth maker text",
                   "Bluetooth service data", "Bluetooth service (128-bit)"):
            return "(the board matches the company or service ID only, not its data: ask Claude to add a data match)"
        if typ == "Vendor":
            pre = sorted({m.replace(":", "")[:6] for m in macs if not is_random(m)})
            return " ".join(f'{{0x{p}ULL, 24, "<label>", CAT_LOW_CONF}},' for p in pre[:3]) + "   // prefixTargets"
        return "(no table for this yet: ask Claude)"

    def export(self, drives):
        """One text file for Claude: the raw lines of the chosen drives, with vendor names added."""
        drives = sorted({int(d) for d in drives})
        # the numbers themselves, not one "?" each: an older SQLite takes 999 of
        # those in a query, and an export may be of every drive there is
        q = ",".join(map(str, drives))
        with self.db() as c:
            saw = self._saw(c)
            out = ["# AirWatch export for analysis",
                   f"# drives: {', '.join(map(str, drives))}",
                   "# Each #MARK is a button press (saw=POLICE tap / NOTHING hold; type = whether the detector",
                   "# was alerting). Lines under it are everything heard in the 30 s before it (WIFI/BLE) and what",
                   "# was alerting (ALERT / EARLIER). '# vendor:' comments are added by the server from the IEEE",
                   "# registry and the Bluetooth company list. 'A' lines are the alert journal.",
                   "# Times in the lines are UTC (ending in Z) from GPS. The owner reads everything in US Eastern",
                   "# time (EST, UTC-5; EDT, UTC-4 in summer): please give times in Eastern.", ""]
            for m in c.execute(f"SELECT * FROM marks WHERE drive IN ({q}) AND saw IS NOT 'AUTO' "
                               "ORDER BY time, drive, mark"):
                eff = saw.get((m["drive"], m["mark"]))
                out.append(m["header"] + (f"   # corrected: saw={eff}" if eff and eff != m["saw"] else ""))
                if bad_ie_trailer(m["header"]):
                    out.append("# NOTE: hidden= and fp= on this mark are unreliable (firmware bug: the frame checksum was "
                               "read as an empty network name; fixed in builds that write build= in the header)")
                for l in c.execute("SELECT raw, mac, cid, adv FROM lines WHERE mark_id=? ORDER BY id", (m["id"],)):
                    v = self.vendor(l["mac"], l["cid"], l["adv"])
                    out.append(l["raw"] + (f"   # vendor: {v}" if v and v != "(random)" else ""))
                for n in c.execute("SELECT raw FROM notes WHERE drive=? AND mark=?", (m["drive"], m["mark"])):
                    out.append(n["raw"])
                out.append("")
            alerts = list(c.execute(f"SELECT raw, mac FROM alerts WHERE drive IN ({q}) ORDER BY time, up"))
            if alerts:
                out.append("# ---- alert journal ----")
                for a in alerts:
                    v = self.vendor(a["mac"])
                    out.append(a["raw"] + (f"   # vendor: {v}" if v and v != "(random)" else ""))
            real = {r[0] for r in c.execute("SELECT drive FROM marks UNION SELECT drive FROM alerts "
                                            "UNION SELECT drive FROM seen")}
        # Home Wi-Fi, arrivals and restarts of these drives and the few boots after
        # each (a restart - a sync, a crash, a power cycle - is a new drive number
        # with nothing else logged under it). Only those: it used to take every
        # number from the first drive asked for to five past the last, so drives
        # 3 and 40 came with the home Wi-Fi lines of the 36 drives between them,
        # and the five after a drive were included even when they were drives of
        # their own that nobody asked for.
        # The crash / power-dip line is different: the board writes it in the boot
        # AFTER the one that ended badly, under that boot's number. After a crash on
        # the road that boot carries on driving and is a drive of its own, so
        # stopping at the next real drive dropped the one line that says why the
        # drive asked for ended. That next number's restart lines are taken as well
        # (only those: its home Wi-Fi and arrival lines are its own).
        wanted = set(drives)
        for d in drives:
            for n in range(d + 1, d + 6):
                if n in real or n // CAR_SPAN != d // CAR_SPAN:      # the next real drive, or another car's range
                    break
                wanted.add(n)
        ended = wanted | {d + 1 for d in drives if (d + 1) // CAR_SPAN == d // CAR_SPAN}
        extra = []
        for kind, title in (("homelog", "home Wi-Fi log (why it joined / waited / left)"),
                            ("arrival", "arrivals home (timing)"), ("resets", "crashes / power dips")):
            rows, had = [], set()
            for day in sorted(d for d in os.listdir(self.data) if re.fullmatch(r"\d{4}-\d{2}-\d{2}", d)):
                for fn in sorted(os.listdir(os.path.join(self.data, day))):
                    if re.search(rf"_{kind}(?:_\d+)?\.log$", fn):      # also the second one of a second (_2.log)
                        with open(os.path.join(self.data, day, fn), encoding="utf-8", errors="replace") as f:
                            for line in f.read().splitlines():
                                m = re.match(r"drive=(\d+)", line)
                                if m and int(m.group(1)) in (ended if kind == "resets" else wanted) and line not in had:
                                    had.add(line)
                                    rows.append(line)
            if rows:
                extra += ["", f"# ---- {title} ----"] + rows
        out += extra
        return "\n".join(out) + "\n"
