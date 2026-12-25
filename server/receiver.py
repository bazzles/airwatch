#!/usr/bin/env python3
"""AirWatch log receiver.

The board POSTs its mark log and alert journal here when it joins the home
Wi-Fi. Each upload is saved as its own file, and appended to a running
all-marks / all-alerts file. The reply "OK <bytes> <crc32>" lets the board
check that the copy is exact before it clears its own storage.

It also hands the board its newest firmware (GET /firmware, built by the
airwatch-builder container into <data>/firmware/), and serves the review page (marks, alert journal, repeat offenders, map,
fixed routers, police sightings, export) from an SQLite index of the uploads.

Times people read (file names, its own log, the review page) are US Eastern
(EST/EDT); the logs themselves keep the board's UTC GPS time.

Standard library only. Settings come from environment variables:
  AIRWATCH_TOKEN        shared secret; must match UPLOAD_TOKEN in secrets.h
  AIRWATCH_DATA         where files go (default /data)
  AIRWATCH_PORT         port to listen on (default 8077)
  AIRWATCH_UI_PASSWORD  password for the review page (user name: any). Without it the page
                        and its data refuse every request and say how to set one: the logs
                        hold where you drive and park. The boards' uploads, updates and quiet
                        list use the token and work either way.
  AIRWATCH_UI_OPEN      1: leave the review page open without a password (a trusted network)
  AIRWATCH_HOSTS        with AIRWATCH_UI_OPEN only: more names the open page answers to, comma
                        separated ("airwatch.example.org", or ".example.org" for every name
                        under it). An address, localhost, a name without a dot ("nas") and
                        names ending in .local, .lan, .home.arpa or .internal always work.
  AIRWATCH_TZ           time zone for everything shown (default America/New_York)
"""
import base64
import datetime
import glob
import html
import hashlib
import hmac
import ipaddress
import json
import os
import re
import socket
import tempfile
import threading
import time
import urllib.parse
import zlib
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

from store import CAR_SPAN, Store, mac_siblings as siblings
from vendors import Vendors

try:
    from zoneinfo import ZoneInfo
    LOCAL = ZoneInfo(os.environ.get("AIRWATCH_TZ", "America/New_York"))   # EST / EDT
except Exception:          # no time zone data on this machine: fall back to its own clock
    LOCAL = None


def now_local():
    """The time everything people read uses: US Eastern (EST/EDT) unless AIRWATCH_TZ says otherwise."""
    return datetime.datetime.now(LOCAL) if LOCAL else datetime.datetime.now().astimezone()


TOKEN = os.environ.get("AIRWATCH_TOKEN", "")
# Updates are signed (firmware_sig) for the board, chip, car and request they
# answer: X-Sig with the token, and with
# AIRWATCH_UPDATE_KEY set (the same value as UPDATE_KEY in secrets.h) also
# X-Sig-Key with that key. A board built with UPDATE_KEY takes no update
# without the second; one built without checks the first, so the build that
# brings the key in still installs (see airwatch_v2/airwatch_guard.h).
UPDATE_KEY = os.environ.get("AIRWATCH_UPDATE_KEY", "")
DATA = os.environ.get("AIRWATCH_DATA", "/data")
PORT = int(os.environ.get("AIRWATCH_PORT", "8077"))
# Example values once shipped in docker-compose.yml (public): never accepted.
PLACEHOLDERS = {"change-me-to-a-long-random-string", "change-me-too", "another password", "optional page password",
                "your-token", "yourpassword", "pick-a-password", "the review page password"}


def is_placeholder(v):
    v = (v or "").strip().strip("'\"").lower()
    return v in PLACEHOLDERS or v.startswith("change-me")


UI_PASSWORD = os.environ.get("AIRWATCH_UI_PASSWORD", "")
UI_PASSWORD_PLACEHOLDER = is_placeholder(UI_PASSWORD)
if UI_PASSWORD_PLACEHOLDER:
    UI_PASSWORD = ""                    # an example value is no password: the page stays refused
UI_OPEN = os.environ.get("AIRWATCH_UI_OPEN", "").strip().lower() in ("1", "yes", "true", "on")
NO_PASSWORD_PAGE = ("<!doctype html><meta charset=utf-8><meta name=viewport content='width=device-width'>"
                    "<title>AirWatch: set a password</title><body style='font:16px system-ui;max-width:40em;margin:2em auto;padding:0 16px'>"
                    "<h2>The review page needs a password</h2><p>It shows where you drive and park, so it is not served "
                    "without one. Set <code>AIRWATCH_UI_PASSWORD</code> in the receiver's compose file (Arcane: the "
                    "receiver's environment) and restart it; then log in with any user name and that password.</p>"
                    "<p>On a network you trust completely you can leave it open instead: <code>AIRWATCH_UI_OPEN: \"1\"</code>.</p>"
                    "<p>The board's uploads and updates are not affected.</p>")
# ---- the open page answers only to names that are this machine's (DNS rebinding) ----
# Without a password, the only thing between another web site and the logs is
# the browser's same-origin rule - and a site can get round that: its own name
# is made to point at this machine's address ("rebinding"), and from then on its
# script reads the review page's data and posts to it as if it were the page.
# The browser still sends that site's name in the Host header, so a request
# under a name that cannot be this machine's is refused. A name such a site can
# use is always a public one with a dot in it; an address, "localhost", a bare
# name ("nas") and the names only a home network answers for are not.
# With a password the browser has none to send for the other site: not checked.
LOCAL_NAME_ENDS = (".local", ".localhost", ".lan", ".home.arpa", ".internal")
HOSTS = {h.strip().lower().rstrip(".") for h in os.environ.get("AIRWATCH_HOSTS", "").split(",") if h.strip()}
try:
    OWN_NAMES = {socket.gethostname().lower().rstrip(".")} - {""}
except OSError:
    OWN_NAMES = set()
HOST_REFUSED = ("This name is not one the review page answers to while it is open without a password "
                "(AIRWATCH_UI_OPEN): another web site could otherwise read it through your browser. "
                "Use the machine's address, or add the name to AIRWATCH_HOSTS in the receiver's "
                "environment and restart it. Setting AIRWATCH_UI_PASSWORD also lifts this.")


def host_allowed(header, extra=None):
    """Is this Host header (name or address, with or without a port) one the open
    page answers to? No header at all: not a browser (they always send one)."""
    extra = HOSTS if extra is None else extra
    h = (header or "").strip().lower()
    if not h:
        return True
    if h.startswith("["):                            # [IPv6]:port
        name = h[1:h.find("]")] if "]" in h else ""
    elif h.count(":") == 1:                          # name:port
        name = h.split(":")[0]
    else:
        name = h
    name = name.rstrip(".")
    try:
        ipaddress.ip_address(name.split("%")[0])     # an address is never a rebinding name
        return True
    except ValueError:
        if h.startswith("["):                        # brackets hold an address or nothing
            return False
    if not re.fullmatch(r"[a-z0-9_]([a-z0-9_.-]*[a-z0-9_])?", name):
        return False
    if name in extra or any(e.startswith(".") and name.endswith(e) for e in extra):
        return True
    return name == "localhost" or "." not in name or name.endswith(LOCAL_NAME_ENDS) or name in OWN_NAMES


STATIC = os.path.join(os.path.dirname(os.path.abspath(__file__)), "static")
STORE = None
UPLOAD_LOCK = threading.Lock()   # one upload at a time: file names and all-*.log appends
MAX_BYTES = 16 * 1024 * 1024
KINDS = {"marks", "alerts", "samples", "seen", "resets", "arrival", "homelog"}
FIRMWARE = os.path.join(DATA, "firmware")
QUIET = os.path.join(DATA, "quiet_routers.txt")
QUIET_LOCK = threading.Lock()
KEEP = os.path.join(DATA, "quiet_keep.txt")       # routers the owner wants to keep alerting
AUTO_QUIET = os.environ.get("AIRWATCH_AUTO_QUIET", "1") != "0"
AUTO_QUIET_MAX = 48                               # + up to 64 by hand: the board takes 128
LE_SITES_MAX = 16                                 # 64 by hand + 48 automatic + 16 sites = 128
KNOWN_UNITS_MAX = 16                              # + 16 known units + 16 police spots: the board takes 176
FORGET = os.path.join(DATA, "units_forget.txt")   # known police units the owner told it to forget
QUIET_ENTRY = re.compile(r"^([0-9A-F]{2}(?::[0-9A-F]{2}){5})@(-?\d{1,2}(?:\.\d+)?),(-?\d{1,3}(?:\.\d+)?)$")
EXPORT_MAX_DRIVES = 5000     # one export file; more is refused by name, never cut short


def quiet_read():
    """The review page's quiet list: [{mac, lat, lon, note}], in file order."""
    try:
        with open(QUIET, encoding="utf-8") as f:
            lines = f.read().splitlines()
    except OSError:
        return []
    out = []
    for line in lines:
        entry, _, note = line.partition("#")
        m = QUIET_ENTRY.match(entry.strip().rstrip(";").strip().upper())
        if m:
            out.append({"mac": m.group(1), "lat": float(m.group(2)), "lon": float(m.group(3)),
                        "note": note.strip()})
    return out


def eastern_times(text):
    """time=2026-11-29T22:10:00Z -> time=Nov 29 5:10 PM EST (the zone everything else shows)."""
    def conv(m):
        try:
            t = datetime.datetime.strptime(m.group(1), "%Y-%m-%dT%H:%M:%SZ").replace(tzinfo=datetime.timezone.utc)
            t = t.astimezone(LOCAL) if LOCAL else t.astimezone()
            return "time=" + t.strftime("%b %d %I:%M %p %Z").replace(" 0", " ")
        except ValueError:
            return m.group(0)
    return re.sub(r"time=(\d{4}-\d{2}-\d{2}T\d{2}:\d{2}:\d{2}Z)", conv, text)


