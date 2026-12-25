"""Parsers for the board's mark log and alert journal.

Mark log:
  #MARK drive=.. mark=.. saw=POLICE|NOTHING type=DURING_ALERT|NO_ALERT ...
  WIFI <mac> frames=.. ch=.. rssi=.. ... ssid=".." ...   (heard in the 30 s window)
  BLE  <mac> addr=public|random rssi=.. ... cid=.. svc=.. name=".." adv=..
  ALERT|EARLIER <mac> tier=.. src=.. rssi=.. beeped=yes|no shown=yes|no label=".." at=lat,lon mph=.. why=[..]
  #NOTE drive=.. mark=.. saw=.. text=".."
Alert journal:
  A drive=.. up=.. time=.. tier=.. src=.. mac=.. best=.. ... at=lat,lon mph=..
    [hushed=stopped] [sound=off] why=[..]
An alert line (A, ALERT, EARLIER) that does not end in its why=[..] was cut: it is
read as far as it is whole (cut_fields), and "cut" says so.
"""
import datetime
import math
import re

_KV = re.compile(r'(\w+)=("([^"]*)"|\[[^\]]*\]|\S+)')


def kv(text):
    out = {}
    for m in _KV.finditer(text):
        out[m.group(1)] = m.group(3) if m.group(3) is not None else m.group(2)
    return out


# The board ends every alert line - an "A" line of the journal, an ALERT or
# EARLIER line of a mark - with why=[...], and has since its first version.
_WHOLE_ALERT = re.compile(r"\swhy=\[[^\]]*\]\s*$")


def cut_short(line):
    """True for an alert line that does not end in its why=[...]: it was cut (an
    upload that ended mid-line, storage that filled). What it says up to the cut
    still counts: which device was alerting at a police press, that a router once
    alerted POLICE. What it no longer says is not "none": read plainly, a cut line
    gave the device a label of '"Cradlep' or no label at all, and one label that
    is not a plain router's keeps a router off the automatic quiet list for as
    long as the line is in the index. So the parsers read it with cut_fields(),
    and the quiet rules ask cut_said() (store.Store._said). An alert that really
    had no label says label="" on a whole line."""
    return not _WHOLE_ALERT.search(line or "")


def cut_fields(text):
    """The fields of a cut line that are certainly whole, and the one the cut fell
    in: (dict, (key, text so far) or None). A quoted or bracketed value that was
    never closed runs to the end of the line. A bare value at the very end may be
    half of itself (tier=HI, at=37.50000,-7): left out, since nothing says."""
    text = (text or "").rstrip()
    out, part = {}, None
    for m in _KV.finditer(text):
        v = m.group(2)
        if m.group(3) is None and (v[0] == '"' or (v[0] == "[" and not v.endswith("]"))):
            part = (m.group(1), text[m.start(2) + 1:])
            break
        if m.end() == len(text) and m.group(3) is None and v[0] != "[":
            break
        out[m.group(1)] = m.group(3) if m.group(3) is not None else v
    return out, part


def cut_said(line):
    """What a cut alert line says about the device's label and why=, for the rules
    that silence: {"label": its label if that was whole, else None (unknown, which
    is not the same as none), "label_part" / "why_part": the start of the one the
    cut fell in, else None}. Read from the raw line, so an index that stored such
    a line the old way ('"Cradlep') need not be rebuilt."""
    d, part = cut_fields(line)
    key, text = part or (None, None)
    return {"label": _label(d["label"]) if "label" in d else None,
            "label_part": text if key == "label" else None,
            "why_part": text if key == "why" else None}


_INT_MAX = 2 ** 63 - 1      # what one SQLite integer column holds


def _int(v, default=None):
    """A whole number, or default. A damaged line can carry any run of digits;
    one too long for the index would stop the whole file from being read."""
    try:
        n = int(v)
    except (TypeError, ValueError):
        return default
    return n if -_INT_MAX <= n <= _INT_MAX else default


def _float(v, default=None):
    """A finite number, or default: float() also reads "nan" and "inf", and
    neither is a speed or half of a position."""
    try:
        f = float(v)
    except (TypeError, ValueError):
        return default
    return f if math.isfinite(f) else default