def arrivals_read():
    """The board's timing report for each arrival home (newest first): how long it
    took to start joining, to join, and to upload, so a slow sync shows its stage.
    The newest 15, and every other car's newest one: the review page checks each
    car's last arrival, however often the others came home since."""
    out, more = [], {c["index"] for c in cars_read()}      # more: cars not seen yet
    for day in sorted((d for d in os.listdir(DATA) if re.fullmatch(r"\d{4}-\d{2}-\d{2}", d)), reverse=True):
        for fn in sorted(os.listdir(os.path.join(DATA, day)), reverse=True):
            if not re.search(r"_arrival(?:_\d+)?\.log$", fn):      # also the second one of a second (_2.log)
                continue
            named = re.search(r"_drive(\d+)_", fn)
            if len(out) >= 15 and named and int(named.group(1)) // CAR_SPAN not in more:
                continue
            with open(os.path.join(DATA, day, fn), encoding="utf-8", errors="replace") as f:
                for line in f.read().splitlines():
                    d = dict(re.findall(r"(\w+)=(\S+)", line))
                    if "join" not in d:
                        continue
                    car = int(d["drive"]) // CAR_SPAN if d.get("drive", "").isdigit() else 0
                    if len(out) >= 15 and car not in more:
                        continue
                    more.discard(car)
                    num = lambda k: int(d[k]) if d.get(k, "").lstrip("-").isdigit() else None
                    out.append({"at": f"{day} {fn[:2]}:{fn[2:4]}", "drive": num("drive"),
                                "wait_ms": num("heard_to_join_start"), "join_ms": num("join"),
                                "assoc_ms": num("assoc"),
                                "fast": d.get("fast") == "1", "rssi": num("rssi"), "ch": num("ch"),
                                "upload_ms": num("upload"), "bytes": num("bytes"),
                                "update_ms": num("last_update"), "update_bytes": num("last_update_bytes"),
                                "area": d.get("area"), "home_m": num("home_m"),
                                "loop_stack": num("loop_stack")})
            if len(out) >= 15 and not more:
                return out
    return out


def _log_lines(kind, limit, drive=None):
    """Lines of one uploaded log kind (newest first), times shown in Eastern.
    drive: only that drive's lines (drive=N in the line), however old."""
    out, mine = [], re.compile(rf"\bdrive={drive}\b") if drive is not None else None
    for day in sorted((d for d in os.listdir(DATA) if re.fullmatch(r"\d{4}-\d{2}-\d{2}", d)), reverse=True):
        for fn in sorted(os.listdir(os.path.join(DATA, day)), reverse=True):
            # also <kind>_2.log: the second upload of one second (save_upload). The board
            # sends the copy an earlier failed attempt left and then the live log back to
            # back, and the live one, the newest lines, was saved but never shown.
            if not re.search(rf"_{kind}(?:_\d+)?\.log$", fn):
                continue
            with open(os.path.join(DATA, day, fn), encoding="utf-8", errors="replace") as f:
                for line in reversed(f.read().splitlines()):
                    if line.strip() and (mine is None or mine.search(line)):
                        out.append({"uploaded": f"{day} {fn[:2]}:{fn[2:4]}", "line": eastern_times(line.strip())})
            if len(out) >= limit:
                return out[:limit]
    return out


def resets_read():
    """Crashes / brownouts the board reported (newest first): its resets log, as uploaded."""
    return _log_lines("resets", 50)


def feet_or_miles(m):
    return f"{round(m * 3.28084 / 10) * 10} ft" if m < 322 else f"{m / 1609.34:.1f} mi"


def homelog_read(drive=None):
    """The board's home Wi-Fi decisions (newest first): joining, waiting and why, leaving, locks.
    The board logs metres (home_m=); shown in feet / miles. The newest 80 lines; or, for one
    drive, that drive's lines wherever they are: picked out of the newest 80, an older drive
    had none (the MCP server's get_drive)."""
    out = _log_lines("homelog", 80) if drive is None else _log_lines("homelog", 400, drive)
    for e in out:
        e["line"] = re.sub(r"home_m=(\d+)", lambda m: "home=" + feet_or_miles(int(m.group(1))).replace(" ", ""), e["line"])
    return out


def keep_read():
    """MACs on the keep-alerting list (never quieted automatically)."""
    try:
        with open(KEEP, encoding="utf-8") as f:
            return [l.split("#")[0].strip().upper() for l in f if l.split("#")[0].strip()]
    except OSError:
        return []


def forget_read():
    """MACs the owner told it to forget as known police units."""
    try:
        with open(FORGET, encoding="utf-8") as f:
            return [l.split("#")[0].strip().upper() for l in f if l.split("#")[0].strip()]
    except OSError:
        return []


def forget_write(macs):
    tmp = FORGET + ".tmp"
    with open(tmp, "w", encoding="utf-8") as f:
        f.write("# Known police units to forget (review page buttons).\n")
        f.write("".join(m + "\n" for m in macs))
    os.replace(tmp, FORGET)
    quiet_inputs_changed()


def known_units_list():
    """Devices confirmed at a police encounter that have since moved (store.known_units)."""
    return STORE.known_units(forget=forget_read(), max_units=KNOWN_UNITS_MAX)


def keep_write(macs):
    tmp = KEEP + ".tmp"
    with open(tmp, "w", encoding="utf-8") as f:
        f.write("# Routers to keep alerting even when they look stationary (review page buttons).\n")
        f.write("".join(m + "\n" for m in macs))
    os.replace(tmp, KEEP)
    quiet_inputs_changed()


def auto_quiet_list():
    """The routers quieting themselves right now (store.auto_quiet), minus any
    already on the hand-made list."""
    if not AUTO_QUIET:
        return []
    manual = {e["mac"] for e in quiet_read()}
    return [e for e in STORE.auto_quiet(keep=keep_read()) if e["mac"] not in manual][:AUTO_QUIET_MAX]


# ---- filters for api/journal and api/marks (the MCP server asks for one
# drive / device instead of downloading everything; the page asks for all) ----
class BadRequest(Exception):
    """A request the page's own script never sends: answered 400 with these words
    (see answered)."""


# 18 digits: every such number fits an SQLite integer. A longer one passed
# int() and then failed inside the index (or, past 4300 digits, in int()
# itself), and the request got no answer at all. No drive, mark, id or limit
# is below zero.
_WHOLE = re.compile(r"[0-9]{1,18}")


def _q_int(q, name, needed=False):
    """A number from the address (drive=, mark=, id=, limit=). Not given, or not
    a number at all: None, which is no filter - or 400 where the request is
    about that one number (needed). A number below zero or too long for the
    index: always 400."""
    v = q.get(name, [""])[0].strip()
    if _WHOLE.fullmatch(v):
        return int(v)
    if re.fullmatch(r"-?[0-9]+", v):
        raise BadRequest(f"{name} is out of range")
    if v and needed:
        raise BadRequest(f"{name} must be a whole number")
    return None


def body_int(v):
    """A drive, mark or uptime from a page request's JSON body: 7, 7.0 or "7".
    ValueError for anything else: a list, true, 7.5, a negative number, 1e400
    (JSON reads it as infinity) or more digits than the index holds."""
    if isinstance(v, float) and v.is_integer():
        v = int(v)
    if isinstance(v, bool) or not isinstance(v, (int, str)):
        raise ValueError("not a whole number")
    if isinstance(v, str):
        if not _WHOLE.fullmatch(v.strip()):
            raise ValueError("not a whole number")
        v = int(v.strip())
    if not 0 <= v < 10 ** 18:
        raise ValueError("out of range")
    return v


def body_text(v):
    """A text field of a page request's JSON body: a string, or left out.
    ValueError for anything else: a list or an object was saved as Python
    writes it out ("{'a': 1}"). Also for text that cannot be written to a file:
    JSON may hold half of a character pair on its own ("\\ud800"), and the write
    failed after the notes file had been opened, leaving it empty."""
    if v is None:
        return ""
    if not isinstance(v, str):
        raise ValueError("not text")
    v.encode("utf-8")                   # UnicodeEncodeError is a ValueError
    return v


def request_url(path):
    """The address of a request, taken apart. One that cannot be (a "[" with no
    "]" where a host name goes) is a bad request, 400, not an error of ours."""
    try:
        return urllib.parse.urlparse(path)
    except ValueError:
        raise BadRequest("bad address") from None


def answered(handler):
    """Every request gets an answer. One the code had not foreseen raised an
    error and the connection was closed without a status line, so the caller
    (a script, the MCP server) saw a network failure instead of a message. A
    bad number in the address is 400; anything else unforeseen is 500, and the
    error still goes to the log. Once a reply has begun nothing can be added.
    Only an error of the connection itself (the client hung up, or stopped
    reading) is left unanswered: a full disk or a folder that cannot be
    written is an OSError too, and the client is still there to be told."""
    def run(self):
        self.replied = False
        try:
            return handler(self)
        except BadRequest as e:
            if self.replied:
                raise
            return self.reply(400, str(e))
        except (ConnectionError, TimeoutError):   # the client went away: nobody to answer
            raise
        except Exception:
            if not self.replied:
                try:
                    self.reply(500, "the receiver failed on this request (its log says why)")
                except OSError:         # the client is gone as well: the error below is the one to log
                    pass
            raise
    return run


def journal_filtered(q):
    drive, mac = _q_int(q, "drive"), q.get("mac", [""])[0].strip().upper()
    out = STORE.journal(drive)           # one drive: only its alerts are read (the page's drive view)
    label, tier = q.get("label", [""])[0].strip().lower(), q.get("tier", [""])[0].strip().upper()
    if drive is not None or mac or label or tier:
        out["alerts"] = [a for a in out["alerts"]
                         if (drive is None or a.get("drive") == drive) and (not mac or (a.get("mac") or "").upper() == mac)
                         and (not label or label in (a.get("label") or "").lower())
                         and (not tier or (a.get("tier") or "").upper() == tier)]
    return out


def drops_filtered(q):
    """Capture health: the Board tab's list, or one drive's own row whatever its age
    (drive=N: the drive page and the MCP server's get_drive)."""
    return STORE.drops(_q_int(q, "drive"))


def marks_filtered(q):
    out = STORE.marks()
    drive, mark = _q_int(q, "drive"), _q_int(q, "mark")
    if drive is not None or mark is not None:
        out = [m for m in out if (drive is None or m.get("drive") == drive) and (mark is None or m.get("mark") == mark)]
    return out