_MAX_S = 10 ** 8             # over three years: no board stays powered that long


def _count_s(v, per_s=1):
    """A count since power-on or a length of time (seconds; per_s=1000 for
    milliseconds), or None. A damaged line can run digits together into one no
    date can hold, and every page that turned it into a time stopped on it."""
    n = _int(v)
    return n if n is not None and 0 <= n <= _MAX_S * per_s else None


def _ms(v):
    """'1234ms' -> 1234"""
    if v is None:
        return None
    return _count_s(str(v).rstrip("ms"), 1000)


def _pos(lat, lon):
    """A position is both halves or nothing. A line cut inside its position
    ("at=40.64222," or a header ending "lat=40.64214 lon=-") used to be stored
    as a latitude with no longitude; every analysis asks only whether there is
    a latitude, so that one row stopped the journal, the map and the quiet list
    for good. A half that is no place on earth is damage of the same kind. (A
    cut that leaves a shorter number that still reads, "at=40.64222,-7", puts
    one point in the wrong place: one damaged line, as anywhere else.)"""
    lat, lon = _float(lat), _float(lon)
    if lat is None or lon is None or abs(lat) > 90 or abs(lon) > 180:
        return None, None
    return lat, lon


def _latlon(at):
    if not at or "," not in at:
        return None, None
    return _pos(*at.split(",", 1))


_STAMP = re.compile(r"20[0-9]{2}-[0-9]{2}-[0-9]{2}T[0-9]{2}:[0-9]{2}:[0-9]{2}Z")


def stamp(v):
    """The clock time a line carries ("2026-11-25T18:29:18Z"), None unless it is a
    whole one. Full storage cuts a line anywhere, inside its time= too, and half a
    time ("2026-12-25T15:3", "2") sorts among the whole ones and reads as some
    other day. The line itself is kept as the board wrote it."""
    if not v or not _STAMP.fullmatch(v):
        return None
    try:
        datetime.datetime.strptime(v, "%Y-%m-%dT%H:%M:%SZ")
    except ValueError:                  # the right shape, but no such day or hour (damaged)
        return None
    return v


def _timeline(v):
    """'-80,,-70' -> [-80, None, -70] (strongest signal per second; None = not heard)"""
    if not v:
        return None
    return [_int(x) if x else None for x in v.split(",")]


def _speed(d):
    if "mph" in d:
        return _float(d["mph"])
    if "spd" in d:  # very old logs: km/h
        v = _float(d["spd"])
        return None if v is None else round(v / 1.609, 1)
    return None


def _label(label):
    """The board's "Ignored Fleet" label, said plainly (older logs carry it)."""
    if label in ("Ignored Fleet", "Fire/EMS/school"):
        return "Fire/EMS/school (silenced)"
    return f"{label} (silenced)" if label in ("Commercial fleet", "Business router") else label