# ---- the board's quiet list, built off the request path ----
# Building it runs the whole-history analyses (automatic quiet, LE sites, known
# units, police spots), which an upload has just made out of date - and the
# board asks for it right after uploading, with a 10 s timeout. So it is built
# in the background once the board's uploads are indexed (and whenever the
# review page changes one of its lists), and the board's request takes the
# finished list: it waits for one being built, else gets the last one.
_quiet_cv = threading.Condition()
_quiet = {"key": None, "body": None, "summary": "", "building": False, "edits": 0}
QUIET_SETTLE_S = 0.5      # no upload for this long: the board's set is in (debounce)
QUIET_WAIT_S = 8          # the board gives up after 10 s
# (The build has to fit in that wait, or the board always gets the previous list.
# With a year of drives it took three times as long, nearly all of it finding the
# drives that passed each fixed router's spot: store._passes / _pass_grid.)


def _quiet_key():
    """What the list depends on: the database and the review page's own lists
    (an edit counter, not file times: those can be too coarse to tell two
    writes apart)."""
    return (STORE.generation, _quiet["edits"], AUTO_QUIET)


DRIVE_FILE = re.compile(r"_drive(\d+)_")

# ---- cars: several boards, one receiver ----
# Each board's firmware names its car (CAR_NAME, from its file in the builder's
# cars/ folder; none = the first car, which has every drive from before). A car
# numbers its own drives 1, 2, 3 ...; here each gets a number no other car's
# drive can have: car index x CAR_SPAN + its own number (the first car's are
# unchanged). The board's text is renumbered on arrival, so every record, file
# name and analysis carries the unique number; the review page shows "Accord 5".
# cars.json keeps each car's index for good: never reused or changed.
CARS_LOCK = threading.Lock()


def car_key(v):
    return re.sub(r"[^a-z0-9_-]", "", (v if isinstance(v, str) else "").strip().lower())[:24]


def cars_read():
    try:
        with open(os.path.join(DATA, "cars.json"), encoding="utf-8") as f:
            cars = json.load(f).get("cars") or []
    except (OSError, ValueError, AttributeError):
        cars = []
    if not any(c.get("key") == "" for c in cars):
        cars.insert(0, {"key": "", "index": 0, "name": "", "owner": ""})
    return sorted(cars, key=lambda c: c["index"])


def cars_write(cars):
    tmp = os.path.join(DATA, "cars.json.tmp")
    with open(tmp, "w", encoding="utf-8") as f:
        json.dump({"cars": cars}, f, indent=1)
    os.replace(tmp, os.path.join(DATA, "cars.json"))


def car_index(key, create=True, mac=None):
    """The car's index (0 = the first car); a new car gets the next one when it
    first uploads (create), else None."""
    key = car_key(key)
    with CARS_LOCK:
        cars = cars_read()
        car = next((c for c in cars if c["key"] == key), None)
        if car is None:
            if not create:
                return None
            car = {"key": key, "index": max(c["index"] for c in cars) + 1, "name": key.capitalize(), "owner": ""}
            cars.append(car)
            log(f"a new car, {key!r}: its drives are numbered from {car['index'] * CAR_SPAN + 1} here")
        if mac and car.get("board") != mac:           # which board it is (for the review page)
            car["board"] = mac
        else:
            mac = None
        if mac or car not in cars_read():
            cars_write(cars)
        return car["index"]


def car_of(drive):
    """(car, its own drive number) for a drive number here."""
    idx = drive // CAR_SPAN
    car = next((c for c in cars_read() if c["index"] == idx), None) or {"key": f"car{idx}", "index": idx, "name": ""}
    return car, drive % CAR_SPAN


def car_label(car):
    return car.get("name") or (car["key"].capitalize() if car["key"] else "Car 1")


def remap_drives(body, index, was=0, now=0, low=0):
    """The board's own drive numbers -> the numbers here, in every record
    header (#MARK, #SAMPLE, #SEEN, #NOTE, journal "A", and the lines that
    start with drive=). Device lines carry none and are left as they are.
    was / now: the board changed this drive's number on arrival (a new or
    erased board carries on after the last drive here, GET /drive); what it
    had already written says "was" and is filed under "now".
    low: the board had counted more than one drive by then (every start is a
    drive, and it asks only once it has joined at home). Only "was" used to be
    renumbered, so the drives before it stayed 1, 2 ... and were filed with
    long-gone drives of those numbers. The whole range low..was is moved, in
    order, to end at "now" (the board picks "now" so that low lands just after
    the last drive here). A low that does not fit is ignored."""
    if index == 0 and not (was and now):
        return bytes(body)
    if not (was and now and 0 < low < was and now > was - low):
        low = was

    def number(m):
        n = int(m.group(2)) % CAR_SPAN
        if was and now and low <= n <= was:
            n = now - (was - n)
        return m.group(1) + b"drive=%d" % (index * CAR_SPAN + n % CAR_SPAN)
    out = []
    for line in bytes(body).split(b"\n"):
        if line.startswith((b"#", b"A ", b"drive=")):
            line = re.sub(rb"(^|\s)drive=(\d+)", number, line, count=1)
        out.append(line)
    return b"\n".join(out)


def upload_leftovers_remove():
    """At start: remove what an upload cut off by a power cut or a kill left
    behind (<name>.log.tmp, see save_upload). Nothing reads these files; the
    board never got an answer for them and sends its copy again."""
    n = 0
    for path in glob.glob(os.path.join(DATA, "*", "*.log.tmp")):
        try:
            os.remove(path)
            n += 1
        except OSError:
            pass
    if n:
        log(f"removed {n} unfinished upload file(s) (the board still has them and sends them again)")
    return n


def drive_last(index=0):
    """One car's highest drive number (its own numbering) from the upload file
    names, <day>/<HHMMSS>_drive<N>_<kind>.log, and when the newest file of that
    drive arrived (Unix time, 0 when there is none)."""
    last, at = 0, 0
    for path in glob.glob(os.path.join(DATA, "*", "*_drive*_*.log")):
        m = DRIVE_FILE.search(os.path.basename(path))
        if not m or int(m.group(1)) // CAR_SPAN != index:
            continue
        n, t = int(m.group(1)) % CAR_SPAN, int(os.path.getmtime(path))
        if n > last or (n == last and t > at):
            last, at = n, t
    return last, at


def drives_with_cars():
    """api/drives, each with its car and its own number."""
    cars = {c["index"]: c for c in cars_read()}
    rows = STORE.drives()
    for r in rows:
        car = cars.get(r["drive"] // CAR_SPAN) or {"key": f"car{r['drive'] // CAR_SPAN}", "index": r["drive"] // CAR_SPAN}
        r["car"], r["car_name"], r["owner"] = car["key"], car_label(car), car.get("owner") or ""
        r["own"] = r["drive"] % CAR_SPAN
        r["label"] = f"{r['car_name']} {r['own']}"
    if len(cars) > 1:          # several cars: newest first by time (numbers of different cars don't compare)
        when = STORE.drive_when()      # a drive with no GPS time keeps its place among its car's
        rows.sort(key=lambda r: (when(r["drive"])[1], r["drive"]), reverse=True)
    return rows


# ---- logs the board keeps compressed (airwatch_v2/airwatch_zlog.h) ----
def zlog_unpack(data, limit):
    """A run of blocks: 'A' 'Z' version (1) 0 length(4, little-endian), then that
    many bytes of one zlib stream each. Returns (text, info): every block that
    unpacks, in order; a damaged one is skipped (its length says where the next
    starts); anything that is not a frame stops the reading (info["lost"])."""
    out, i, n = bytearray(), 0, len(data)
    info = {"blocks": 0, "damaged": 0, "lost": False, "partial": False}
    while i < n:
        if n - i < 8:
            info["partial"] = True
            break
        if data[i:i + 4] != b"AZ\x01\x00":
            info["lost"] = True
            break
        length = int.from_bytes(data[i + 4:i + 8], "little")
        if length == 0 or length > 8 * 1024 * 1024:
            info["lost"] = True
            break
        chunk = data[i + 8:i + 8 + length]
        i += 8 + length
        if len(chunk) < length:
            info["partial"] = True
            break
        if len(out) >= limit:              # unpacked as much as an upload may be: the rest is kept raw
            info["over"] = True
            break
        try:
            d = zlib.decompressobj()
            text = d.decompress(chunk, limit - len(out))
            if d.unconsumed_tail and len(out) + len(text) >= limit:
                info["over"] = True             # this block would pass the limit: stop, the rest is kept raw
                break
            if not d.eof:
                raise ValueError("incomplete")
            out += text
            info["blocks"] += 1
        except (zlib.error, ValueError):
            info["damaged"] += 1
    return bytes(out), info


# ---- records in the uploaded logs, for deleting a drive or a mark ----
def log_records(text):
    """A log split into records, each a list of lines: a #MARK / #SAMPLE / #SEEN
    block with the device lines under it, or any other line on its own (#NOTE, a
    journal "A ..." line, a home Wi-Fi or arrival line)."""
    out, block = [], None
    for line in text.splitlines(keepends=True):
        if line.startswith(("#MARK ", "#SAMPLE ", "#SEEN ")):
            block = [line]
            out.append(block)
        elif block is not None and not line.startswith(("#", "A ")):
            block.append(line)                   # a device line of the mark / sample above
        else:
            block = None
            out.append([line])
    return out


def record_field(first, name):
    m = re.search(rf"(?:^|\s){name}=(\d+)", first)
    return int(m.group(1)) if m else None


def record_drive(first):
    return record_field(first, "drive")


def moved_name(name, first):
    """The file name for records moved out of an upload: its time and kind, the
    drive they belong to, and "deleted" with the time now (to the microsecond: two deletes in a row differ). The file they came from
    can still be there with other drives' records: moved back under the same name,
    these would have replaced it (and would not have been read again)."""
    drive, stamp = record_drive(first), now_local().strftime("%Y%m%d%H%M%S%f")
    if drive is not None:
        name = re.sub(r"_drive\d+_", f"_drive{drive}_", name, count=1)
    return re.sub(r"(_(?:review_)?[a-z]+(?:[-_.]\d+)?\.log)$", rf"_deleted{stamp}\1", name, count=1)


def move_records(hit, dest):
    """Moves every record whose first line hit() accepts out of the uploaded
    logs (the date folders, notes/ and the all-*.log running copies) into dest,
    in the same folder there, each under a name of its own (moved_name).
    A file left empty is removed, and the raw copy kept beside it (<name>.log.z,
    a damaged compressed upload) goes with it. Beside a file with records left
    the copy stays: it can't be split, and still holds what was moved out.
    Returns (records moved, files emptied)."""
    moved, emptied = 0, []
    folders = [d for d in os.listdir(DATA) if re.fullmatch(r"\d{4}-\d{2}-\d{2}", d) or d == "notes"]
    # "" = the data folder itself: the running copies (all-marks.log ...) hold the same records
    for folder in [""] + sorted(folders):
        for name in sorted(os.listdir(os.path.join(DATA, folder))):
            if not name.endswith(".log") or (folder == "" and not re.fullmatch(r"all-\w+\.log", name)):
                continue
            path = os.path.join(DATA, folder, name)
            with open(path, encoding="utf-8", errors="replace", newline="") as f:
                recs = log_records(f.read())
            gone = [r for r in recs if hit(r[0])]
            if not gone:
                continue
            was = os.stat(path)                  # its time says when the drive arrived: kept
            os.makedirs(os.path.join(dest, folder), exist_ok=True)
            to = os.path.join(dest, folder, moved_name(name, gone[0][0]) if folder else name)
            with open(to, "a", encoding="utf-8", newline="") as f:
                f.write("".join("".join(r) for r in gone))
            os.utime(to, ns=(was.st_atime_ns, was.st_mtime_ns))
            keep = "".join("".join(r) for r in recs if not hit(r[0]))
            if keep.strip():
                with open(path + ".tmp", "w", encoding="utf-8", newline="") as f:
                    f.write(keep)
                os.utime(path + ".tmp", ns=(was.st_atime_ns, was.st_mtime_ns))
                os.replace(path + ".tmp", path)
            else:
                os.remove(path)
                emptied.append(path)
                if os.path.isfile(path + ".z"):
                    os.replace(path + ".z", to + ".z")
            moved += len(gone)
    return moved, emptied


def quiet_inputs_changed():
    with _quiet_cv:
        _quiet["edits"] += 1
    quiet_build_soon()


def quiet_body():
    manual, auto = quiet_read(), auto_quiet_list()
    auto_macs = {e["mac"] for e in auto}
    sites = [e for e in le_sites_list() if e["mac"] not in auto_macs]
    # The board keeps the first ones that fit (after secrets.h's own), so the
    # entries that make it MORE alert come first and quieting ones last.
    # "=unit": a known police unit - POLICE wherever it is heard (the place is
    # unused; older firmware takes it as a quiet router at 0,0, i.e. nowhere)
    units = known_units_list()
    body = "".join(f"{e['mac']}@0.00000,0.00000=unit;\n" for e in units)
    # "=spot": a known police spot (no device; older firmware takes it as a
    # quiet router with an address nothing has)
    spots = STORE.police_spots()
    body += "".join(f"00:00:00:00:00:00@{e['lat']:.5f},{e['lon']:.5f}=spot;\n" for e in spots)
    body += "".join(f"{e['mac']}@{e['lat']:.5f},{e['lon']:.5f};\n" for e in manual + auto)
    # "=site": the board may also silence a POLICE network-NAME match from it
    # there (older firmware ignores the tag and treats it as a quiet router)
    body += "".join(f"{e['mac']}@{e['lat']:.5f},{e['lon']:.5f}=site;\n" for e in sites)
    summary = (f"{len(manual)} by hand + {len(auto)} automatic + {len(sites)} LE sites + "
               f"{len(units)} known police units + {len(spots)} police spots")
    return body, summary


def quiet_build_soon():
    """Start a build unless one is running (that one goes round again if its
    inputs change under it). The flag is set here, before the thread runs, so
    a waiting request never mistakes "about to build" for "nothing to build"."""
    with _quiet_cv:
        if _quiet["building"]:
            return
        _quiet["building"] = True
    threading.Thread(target=_quiet_build, daemon=True).start()


def _quiet_build():
    try:
        while True:
            # wait for the board's set of uploads to be indexed: one build after
            # the last one, not one per file
            while True:
                STORE.wait_idle(60)
                gen = STORE.generation
                time.sleep(QUIET_SETTLE_S)
                if STORE.wait_idle(0) and STORE.generation == gen:
                    break
            with _quiet_cv:
                key = _quiet_key()
                if key == _quiet["key"]:             # current: done (atomic with clearing the flag)
                    _quiet["building"] = False
                    _quiet_cv.notify_all()
                    break
            t0 = time.monotonic()
            body, summary = quiet_body()
            with _quiet_cv:
                _quiet.update(key=key, body=body, summary=summary)
                _quiet_cv.notify_all()
            log(f"quiet list rebuilt in {time.monotonic() - t0:.1f} s: {summary}")
        # The slowest analysis, and Home asks for it: worked out now rather than
        # when the page is opened after an arrival.
        try:
            STORE.finder()
        except Exception as e:
            log(f"signature finder: {e}")
    except Exception as e:  # the last good list stays
        log(f"quiet list: could not build it: {e}")
        with _quiet_cv:
            _quiet["building"] = False
            _quiet_cv.notify_all()


def le_sites_list():
    """LE sites silent at their spot (store.le_sites): agency networks that are
    stationary and always there. Same switch and keep list as automatic quiet."""
    if not AUTO_QUIET:
        return []
    manual = {e["mac"] for e in quiet_read()}
    return [e for e in STORE.le_sites(keep=keep_read()) if e["mac"] not in manual][:LE_SITES_MAX]


def auto_quiet_read():
    return {"enabled": AUTO_QUIET, "auto": auto_quiet_list(), "sites": le_sites_list(), "keep": keep_read(),
            "units": known_units_list(), "forgotten": forget_read(), "spots": STORE.police_spots()}


def quiet_write(entries):
    lines = ["# Quiet routers from the review page. The board fetches this list on each",
             "# arrival home; each is silent only within 300 m of its spot. MAC@lat,lon  # note"]
    for e in entries[:64]:
        note = re.sub(r"[\r\n#]", " ", e.get("note") or "")[:80].strip()
        lines.append(f"{e['mac']}@{e['lat']:.5f},{e['lon']:.5f}" + (f"  # {note}" if note else ""))
    tmp = QUIET + ".tmp"
    with open(tmp, "w", encoding="utf-8") as f:
        f.write("\n".join(lines) + "\n")
    os.replace(tmp, QUIET)
    quiet_inputs_changed()


# /firmware?board=...: the main board (no board=), and the three-board build's
# helpers, which the main board fetches and passes on: files the builder writes.
BOARDS = {"": "current", "bt": "bt", "c5": "c5"}
# The Bluetooth board can be a XIAO S3, C3 or C6: the main board says which
# (chip=), and a build for another chip is never handed out. A main board too
# old to say means the S3 (the only one before). The builder reads the chip
# from board_bt.json and builds for it.
CHIPS = {"bt": ("s3", "c3", "c6"), "c5": ("c5",), "": ("s3",)}


def bt_target(chip):
    """The Bluetooth board's build files for one chip: bt for the S3 (as it always
    was), bt-c3 and bt-c6 for the others (the builder's resolve() names them the
    same). There was one bt.bin for whatever chip was asked about last: with two
    cars whose Bluetooth boards differ, each one's check made the builder replace
    the other's build, and a car that never arrived twice in a row was never
    updated. Each chip's build now stays until a newer one for that chip."""
    return "bt" if chip == "s3" else f"bt-{chip}"


def firmware_sig_what(board, chip, car, nonce, build):
    """The line that is signed in front of an image: what the image is for. The
    signature was over the image alone, so any image ever sent stayed good for
    every other request: a recorded Bluetooth-board build could be handed to
    the main board (the same chip), or an older build, or another car's. The
    board makes the same line from what it asked for (fwSigWhat in
    airwatch_v2/airwatch_guard.h; tools/guard_test.cpp holds the same example
    as test_smoke.py). nonce: the n= of the request, a number the board makes
    up each time, so an answer recorded earlier fits no later request."""
    return f"AirWatch update|{board or 'main'}|{chip}|{car}|{nonce}|{build}\n".encode("utf-8")


def firmware_sig(data, key, what=b""):
    """An update's signature: HMAC-SHA256 over the line saying what it is for
    (firmware_sig_what) and the image, hex. The board works out the same over
    what it asked for and received, and installs nothing with a wrong one. (An
    update came with only an MD5 from this same reply.) '' without a key."""
    return hmac.new(key.encode("utf-8"), what + data, hashlib.sha256).hexdigest() if key else ""


def firmware_info(target="current"):
    """<target>.json written by the builder, or None. Newest build only."""
    try:
        with open(os.path.join(FIRMWARE, f"{target}.json"), encoding="utf-8") as f:
            info = json.load(f)
        if info.get("build") and info.get("md5") and int(info.get("size", 0)) > 0:
            return info
    except (OSError, ValueError):
        pass
    return None


def _firmware_json(name):
    try:
        with open(os.path.join(FIRMWARE, name), encoding="utf-8") as f:
            v = json.load(f)
        return v if isinstance(v, dict) else None
    except (OSError, ValueError):
        return None


def car_builds():
    """The builder's last result for each extra car's build: {car: status}, from
    the status_current-<car>.json it writes next to status.json. Nothing read
    these: a second car's build could fail for weeks (a typo in its cars/ file)
    and the review page went on saying all was well. Every car with a file in
    the builder's cars/ folder is here, also one whose board has never come
    home - it cannot, without a first build to install."""
    out = {}
    try:
        names = sorted(os.listdir(FIRMWARE))
    except OSError:
        return out
    for name in names:
        m = re.fullmatch(r"status_current-([a-z0-9][a-z0-9_-]{0,23})\.json", name)
        st = _firmware_json(name) if m else None
        if st:
            out[m.group(1)] = st
    return out


def cars_list():
    """For the review page: each car, its label, its drives' range, the board it
    uploaded from last, and its own build, the builder's last result for it and
    what that board runs (other cars)."""
    out, builds = [], car_builds()
    for c in cars_read():
        e = dict(c, label=car_label(c), first_drive=c["index"] * CAR_SPAN + 1)
        if c["key"]:
            e["build"] = firmware_info(f"current-{c['key']}")
            e["builder"] = builds.get(c["key"])
            try:
                with open(os.path.join(FIRMWARE, f"board-{c['key']}.json"), encoding="utf-8") as f:
                    e["runs"] = json.load(f)
            except (OSError, ValueError):
                e["runs"] = None
        out.append(e)
    return out


def firmware_status():
    """For the review page: the builds on offer, the builder's last results and
    what each board said it runs."""
    out = {"current": firmware_info(), "bt": firmware_info("bt"), "c5": firmware_info("c5"), "cars": cars_list(),
           "builder_cars": car_builds()}       # each extra car's last build result, known here or not yet
    for key, name in (("builder", "status.json"), ("board", "board.json"),
                      ("builder_bt", "status_bt.json"), ("board_bt", "board_bt.json"),
                      ("builder_c5", "status_c5.json"), ("board_c5", "board_c5.json")):
        try:
            with open(os.path.join(FIRMWARE, name), encoding="utf-8") as f:
                out[key] = json.load(f)
        except (OSError, ValueError):
            out[key] = None
    # the Bluetooth board's build shown: the one for the chip it last said it is
    chip = (out["board_bt"] or {}).get("chip") if isinstance(out["board_bt"], dict) else None
    if chip in CHIPS["bt"]:
        out["bt"] = firmware_info(bt_target(chip)) or out["bt"]
    return out


def log(msg):
    print(f"{now_local().strftime('%Y-%m-%d %H:%M:%S %Z')} {msg}", flush=True)


class Handler(BaseHTTPRequestHandler):
    server_version = "AirWatchReceiver/1"
    timeout = 30   # a board that drops Wi-Fi mid-upload must not hang a thread forever

    def log_message(self, fmt, *args):  # quieter default logging
        pass

    replied = False

    def send_response(self, code, message=None):
        self.replied = True             # see answered
        super().send_response(code, message)

    def reply(self, code, body, ctype="text/plain; charset=utf-8"):
        data = body.encode() if isinstance(body, str) else body
        self.send_response(code)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def send_image(self, data, what):
        """A firmware image, in pieces. The 30 s above is the socket's timeout,
        and Python counts it over the whole of one write: sent in one write,
        any download that took longer than 30 s in all was cut off, though the
        board was reading steadily. The main board writes the image to flash as
        it reads, so a build near the 2 MB slot or a weak link in the driveway
        takes that long; the board then kept its old firmware and tried again
        on every arrival, and nothing was logged here. In pieces, the 30 s is
        the longest wait for one piece: a board that has stopped reading is
        still dropped, a slow one gets all of it. A send that fails is logged."""
        sent = 0
        try:
            for i in range(0, len(data), 16384):
                self.wfile.write(data[i:i + 16384])
                sent = min(i + 16384, len(data))
        except OSError as e:                # a timeout is one too
            log(f"{what} to {self.client_address[0]} was cut off after {sent} of {len(data)} bytes "
                f"({'no progress for %d s' % self.timeout if isinstance(e, TimeoutError) else e})")
            self.close_connection = True    # nothing more can be read from this connection
            return False
        return True

    def sent_token(self):
        """X-AirWatch-Token as the bytes that were sent. The header arrives as
        text read one byte per character (Latin-1), so the two bytes the board
        sends for an "é" in the token are two characters here; written out as
        UTF-8 they became four, and a token with such a letter was refused on
        every request. Back to the bytes, and those are compared."""
        return self.headers.get("X-AirWatch-Token", "").encode("latin-1", "replace")

    def token_ok(self, what):
        got, want = self.sent_token(), TOKEN.encode("utf-8")
        # as bytes: compare_digest() raises on a str with a non-ASCII letter
        if TOKEN and hmac.compare_digest(got, want):
            return True
        # Lengths only, never the tokens. A shorter token here usually means
        # docker compose ate a "$..." part: write $ as $$ in the compose file.
        log(f"refused {what} from {self.client_address[0]}: bad token "
            f"(got {len(got)} bytes, expected {len(want)})")
        self.reply(403, "bad token")
        return False

    # ---- the board's drive number (GET /drive) ----
    # The board keeps its drive counter in its own storage, so a new board, or
    # one whose storage was erased, would start again at drive 1 and its
    # drives would be mixed up with old ones of the same number. On each
    # arrival home it asks for the highest drive number uploaded so far and
    # carries on after it (drive_get, and syncDriveNumber() on the board).
    def drive_get(self):
        if not self.token_ok("drive number"):
            return
        car = urllib.parse.parse_qs(request_url(self.path).query).get("car", [""])[0]
        idx = car_index(car, create=False)            # a car not seen yet has no drives here
        last, at = drive_last(idx) if idx is not None else (0, 0)
        self.reply(200, f"last={last} at={at}\n")     # in the car's own numbering

    # ---- firmware for the board (newest build only) ----
    def firmware(self, q):
        if not self.token_ok("update check"):
            return
        board = q.get("board", [""])[0]
        if board not in BOARDS:
            return self.reply(404, "no such board")
        target = BOARDS[board]
        # A main board gets its own car's build only (current-<car>: its screen,
        # address, boards), never another car's; no car = the first car.
        car = car_key(q.get("car", [""])[0])
        if not board and car:
            target = f"current-{car}"
        chip = q.get("chip", [""])[0] or CHIPS[board][0]
        if chip not in CHIPS[board]:
            return self.reply(404, "no such chip for that board")
        if board == "bt":
            target = bt_target(chip)
            # a builder from before each chip had its own files left a C3 / C6 build in bt.bin
            if target != "bt" and not firmware_info(target) and (firmware_info("bt") or {}).get("chip") == chip:
                target = "bt"
        info = firmware_info(target)
        have = q.get("have", [""])[0][:40]
        seen = (f"board-{car}.json" if car else "board.json") if not board else f"board_{board}.json"
        # what the board runs, for the review page (and the builder: which chip); only
        # for a car the receiver knows or builds for, so a typo makes no file
        known = not car or info or car in {c["key"] for c in cars_read() if c["key"]}
        if known:
            tmp = None
            try:
                os.makedirs(FIRMWARE, exist_ok=True)
                fd, tmp = tempfile.mkstemp(prefix=seen + ".", suffix=".tmp", dir=FIRMWARE)   # one per request
                os.fchmod(fd, 0o644)            # mkstemp makes it owner-only: readable like the others
                with os.fdopen(fd, "w", encoding="utf-8") as f:
                    json.dump({"have": have, "bad": q.get("bad", [""])[0][:40], "chip": chip,
                               "bad_why": q.get("bad_why", [""])[0][:12],
                               "at": now_local().isoformat(timespec="seconds")}, f)
                os.replace(tmp, os.path.join(FIRMWARE, seen))
            except OSError:
                if tmp and os.path.exists(tmp):
                    os.remove(tmp)
        what = f"{board} board" if board else "board"
        if not info:
            return self.reply(404, "no build yet")
        if info.get("chip", CHIPS[board][0]) != chip:   # swapped boards: the builder makes it next
            log(f"update check ({what}): the build on hand is for {info.get('chip')}, the board is {chip} - "
                f"the builder builds for {chip} within a minute")
            return self.reply(404, "no build for that chip yet")
        if have == info["build"]:
            log(f"update check from {self.client_address[0]} ({what}): {have} is current")
            self.send_response(204)
            self.end_headers()
            return
        # The build it went back from (crashed, or never reached home): it would
        # read the headers and hang up, after this end had queued the whole image
        # on every arrival. Told "nothing newer" instead; a newer build goes out.
        if q.get("bad", [""])[0][:40] == info["build"]:
            log(f"update check from {self.client_address[0]} ({what}): it went back from {info['build']} "
                f"and will not take it again - not sent; a newer build is")
            self.send_response(204)
            self.send_header("X-Skipped", info["build"])
            self.end_headers()
            return
        try:
            with open(os.path.join(FIRMWARE, f"{target}.bin"), "rb") as f:
                data = f.read()
        except OSError:                     # replaced between reading the .json and the .bin
            return self.reply(503, "build being replaced")
        if len(data) != info["size"] or hashlib.md5(data).hexdigest() != info["md5"]:
            log(f"firmware: {target}.bin does not match {target}.json - not served")
            return self.reply(503, "build being replaced")
        log(f"update: sending {info['build']} for the {what} to {self.client_address[0]} (it has {have or '?'})")
        self.send_response(200)
        self.send_header("Content-Type", "application/octet-stream")
        self.send_header("Content-Length", str(len(data)))
        self.send_header("X-Build", info["build"])
        self.send_header("X-MD5", info["md5"])
        # signed for this board, chip, car and this one request (see firmware_sig_what)
        nonce = q.get("n", [""])[0]
        if not re.fullmatch(r"[0-9a-f]{8,32}", nonce):
            nonce = ""
        what_for = firmware_sig_what(board, chip, "" if board else car, nonce, info["build"])
        for name, key in (("X-Sig", TOKEN), ("X-Sig-Key", UPDATE_KEY)):
            if key:
                self.send_header(name, firmware_sig(data, key, what_for))
        self.end_headers()
        self.send_image(data, f"update: sending {info['build']} for the {what}")

    # ---- upload from the board ----
    @answered
    def do_POST(self):
        url = request_url(self.path)
        if url.path == "/api/quiet":
            return self.quiet_post()
        if url.path == "/api/note":
            return self.note_post()
        if url.path == "/api/drive/delete":
            return self.drive_delete_post()
        if url.path == "/api/mark/delete":
            return self.mark_delete_post()
        if url.path == "/api/cars":
            return self.cars_post()
        if url.path != "/upload":
            return self.reply(404, "not found")
        if not self.token_ok("upload"):
            return
        q = urllib.parse.parse_qs(url.query)
        kind = q.get("kind", [""])[0]
        drive = re.sub(r"[^0-9]", "", q.get("drive", ["0"])[0])[:10] or "0"
        if kind not in KINDS:
            return self.reply(400, "bad kind")
        # which car: its drives are renumbered into its own range here (see CAR_SPAN)
        car_idx = car_index(q.get("car", [""])[0], mac=(q.get("mac", [""])[0] or "").upper()[:17] or None)
        drive = str(car_idx * CAR_SPAN + int(drive) % CAR_SPAN)
        # records the board wrote before it changed this drive's number (remap_drives)
        was, now, low = (int(re.sub(r"[^0-9]", "", q.get(k, ["0"])[0])[:10] or 0) % CAR_SPAN
                         for k in ("was", "now", "low"))
        try:
            length = int(self.headers.get("Content-Length", "-1"))
        except ValueError:
            length = -1
        if length < 0 or length > MAX_BYTES:
            return self.reply(411 if length < 0 else 413, "bad length")

        body = bytearray()
        while len(body) < length:
            chunk = self.rfile.read(min(65536, length - len(body)))
            if not chunk:
                break
            body.extend(chunk)
        if len(body) != length:
            log(f"short upload from {self.client_address[0]}: {len(body)} of {length} bytes")
            return self.reply(400, "short body")
        sent = len(body)
        raw_z = None
        if self.headers.get("X-AirWatch-Encoding", "") == "zblocks":
            # Logs the board keeps compressed (airwatch_zlog.h): the reply
            # confirms the bytes AS SENT (so the board deletes only a copy that
            # arrived whole); then they are unpacked into the usual text.
            raw_z = bytes(body)
            text, info = zlog_unpack(raw_z, 4 * MAX_BYTES)
            if info["damaged"] or info["lost"] or info["partial"] or info.get("over"):
                log(f"compressed {kind} upload from {self.client_address[0]}: {info} - "
                    "the raw upload is kept next to the text")
            else:
                raw_z = None                    # unpacked cleanly: the text is the whole of it
            crc_sent = zlib.crc32(body) & 0xFFFFFFFF
            body = remap_drives(text, car_idx, was, now, low)
            length = len(body)
            with UPLOAD_LOCK:
                path = self.save_upload(kind, drive, body)
                if raw_z is not None:
                    with open(path + ".z", "wb") as f:
                        f.write(raw_z)
            log(f"saved {path} ({length} bytes unpacked from {sent} stored compressed, {info['blocks']} blocks) "
                f"from {self.client_address[0]}")
            return self.upload_saved(path, f"OK {sent} {crc_sent:08x}")
        if self.headers.get("X-AirWatch-Encoding", "") == "zlib":
            # Compressed by the board; the reply confirms the ORIGINAL size and CRC.
            try:
                d = zlib.decompressobj()
                body = bytearray(d.decompress(bytes(body), 4 * MAX_BYTES))
                if d.unconsumed_tail or not d.eof:
                    raise ValueError("too large or incomplete")
            except (zlib.error, ValueError) as e:
                log(f"bad compressed upload from {self.client_address[0]}: {e}")
                return self.reply(400, "bad compressed body")
            length = len(body)

        crc = zlib.crc32(body) & 0xFFFFFFFF          # what the board sent: confirmed before renumbering
        with UPLOAD_LOCK:
            path = self.save_upload(kind, drive, remap_drives(body, car_idx, was, now, low))
        log(f"saved {path} ({length} bytes, crc {crc:08x}"
            + (f", sent compressed as {sent} bytes" if sent != length else "") + f") from {self.client_address[0]}")
        return self.upload_saved(path, f"OK {length} {crc:08x}")

    def upload_saved(self, path, answer):
        # Counted as waiting to be indexed BEFORE the reply: the board's next
        # request may be the quiet list, which waits for it (quiet_get).
        STORE.busy_enter()
        try:
            try:
                self.reply(200, answer)
            except OSError as e:            # the board hung up; the file is saved, index it anyway
                log(f"upload reply not delivered to {self.client_address[0]}: {e}")
            try:
                STORE.ingest(path)
            except Exception as e:          # the file is safe on disk either way
                log(f"index: could not read {path}: {e}")
        finally:
            STORE.busy_exit()
        quiet_build_soon()

    def save_upload(self, kind, drive, body):
        now = now_local()
        day = os.path.join(DATA, now.strftime("%Y-%m-%d"))
        os.makedirs(day, exist_ok=True)
        name = f"{now.strftime('%H%M%S')}_drive{drive}_{kind}.log"
        path = os.path.join(day, name)
        n = 1
        while os.path.exists(path):  # two uploads in the same second
            n += 1
            path = os.path.join(day, f"{now.strftime('%H%M%S')}_drive{drive}_{kind}_{n}.log")
        # Written under another name first and renamed when it is whole. It was
        # written straight to its upload name: a write that failed part-way (a full
        # disk) got no reply, so the board kept its copy, but the cut-off file stayed
        # and was read first at the next start; the board's whole copy, sent again,
        # was then taken for a repeat and its marks kept only the lines that had fitted.
        tmp = path + ".tmp"
        try:
            with open(tmp, "wb") as f:
                f.write(body)
                f.flush()
                os.fsync(f.fileno())
            os.replace(tmp, path)
        except BaseException:
            try:
                os.remove(tmp)
            except OSError:
                pass
            raise
        if kind == "seen":          # the full record is big: no second running copy of it
            return path
        with open(os.path.join(DATA, f"all-{kind}.log"), "ab") as f:
            f.write(body)
            if body and not body.endswith(b"\n"):
                f.write(b"\n")
            f.flush()
            os.fsync(f.fileno())
        return path

    def page_post_body(self):
        """JSON body of a review-page POST, or None (reply already sent)."""
        # The custom header can't be sent cross-site without a CORS preflight,
        # which this server never grants: other web pages can't post here.
        if self.headers.get("X-AirWatch") != "1":
            self.reply(403, "missing header")
            return None
        if not self.authorised():
            return None
        try:
            length = int(self.headers.get("Content-Length", "0"))
            if length < 0 or length > 65536:          # -1 would read until the client hangs up
                self.reply(413 if length > 65536 else 400, "bad length")
                return None
            req = json.loads(self.rfile.read(length) or b"{}")
        except (ValueError, RecursionError):          # not JSON, or brackets nested thousands deep
            self.reply(400, "bad request")
            return None
        # Every handler reads fields from an object. A number, a string or a list
        # raised an error in them and the connection was dropped; null looked
        # like "reply already sent" here and got no answer either.
        if not isinstance(req, dict):
            self.reply(400, "the body must be a JSON object")
            return None
        return req

    # ---- correct a mark / add a note (review page) ----
    def note_post(self):
        req = self.page_post_body()
        if req is None:
            return
        try:
            drive, mark = body_int(req["drive"]), body_int(req["mark"])
            saw, text = body_text(req.get("saw")).upper(), body_text(req.get("text"))
        except (KeyError, ValueError):
            return self.reply(400, "need drive and mark (whole numbers); saw and text are text")
        # UNSURE: kept, but counted as neither police nor nothing anywhere
        if saw not in ("", "POLICE", "NOTHING", "UNSURE"):
            return self.reply(400, "saw is POLICE, NOTHING or UNSURE")
        text = re.sub(r'[\r\n"]', " ", text)[:200].strip()
        if not saw and not text:
            return self.reply(400, "nothing to save")
        # Its own small file, like an upload: it survives a database rebuild.
        now = now_local()
        line = (f"#NOTE drive={drive} mark={mark}" + (f" saw={saw}" if saw else "")
                + (f' text="{text}"' if text else "") + f" at={now.isoformat(timespec='seconds')}\n")
        folder = os.path.join(DATA, "notes")
        os.makedirs(folder, exist_ok=True)
        with UPLOAD_LOCK:
            path = os.path.join(folder, f"{now.strftime('%Y%m%d-%H%M%S-%f')}_review_marks.log")
            with open(path, "w", encoding="utf-8") as f:
                f.write(line)
        STORE.ingest(path)
        quiet_build_soon()
        log(f"mark {drive}-{mark} corrected from the review page")
        return self.json({"ok": True})

    # ---- delete a drive or a mark (review page: a bench test, a false start) ----
    def drive_delete_post(self):
        """Every record of the drive (its marks with their device lines, samples,
        notes, journal lines, home Wi-Fi and arrival lines) moves to
        <data>/deleted/<when>-drive<n>/, wherever it was uploaded: a drive that
        ended without a sync goes up during the next one, in a file named after
        that one. Nothing is erased. The review page asks you to type the number."""
        req = self.page_post_body()
        if req is None:
            return
        try:
            drive, confirm = body_int(req["drive"]), body_int(req["confirm"])
        except (KeyError, ValueError):
            return self.reply(400, "need drive and confirm (whole numbers)")
        if drive <= 0 or confirm not in (drive, drive % CAR_SPAN):   # "Accord 5": 5 will do
            return self.reply(400, "confirm must be the same drive number")
        stamp = now_local().strftime("%Y%m%d-%H%M%S")
        where = f"deleted/{stamp}-drive{drive}"
        with UPLOAD_LOCK:     # with the index too: an upload for this drive can't land in between
            n, emptied = move_records(lambda first: record_drive(first) == drive, os.path.join(DATA, where))
            rows = STORE.forget_drive(drive, emptied)
        if not n and not rows:
            return self.reply(404, f"nothing logged for drive {drive}")
        if not n:     # its records had already left the logs (the first delete moved whole files): the lists only
            log(f"drive {drive} deleted from the review page: nothing left in the logs, {rows} indexed row(s) removed")
            return self.json({"ok": True, "records": 0, "rows": rows, "moved_to": "",
                              "note": "its logs had already been moved out earlier; it is now gone from the lists too"})
        quiet_inputs_changed()
        log(f"drive {drive} deleted from the review page: {n} record(s) moved to {where}, {rows} indexed row(s) removed")
        return self.json({"ok": True, "records": n, "rows": rows, "moved_to": where})

    def cars_post(self):
        """A car's name and owner (review page). Its key and index never change."""
        req = self.page_post_body()
        if req is None:
            return
        try:        # a key that is not text is no car's: it was about to be read as the first car's
            key = car_key(body_text(req.get("key")))
            name, owner = body_text(req.get("name")), body_text(req.get("owner"))
        except ValueError:
            return self.reply(400, "key, name and owner are text")
        with CARS_LOCK:
            cars = cars_read()
            car = next((c for c in cars if c["key"] == key), None)
            if car is None:
                return self.reply(404, "no such car")
            car["name"] = re.sub(r"[\r\n\"<>]", "", name)[:40].strip()
            car["owner"] = re.sub(r"[\r\n\"<>]", "", owner)[:40].strip()
            cars_write(cars)
        log(f"car {key or '(first)'!r} is now {car['name']!r} ({car['owner']!r})")
        return self.json(cars_list())

    def mark_delete_post(self):
        """One mark (a press: its header and device lines, and its notes)."""
        req = self.page_post_body()
        if req is None:
            return
        try:
            drive, mark = body_int(req["drive"]), body_int(req["mark"])
            uptime = None if req.get("uptime") is None else body_int(req["uptime"])
        except (KeyError, ValueError):
            return self.reply(400, "need drive and mark (whole numbers)")
        stamp = now_local().strftime("%Y%m%d-%H%M%S")
        where = f"deleted/{stamp}-drive{drive}-mark{mark}"

        def hit(first):
            if record_drive(first) != drive or record_field(first, "mark") != mark:
                return False
            if first.startswith("#NOTE "):
                return True
            return first.startswith("#MARK ") and (uptime is None or record_field(first, "uptime") == uptime)
        with UPLOAD_LOCK:     # with the index too (see drive_delete_post)
            n, emptied = move_records(hit, os.path.join(DATA, where))
            rows = STORE.forget_mark(drive, mark, uptime, emptied)
        if not n and not rows:
            return self.reply(404, f"no mark {mark} on drive {drive}")
        if not n:
            log(f"mark {drive}-{mark} deleted from the review page: nothing left in the logs, {rows} indexed row(s) removed")
            return self.json({"ok": True, "records": 0, "rows": rows, "moved_to": "",
                              "note": "its logs had already been moved out earlier; it is now gone from the lists too"})
        quiet_inputs_changed()
        log(f"mark {drive}-{mark} deleted from the review page: {n} record(s) moved to {where}, {rows} indexed row(s) removed")
        return self.json({"ok": True, "records": n, "rows": rows, "moved_to": where})

    # ---- quiet list for the board (token) ----
    def quiet_get(self):
        if not self.token_ok("quiet list"):
            return
        # A build starts (unless running) and waits for the board's uploads to be
        # indexed; this waits for it, within the board's 10 s.
        deadline = time.monotonic() + QUIET_WAIT_S
        quiet_build_soon()
        with _quiet_cv:
            while _quiet["building"] and time.monotonic() < deadline:
                _quiet_cv.wait(min(0.25, max(0.0, deadline - time.monotonic())))
            fresh = not _quiet["building"] and _quiet["key"] == _quiet_key()
            body, summary = _quiet["body"], _quiet["summary"]
        if body is None:                        # never built (just started, or it failed)
            log(f"quiet list not ready for {self.client_address[0]}: it keeps its own")
            return self.reply(503, "quiet list not ready")
        log(f"quiet list sent to {self.client_address[0]}: {summary}"
            + ("" if fresh else " (the previous list: the new one is still being built)"))
        self.reply(200, body)

    # ---- quiet list (review page buttons) ----
    def quiet_post(self):
        req = self.page_post_body()
        if req is None:
            return
        with QUIET_LOCK:
            entries = quiet_read()
            if "forget" in req or "unforget" in req:      # known police units
                mac = str(req.get("forget") or req.get("unforget")).upper()
                if not re.fullmatch(r"[0-9A-F]{2}(?::[0-9A-F]{2}){5}", mac):
                    return self.reply(400, "bad address")
                gone = [m for m in forget_read() if m != mac]
                if "forget" in req:
                    gone.append(mac)
                forget_write(gone)
                log(f"known-units forget list changed from {self.client_address[0]}: {len(gone)} entries")
                return self.json(auto_quiet_read())
            if "keep" in req or "unkeep" in req:          # keep-alerting list (automatic quieting)
                mac = str(req.get("keep") or req.get("unkeep")).upper()
                if not re.fullmatch(r"[0-9A-F]{2}(?::[0-9A-F]{2}){5}", mac):
                    return self.reply(400, "bad address")
                keep = [m for m in keep_read() if m != mac]
                if "keep" in req:
                    keep.append(mac)
                keep_write(keep)
                log(f"keep-alerting list changed from {self.client_address[0]}: {len(keep)} entries")
                return self.json(auto_quiet_read())
            if "remove" in req:
                if not isinstance(req["remove"], str):
                    return self.reply(400, "bad address")
                mac = req["remove"].upper()
                entries = [e for e in entries if e["mac"] != mac]
            elif "add" in req:
                a = req["add"] or {}
                try:
                    mac, lat, lon = str(a["mac"]).upper(), float(a["lat"]), float(a["lon"])
                    note = body_text(a.get("note"))
                except (KeyError, TypeError, ValueError, AttributeError, OverflowError):
                    return self.reply(400, "need mac, lat, lon (and a note that is text)")
                if not QUIET_ENTRY.match(f"{mac}@{lat:.5f},{lon:.5f}") or not (-90 <= lat <= 90 and -180 <= lon <= 180):
                    return self.reply(400, "bad entry")
                fx = [f for f in STORE.fixed() if f["mac"] == mac or siblings(f["mac"], mac)]
                near_police = any(f.get("at_police") or f.get("near_police_m") is not None for f in fx)
                # fixed() lists only what alerted on two drives or more, and measures from the
                # device's average position: also asked for this address and this very spot
                near_police = near_police or STORE.police_near(mac, lat, lon)
                if near_police and not req.get("force"):   # force: you confirmed it twice on the review page
                    return self.reply(409, "heard at or near a place you marked police: not quieted")
                if near_police:
                    log(f"quiet list: {mac} added near a police mark (confirmed on the review page)")
                entries = [e for e in entries if e["mac"] != mac]
                if len(entries) >= 64:
                    return self.reply(400, "the list is full (64)")
                entries.append({"mac": mac, "lat": lat, "lon": lon, "note": note})
            else:
                return self.reply(400, "nothing to do")
            quiet_write(entries)
        log(f"quiet list changed from {self.client_address[0]}: {len(entries)} entries")
        return self.json(quiet_read())

    # ---- review page ----
    def authorised(self):
        if not UI_PASSWORD:
            if UI_OPEN:
                # open: only under a name that is this machine's (see host_allowed)
                if host_allowed(self.headers.get("Host")):
                    return True
                log(f"refused a review page request from {self.client_address[0]}: the name it was asked under "
                    f"({(self.headers.get('Host') or '')[:80]!r}) is not this machine's (AIRWATCH_HOSTS adds one)")
                self.reply(403, HOST_REFUSED)
                return False
            self.reply(503, NO_PASSWORD_PAGE, "text/html; charset=utf-8")   # not open by default
            return False
        h = self.headers.get("Authorization", "")
        if h.startswith("Basic "):
            try:
                _, pw = base64.b64decode(h[6:]).decode().split(":", 1)
                if hmac.compare_digest(pw.encode("utf-8"), UI_PASSWORD.encode("utf-8")):
                    return True
            except Exception:
                pass
        self.send_response(401)
        self.send_header("WWW-Authenticate", 'Basic realm="AirWatch"')
        self.send_header("Content-Length", "0")
        self.end_headers()
        return False

    def json(self, obj):
        self.reply(200, json.dumps(obj, default=str), "application/json")

    def image_allowed(self):
        """A firmware image is never sent without a credential, also when the page is
        open (AIRWATCH_UI_OPEN): it is built with secrets.h, so it holds the upload
        token and the Wi-Fi and web passwords, and the open page handed it to anyone
        who could reach the port. With a page password that has been checked already
        (authorised). Without one: the upload token, in X-AirWatch-Token or as the
        password the browser asks for (any user name), so the page's download links
        still work. False: the reply has been sent."""
        if UI_PASSWORD:
            return True
        if not TOKEN:
            self.reply(403, "the image holds the passwords: not served without a token set (AIRWATCH_TOKEN)")
            return False
        want = TOKEN.encode("utf-8")
        got = [self.sent_token()]
        h = self.headers.get("Authorization", "")
        if h.startswith("Basic "):
            try:
                got.append(base64.b64decode(h[6:]).split(b":", 1)[1])
            except Exception:
                pass
        if any(hmac.compare_digest(g, want) for g in got):
            return True
        if len(got) > 1 or got[0]:
            log(f"refused a firmware download from {self.client_address[0]}: not the upload token")
        self.send_response(401)
        self.send_header("WWW-Authenticate", 'Basic realm="AirWatch firmware (password: the upload token)"')
        self.send_header("Content-Length", "0")
        self.end_headers()
        return False

    @answered
    def do_GET(self):
        url = request_url(self.path)
        if url.path == "/healthz":          # before the password: Docker's health check has none
            return self.reply(200, "ok zlib zblocks seen")  # compressed uploads, stored blocks, the full record
        if url.path == "/firmware":         # the board: token, not the page password
            return self.firmware(urllib.parse.parse_qs(url.query))
        if url.path == "/quiet":
            return self.quiet_get()
        if url.path == "/drive":           # the board: token, not the page password
            return self.drive_get()
        if not self.authorised():
            return
        q = urllib.parse.parse_qs(url.query)
        rel = urllib.parse.unquote(url.path).lstrip("/")
        api = {
            "api/summary": STORE.summary, "api/marks": lambda: marks_filtered(q), "api/journal": lambda: journal_filtered(q),
            "api/repeat": STORE.repeat, "api/fixed": STORE.fixed, "api/police": STORE.police,
            "api/map": STORE.map, "api/drives": drives_with_cars, "api/finder": STORE.finder, "api/cars": cars_list,
            "api/drops": lambda: drops_filtered(q), "api/firmware": firmware_status, "api/quiet": quiet_read,
            "api/autoquiet": auto_quiet_read,
            "api/resets": resets_read, "api/homelog": lambda: homelog_read(_q_int(q, "drive")), "api/scorecard": STORE.scorecard, "api/performance": STORE.performance, "api/arrivals": arrivals_read,
            "api/moves": STORE.moves, "api/channels": STORE.channels, "api/fleet": STORE.fleet_names,
        }
        if rel in ("", "index.html"):
            with open(os.path.join(STATIC, "index.html"), "rb") as f:
                page = f.read()
            # AIRWATCH_TZ reaches the page too: its times were US Eastern whatever was set
            tz = os.environ.get("AIRWATCH_TZ", "")
            if LOCAL is not None and re.fullmatch(r"[A-Za-z0-9_+\-]+(/[A-Za-z0-9_+\-]+)*", tz):
                page = page.replace(b'const TZ="America/New_York";', b'const TZ="' + tz.encode() + b'";', 1)
            return self.reply(200, page, "text/html; charset=utf-8")
        if rel in api:
            return self.json(api[rel]())
        if rel == "api/backtest":        # a proposed signature replayed against everything logged
            return self.json(STORE.backtest(q.get("kind", [""])[0].strip(), q.get("value", [""])[0],
                                            q.get("mode", ["exact"])[0].strip() or "exact"))
        if rel in ("api/seen", "api/seen_totals"):   # the full record, filtered (it is big: always a drive, a device or a search)
            drive = _q_int(q, "drive")
            mac = q.get("mac", [""])[0].strip()
            text = q.get("q", [""])[0].strip()
            if drive is None and not mac and not text:
                return self.reply(400, "need drive=, mac= or q=")
            if rel == "api/seen_totals":     # every match counted, past the row limit
                return self.json(STORE.seen_totals(drive=drive, mac=mac or None, q=text or None))
            return self.json(STORE.seen(drive=drive, mac=mac or None, q=text or None,
                                        limit=_q_int(q, "limit") or 2000))
        if rel == "api/track":
            return self.json(STORE.track(_q_int(q, "drive", needed=True) or 0))
        if rel == "api/device":
            mac = q.get("mac", [""])[0].strip().upper()
            if not re.fullmatch(r"[0-9A-F]{2}(?::[0-9A-F]{2}){5}", mac):
                return self.reply(400, "need mac=AA:BB:CC:DD:EE:FF")
            return self.json(STORE.device(mac))
        if rel == "api/mark":
            m = STORE.mark(_q_int(q, "id", needed=True) or 0)
            return self.json(m) if m else self.reply(404, "not found")
        if rel == "export":
            # Every drive asked for, or a refusal that says so. The list was cut to its
            # first 200 without a word: with more drives than that ("all" ticked, newest
            # first) the oldest were left out of a file taken to be everything.
            # A number too long to be a drive was cut into several that were never asked for.
            if re.search(r"\d{11}", q.get("drives", [""])[0]):
                return self.reply(400, "a drive number has at most 10 digits")
            drives = sorted({int(x) for x in re.findall(r"\d{1,10}", q.get("drives", [""])[0])})
            if not drives:
                return self.reply(400, "pick at least one drive")
            if len(drives) > EXPORT_MAX_DRIVES:
                return self.reply(400, f"too many drives for one export ({len(drives)}): at most {EXPORT_MAX_DRIVES}, "
                                       "pick fewer and export in parts")
            body = STORE.export(drives).encode()
            name = f"airwatch-drives-{drives[0]}" + (f"-{drives[-1]}" if len(drives) > 1 else "") + ".txt"
            self.send_response(200)
            self.send_header("Content-Type", "text/plain; charset=utf-8")
            self.send_header("Content-Length", str(len(body)))
            self.send_header("Content-Disposition", f'attachment; filename="{name}"')
            self.end_headers()
            return self.wfile.write(body)
        m_fw = re.fullmatch(r"firmware/(current(?:-([a-z0-9_-]+))?)\.bin", rel)
        if m_fw:      # for the first install by hand (board web page > update, or USB): any car's own build
            if not self.image_allowed():
                return
            target = m_fw.group(1)
            # a car known here, or one the builder has a file for: a new car's board has
            # never uploaded, and its first build has to be flashed by hand
            if (m_fw.group(2) is not None and m_fw.group(2) not in {c["key"] for c in cars_read() if c["key"]}
                    and m_fw.group(2) not in car_builds()):
                return self.reply(404, "no such car")
            info = firmware_info(target)
            if not info:
                return self.reply(404, "no build yet")
            try:
                with open(os.path.join(FIRMWARE, f"{target}.bin"), "rb") as f:
                    data = f.read()
            except OSError:
                return self.reply(503, "build being replaced")
            # the same check as /firmware: never a new .bin under the last build's name
            if len(data) != info["size"] or hashlib.md5(data).hexdigest() != info["md5"]:
                return self.reply(503, "build being replaced - try again in a moment")
            self.send_response(200)
            self.send_header("Content-Type", "application/octet-stream")
            self.send_header("Content-Length", str(len(data)))
            self.send_header("Content-Disposition", f'attachment; filename="airwatch-{target}-{info["build"]}.bin"')
            self.end_headers()
            return self.send_image(data, f"download of {target}.bin ({info['build']})")
        if rel == "files":
            return self.reply(200, self.index(), "text/html; charset=utf-8")
        # the raw uploads (.log files, and the .log.z copy kept of a damaged compressed one)
        try:
            full = os.path.realpath(os.path.join(DATA, rel))
        except ValueError:      # a NUL in the name (%00): no such file, not an error
            return self.reply(404, "not found")
        if (not full.startswith(os.path.realpath(DATA) + os.sep) or not full.endswith((".log", ".log.z"))
                or not os.path.isfile(full)):
            return self.reply(404, "not found")
        # streamed in pieces: all-samples.log grows to many MB over months
        try:
            f = open(full, "rb")
        except OSError:
            return self.reply(404, "not found")
        with f:
            size = os.fstat(f.fileno()).st_size
            self.send_response(200)
            packed = full.endswith(".z")    # bytes, not text: always saved, never shown
            self.send_header("Content-Type", "application/octet-stream" if packed else "text/plain; charset=utf-8")
            self.send_header("Content-Length", str(size))
            if packed or "dl" in q:
                self.send_header("Content-Disposition", f'attachment; filename="{os.path.basename(full)}"')
            self.end_headers()
            remaining = size                # exactly what was promised, even if the file grows meanwhile
            while remaining > 0:
                chunk = f.read(min(65536, remaining))
                if not chunk:
                    break
                self.wfile.write(chunk)
                remaining -= len(chunk)

    def index(self):
        rows = []
        for top in ("all-marks.log", "all-alerts.log", "all-samples.log", "all-resets.log", "all-arrival.log",
                    "all-homelog.log"):
            p = os.path.join(DATA, top)
            if os.path.isfile(p):
                rows.append(("", top, os.path.getsize(p)))
        days = sorted((d for d in os.listdir(DATA) if re.fullmatch(r"\d{4}-\d{2}-\d{2}", d)), reverse=True)
        for d in days:
            for fn in sorted(os.listdir(os.path.join(DATA, d)), reverse=True):
                rows.append((d, f"{d}/{fn}", os.path.getsize(os.path.join(DATA, d, fn))))
        items = "".join(
            f'<tr><td>{html.escape(day)}</td><td><a href="/{urllib.parse.quote(rel)}">{html.escape(rel)}</a></td>'
            f'<td>{size:,} B</td><td><a href="/{urllib.parse.quote(rel)}?dl=1">download</a></td></tr>'
            for day, rel, size in rows)
        return ("<!doctype html><meta charset=utf-8><meta name=viewport content='width=device-width'>"
                "<title>AirWatch uploads</title><style>body{font:15px system-ui;margin:16px;background:#111;color:#ddd}"
                "a{color:#7cf}td{padding:4px 10px;border-bottom:1px solid #333}</style>"
                f"<p><a href='/'>&larr; review page</a></p><h2>Uploaded files</h2>"
                f"<table>{items or '<tr><td>No uploads yet.</td></tr>'}</table>")


if __name__ == "__main__":
    if not TOKEN:
        raise SystemExit("Set AIRWATCH_TOKEN (the same value as UPLOAD_TOKEN in secrets.h).")
    if is_placeholder(TOKEN):
        raise SystemExit("AIRWATCH_TOKEN is still an example value from the repository (anyone can read it): "
                         "make your own (openssl rand -hex 24) and put the same in secrets.h as UPLOAD_TOKEN.")
    if UI_PASSWORD_PLACEHOLDER:
        log("AIRWATCH_UI_PASSWORD is still an example value from the repository: the review page stays OFF "
            "until it is your own (the boards' uploads and updates are not affected)")
    os.makedirs(DATA, exist_ok=True)
    upload_leftovers_remove()
    vendors = Vendors(DATA, log)
    vendors.load()
    STORE = Store(DATA, vendors, log)
    STORE.ingest_all()
    quiet_build_soon()                      # the board's quiet list, ready before it asks
    # vendor lists: refresh in the background (monthly), never blocks uploads
    threading.Thread(target=vendors.refresh_forever, daemon=True).start()
    log(f"listening on port {PORT}, saving to {DATA} (token: {len(TOKEN)} characters, review page: "
        f"{'password set' if UI_PASSWORD else 'OPEN (AIRWATCH_UI_OPEN)' if UI_OPEN else 'OFF until AIRWATCH_UI_PASSWORD is set'})")
    if UI_OPEN and not UI_PASSWORD:
        log("the open review page answers to addresses, localhost, names without a dot and .local / .lan names"
            + (f", and to {', '.join(sorted(HOSTS))} (AIRWATCH_HOSTS)" if HOSTS else
               "; for any other name set AIRWATCH_HOSTS"))
    ThreadingHTTPServer(("0.0.0.0", PORT), Handler).serve_forever()