def parse_marks(text):
    """Returns (marks, notes). Each mark: dict with header fields and 'lines'.
    A header or note with no drive or mark number (the board keeps only the
    start of a mark when its storage fills; a line can be damaged) is left out
    with the lines under it: nothing can be filed under it, and one such row
    in the index stops every analysis that sorts by drive."""
    marks, notes, cur = [], [], None
    for lineno, raw in enumerate(text.splitlines()):
        line = raw.rstrip("\r")
        if not line:
            continue
        if line.startswith("#MARK") or line.startswith("#SAMPLE"):
            d = kv(line)
            sample = line.startswith("#SAMPLE")   # background sample: no button, saw=AUTO
            lat, lon = _pos(d.get("lat"), d.get("lon"))
            cur = {
                "drive": _int(d.get("drive")), "mark": _int(d.get("n" if sample else "mark")),
                "saw": "AUTO" if sample else d.get("saw"), "type": d.get("type"),
                "uptime": _seconds(d.get("uptime")),
                "heard": _int(d.get("heard")), "time": stamp(d.get("time")),
                "lat": lat, "lon": lon, "mph": _speed(d),
                "alerting": d.get("alerting"), "lead": d.get("lead") or d.get("last_lead"),
                "last_alert": d.get("last_alert"), "followup_of": _int(d.get("followup_of")),
                "header": line, "lines": [],
            }
            if cur["drive"] is None or cur["mark"] is None:
                cur = None
                continue
            marks.append(cur)
        elif line.startswith("#NOTE"):
            d = kv(line)
            if _int(d.get("drive")) is None or _int(d.get("mark")) is None:
                continue
            notes.append({"drive": _int(d.get("drive")), "mark": _int(d.get("mark")),
                          "saw": d.get("saw"), "text": d.get("text"), "raw": line, "line": lineno})
        elif cur is not None:
            parts = line.split(None, 2)
            if len(parts) < 2 or parts[0] not in ("WIFI", "BLE", "ALERT", "EARLIER"):
                continue
            cut = parts[0] in ("ALERT", "EARLIER") and cut_short(line)
            if cut and len(parts) < 3:       # cut in or right after the address: which device, nobody knows
                continue
            d = cut_fields(parts[2])[0] if cut else kv(parts[2] if len(parts) > 2 else "")
            lat, lon = _latlon(d.get("at"))
            cur["lines"].append({
                "kind": parts[0], "mac": parts[1].upper(),
                "rssi": _int(d.get("rssi")), "best": _int(d.get("best")),
                "ch": _int(d.get("ch")), "ssid": d.get("ssid"), "name": d.get("name"),
                "cid": d.get("cid"), "svc": d.get("svc"), "wps": d.get("wps"), "vie": d.get("vie"),
                "frames": d.get("frames"), "peer": (d.get("peer") or "").upper() or None,
                "secs": _int(d.get("secs")), "first_ms": _ms(d.get("first")), "ago_ms": _ms(d.get("ago")),
                "addr": d.get("addr"), "adv": d.get("adv"),
                "alerted": d.get("alerted"), "tier": d.get("tier"), "src": d.get("src"),
                # ALERT / EARLIER lines. shown=: was it on the screen as an alert (yes), or only
                # tracked so far (no: still waiting out the fleet check, a quiet-list router,
                # a silenced fleet)? beeped=: did a jingle or heartbeat really play for it.
                # An alert can be shown and not heard: its beep held back while stopped, a car
                # that sounds only POLICE, the board muted. None on WIFI / BLE lines and in
                # older logs (beeped= came first and meant "announced" then; see store.SHOWN_SQL).
                "beeped": {"yes": True, "no": False}.get(d.get("beeped")),
                "shown": {"yes": True, "no": False}.get(d.get("shown")),
                "label": _label(d.get("label")), "why": d.get("why"),
                "at_lat": lat, "at_lon": lon, "at_mph": _speed(d) if d.get("at") else None,
                "tl": _timeline(d.get("tl")), "from": _latlon(d.get("from")), "to": _latlon(d.get("to")),
                "probes": [x for x in (d.get("probes") or "").split("|") if x] or None,
                "joined": [x for x in (d.get("joined") or "").split("|") if x] or None,
                "fp": (d.get("fp") or "").upper() or None, "net": d.get("net"),
                "apch": _int(d.get("apch")), "hidden": d.get("hidden") == "yes",
                "raw": line, "cut": cut,
            })
    return marks, notes


def _seconds(v):
    """'845s' -> 845"""
    if v is None:
        return None
    return _count_s(str(v).rstrip("s"))


def parse_seen(text):
    """The full record: #SEEN blocks, each a header (drive, uptime and, with a
    clock, time= / lat= / lon=) and one line per device per stay in range:
      WIFI <mac> frames=BP ch=6 rssi=<best> secs=<n> start=<s> dur=<s> best_at=<s>
           [ssid= probes= joined= peer= wps= vie= fp= net= apch= hidden=] [at=lat,lon mph=] [from=lat,lon]
           [ongoing=yes] [cut=yes]
      BLE  <mac> addr=random rssi= secs= start= dur= best_at= [name= cid= svc= adv=] ... [phone=yes]
    start / best_at are seconds since power-on; "t0" is the clock time of
    power-on from the block header when it has one, so the reader can turn them
    into times. ongoing = still in range when written (a later line for the same
    stay replaces it)."""
    out, hdr = [], None
    for raw in text.splitlines():
        line = raw.rstrip("\r")
        if not line:
            continue
        if line.startswith("#SEEN"):
            d = kv(line)
            up = _seconds(d.get("uptime"))
            t0 = None
            tm = stamp(d.get("time"))
            if tm and up is not None:
                t0 = datetime.datetime.fromisoformat(tm.replace("Z", "+00:00")).timestamp() - up
            hdr = {"drive": _int(d.get("drive")), "t0": t0}
            if hdr["drive"] is None:       # a damaged header: its lines belong to no drive
                hdr = None
            continue
        if hdr is None or line.startswith("#"):
            continue
        parts = line.split(None, 2)
        if len(parts) < 2 or parts[0] not in ("WIFI", "BLE"):
            continue
        d = kv(parts[2] if len(parts) > 2 else "")
        start, dur = _seconds(d.get("start")), _seconds(d.get("dur"))
        if start is None:
            continue
        lat, lon = _latlon(d.get("at"))
        flat, flon = _latlon(d.get("from"))
        out.append({
            "drive": hdr["drive"], "kind": parts[0], "mac": parts[1].upper(),
            "start": start, "dur": dur or 0, "best_at": _seconds(d.get("best_at")),
            "t0": hdr["t0"], "best": _int(d.get("rssi")), "secs": _int(d.get("secs")),
            "ch": _int(d.get("ch")), "apch": _int(d.get("apch")), "frames": d.get("frames"),
            "ssid": d.get("ssid"), "name": d.get("name"), "addr": d.get("addr"),
            "cid": d.get("cid"), "svc": d.get("svc"), "adv": d.get("adv"), "wps": d.get("wps"),
            "vie": d.get("vie"), "fp": (d.get("fp") or "").upper() or None, "net": d.get("net"),
            "peer": (d.get("peer") or "").upper() or None,
            "probes": [x for x in (d.get("probes") or "").split("|") if x] or None,
            "joined": [x for x in (d.get("joined") or "").split("|") if x] or None,
            "hidden": d.get("hidden") == "yes", "phone": d.get("phone") == "yes",
            "lat": lat, "lon": lon, "mph": _float(d.get("mph")) if d.get("at") else None,
            "from_lat": flat, "from_lon": flon,
            "ongoing": d.get("ongoing") == "yes", "cut": d.get("cut") == "yes",
        })
    return out


def parse_alerts(text):
    out = []
    for raw in text.splitlines():
        line = raw.rstrip("\r")
        if not line.startswith("A "):
            continue
        cut = cut_short(line)
        d = cut_fields(line[2:])[0] if cut else kv(line[2:])
        if _int(d.get("drive")) is None or not d.get("mac"):   # damaged: no drive or device to file it under
            continue
        lat, lon = _latlon(d.get("at"))
        out.append({
            "drive": _int(d.get("drive")), "up": _count_s(d.get("up")), "time": stamp(d.get("time")),
            "tier": d.get("tier"), "src": d.get("src"), "mac": (d.get("mac") or "").upper(),
            "best": _int(d.get("best")), "ch": _int(d.get("ch")), "dur": _count_s(d.get("dur")),
            "seen": _int(d.get("seen")), "label": _label(d.get("label")), "ssid": d.get("ssid"),
            "lat": lat, "lon": lon, "mph": _speed(d),
            "muted": d.get("muted") == "yes", "ongoing": d.get("ongoing"), "ended": d.get("ended"),
            "why": d.get("why"), "tl": _timeline(d.get("tl")),
            "from": _latlon(d.get("from")), "to": _latlon(d.get("to")),
            "moved": _int(d.get("moved")), "cluster": d.get("cluster") == "yes",
            "asked": d.get("asked"), "wps": d.get("wps"), "raw": line,
            # shown and logged, but its sound was held back: stopped where it had beeped
            # already (hushed=stopped), or this car sounds only some alerts (sound=off)
            "hushed": d.get("hushed") == "stopped", "sound_off": d.get("sound") == "off", "cut": cut,
        })
    return out
