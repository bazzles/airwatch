#!/usr/bin/env python3
"""AirWatch firmware builder.

Every AIRWATCH_INTERVAL_MIN minutes (and at start-up) it fetches the public
repository and builds the firmware when either the firmware folder
(airwatch_v2/) or your secrets.h has changed since the last build. The result
replaces <data>/firmware/current.bin + current.json: only the newest build is
kept. The receiver serves it at /firmware and the board installs it the next
time it arrives home.

The three-board build's helpers are built too, each on its own (one failing
never holds up the others): airwatch_bt/ -> bt.bin + bt.json (Bluetooth board:
a XIAO ESP32-S3, -C3 or -C6) and airwatch_c5/ -> c5.bin + c5.json (5 GHz board,
XIAO ESP32-C5). The Bluetooth board is built for the chip the main board last
reported (the receiver keeps it in board_bt.json): swap boards and the next
build is for the new one, within a minute of the main board saying so. Each
chip's build has its own files (bt for the S3, bt-c3, bt-c6) and stays when
another chip is built, so two cars with different Bluetooth boards do not
replace each other's build. A chip's build that is on offer is rebuilt at
every check like the reported one, so it is never older than the source (and
removed if that build fails: none is offered rather than an old one). They have no network and no secrets: the main board fetches them
at home (/firmware?board=bt|c5) and passes them on over the wires between the
boards. Their build name: <short commit of the last change in that folder>.<4 hex of the
toolchain>.

Changes to secrets.h are picked up within a minute; GitHub is checked every
AIRWATCH_INTERVAL_MIN. (The review page's quiet list is not compiled in: the
board fetches it from the receiver on each arrival.)

Build name: <short commit of the last firmware change>.<4 hex of secrets.h>,
so editing secrets.h also reaches the board, and a commit that only touches
the server does not cause an update.

Several cars, one builder: a file per extra car in the cars/ folder next to
secrets.h (cars/accord.h, ...) holds only what differs for that car - its
screen, its fixed address, no helper boards - as #define lines (comments are
fine; no #if or #ifdef). Each is built on top of secrets.h into
current-<car>.bin (CAR_NAME set to the file's name), and the receiver hands
each board only its own car's build. secrets.h alone is the first car
(current.bin), as before.

Settings (environment):
  AIRWATCH_REPO          default https://github.com/nullexxx/airwatch.git
  AIRWATCH_BRANCH        default main
  AIRWATCH_INTERVAL_MIN  default 30
  AIRWATCH_SECRETS       default /secrets/secrets.h
  AIRWATCH_DATA          default /data
  AIRWATCH_BT_CHIP       s3 / c3 / c6: build the Bluetooth board for this chip
                         whatever the main board reports (default: unset)
  AIRWATCH_CARS          default /secrets/cars (the extra cars' files)
"""
import datetime
import hashlib
import json
import os
import re
import shutil
import subprocess
import time

REPO = os.environ.get("AIRWATCH_REPO", "https://github.com/nullexxx/airwatch.git")
BRANCH = os.environ.get("AIRWATCH_BRANCH", "main")
INTERVAL = max(5, int(os.environ.get("AIRWATCH_INTERVAL_MIN", "30"))) * 60
SECRETS = os.environ.get("AIRWATCH_SECRETS", "/secrets/secrets.h")
CARS = os.environ.get("AIRWATCH_CARS", "/secrets/cars")
CAR_FILE = re.compile(r"^[a-z0-9][a-z0-9_-]{0,23}\.h$")
DATA = os.environ.get("AIRWATCH_DATA", "/data")
OUT = os.path.join(DATA, "firmware")
WORK = os.environ.get("AIRWATCH_WORK", "/work")
SRC = os.path.join(WORK, "src")
BUILD = os.path.join(WORK, "build")
FQBN = "esp32:esp32:XIAO_ESP32S3:PSRAM=opi"
# BLE 5 needs no flags here: build_opt.h in airwatch_v2/ and airwatch_bt/
# switches it on for every file of the build (and a build without it stops).
APP_SLOT = 0x200000          # partitions.csv: each firmware slot is 2 MB

# The Bluetooth board's chips: board name and update slot (the S3's default
# 8 MB layout has 3.2 MB slots, the C3's and C6's 4 MB layout 1.25 MB).
BT_CHIPS = {
    "s3": ("esp32:esp32:XIAO_ESP32S3", 0x330000),
    "c3": ("esp32:esp32:XIAO_ESP32C3", 0x140000),
    "c6": ("esp32:esp32:XIAO_ESP32C6", 0x140000),
}

# What gets built. "out" names the files in <data>/firmware.
TARGETS = (
    {"name": "main", "sketch": "airwatch_v2", "fqbn": FQBN, "flags": (),
     "secrets": True, "out": "current", "slot": APP_SLOT, "chip": "s3"},
    {"name": "Bluetooth board", "sketch": "airwatch_bt", "flags": (),
     "secrets": False, "out": "bt", "chip": None},           # fqbn / slot: bt_chip()
    {"name": "5 GHz board", "sketch": "airwatch_c5", "fqbn": "esp32:esp32:XIAO_ESP32C5", "flags": (),
     "secrets": False, "out": "c5", "slot": 0x330000, "chip": "c5"},
)


def bt_chip():
    """The Bluetooth board's chip: AIRWATCH_BT_CHIP, else what the main board
    last reported (board_bt.json, written by the receiver), else the S3."""
    chip = os.environ.get("AIRWATCH_BT_CHIP", "").strip().lower()
    if chip in BT_CHIPS:
        return chip
    try:
        with open(os.path.join(OUT, "board_bt.json"), encoding="utf-8") as f:
            chip = json.load(f).get("chip", "")
    except (OSError, ValueError, AttributeError):
        chip = ""
    return chip if chip in BT_CHIPS else "s3"


def resolve(t, chip=None):
    """The target with its chip, board name and slot filled in (chip: the
    Bluetooth board's, when not the reported one)."""
    if t["chip"] is not None:
        return t
    chip = chip or bt_chip()
    fqbn, slot = BT_CHIPS[chip]
    # its own files per chip (the receiver's bt_target() names them the same); one status for the page
    out = t["out"] if chip == "s3" else f"{t['out']}-{chip}"
    return {**t, "chip": chip, "fqbn": fqbn, "slot": slot, "name": f"{t['name']} ({chip.upper()})",
            "out": out, "status": t["out"]}


def builds_of(t):
    """What to build for one target. One build, except for the Bluetooth
    board: every other chip whose build is on offer, then the reported chip.

    Only the reported chip was built, so a build kept for another chip stayed
    at the commit it was made from for as long as that chip was not the one
    reported, and the receiver handed it out as the newest: a C3 board fitted
    again after an S3 (flashed with today's source) was sent the months-old
    C3 build on its first arrival. The reported chip comes last because all
    chips share one status file, and the page should show the fitted board's."""
    if t["chip"] is not None:
        return [t]
    last = resolve(t)
    others = [resolve(t, c) for c in BT_CHIPS if c != last["chip"]]
    return [{**o, "spare": True} for o in others
            if os.path.isfile(os.path.join(OUT, f"{o['out']}.bin"))] + [last]


def drop_build(out):
    """Takes a build off offer (the receiver then answers "none built yet")."""
    for ext in ("bin", "json"):
        try:
            os.remove(os.path.join(OUT, f"{out}.{ext}"))
        except OSError:
            pass


try:
    from zoneinfo import ZoneInfo
    LOCAL = ZoneInfo(os.environ.get("AIRWATCH_TZ", "America/New_York"))   # EST / EDT
except Exception:
    LOCAL = None


def now():
    """US Eastern (EST/EDT), with its offset so the review page reads it right."""
    t = datetime.datetime.now(LOCAL) if LOCAL else datetime.datetime.now().astimezone()
    return t.isoformat(timespec="seconds")


def log(msg):
    print(f"{now().replace('T', ' ')} {msg}", flush=True)


# Bare words in a setting that are no secret: replacing "true" or "default"
# all through the compiler's output would leave it unreadable.
_PLAIN_WORDS = frozenset(
    "true false nullptr NULL HIGH LOW auto bool break case char class const continue default define "
    "delete double else enum error extern float inline long namespace note operator private protected "
    "public return short signed sizeof static struct switch template this throw typedef typename "
    "union unsigned using virtual void volatile warning while".split())
_NUMBER = re.compile(r"[-+]?(0[xX][0-9a-fA-F]+|(\d+\.?\d*|\.\d+)([eE][-+]?\d+)?)[uUlLfF]*")
# The settings that hold text (secrets.example.h; the smoke test keeps this in
# step with it): written without quotes, whatever stands there is the value.
_TEXT = frozenset(
    "HOME_WIFI_SSID HOME_WIFI_PASSWORD HOME_WIFI_BSSID WEB_USER WEB_PASSWORD ROAD_AP_SSID ROAD_AP_PASSWORD "
    "UPLOAD_URL UPLOAD_TOKEN HOME_STATIC_IP HOME_GATEWAY HOME_SUBNET HOME_DNS QUIET_ROUTERS CAR_NAME UPDATE_KEY".split())
# (UPDATE_KEY: the key updates are signed with, where a build has one.)
# ... and the ones that are a number or a switch, where a number is no secret.
_NUMERIC = re.compile(r"HOME_LAT|HOME_LON|AUTO_UPDATE|ALERT_SOUND|ENABLE_LINK|OLED_[A-Z0-9_]+")
_QUOTED = rb'"((?:[^"\\]|\\.)*)"'
# What "UTF-8 with BOM" puts before a file's first line. The compiler skips it;
# the line-by-line reading here has to as well.
_BOM = b"\xef\xbb\xbf"


def _plain(value, name, names):
    """A value without quotes that gives nothing away. Which setting it
    belongs to decides, not what it looks like: a Wi-Fi password of digits
    with its quotes forgotten is a number to look at, and so is a token in
    capitals a constant. So for a setting that holds text nothing is plain;
    for one that is a number or a switch a number, a keyword, another
    setting's name and a constant in capitals (LED_BUILTIN) are; and for a
    name this does not know only the words the compiler's own messages are
    made of."""
    if name in _TEXT:
        return False
    if value in _PLAIN_WORDS or value in names:
        return True
    return bool(_NUMERIC.fullmatch(name)
                and (_NUMBER.fullmatch(value) or re.fullmatch(r"[A-Z_][A-Z0-9_]*", value)))


def _settings(secrets):
    """(name, what is written for it) for each line of secrets.h that could
    hold a value. A #define first, the space after its name not required
    (#define UPLOAD_TOKEN"abc). Then any other line that names a text setting,
    with what follows the name - a directive mistyped (#defin), or the value
    declared (const char* WEB_PASSWORD = "...) - and failing that any line
    with a quote in it, under the file's name. A line ending in a backslash
    goes on in the next, as it does for the compiler. Lines that are a
    comment from their start are left out: the compiler never quotes them. So
    are #error lines, which set nothing: hiding the builder's own one would
    hide why the build failed."""
    out = []
    for line in re.sub(rb"\\\r?\n", b" ", (secrets or b"").removeprefix(_BOM)).splitlines():
        line = line.strip()
        if not line or line.startswith(b"//") or re.match(rb"#[ \t]*error\b", line):
            continue
        m = re.match(rb"#[ \t]*define[ \t]+([A-Za-z_]\w*)(.*)$", line)
        if not m:
            m = re.search(rb"\b(" + "|".join(sorted(_TEXT)).encode() + rb")\b(.*)$", line)
            if m and re.match(rb"#[ \t]*(undef|ifdef|ifndef|if|elif)\b", line):
                continue                           # the name alone, no value
        if m:
            out.append((m.group(1).decode("ascii", "replace"), m.group(2)))
        elif b'"' in line or b"'" in line:
            out.append(("secrets.h", line))
    return out


def scrub(text, secrets):
    """Compiler output without what secrets.h holds: an error in a line that
    uses a setting quotes that line, or the macro's expansion, and this text
    goes to status.json, the review page, the MCP server and the container's
    log. Every quoted value of 4 characters or more is replaced by its name,
    and so is each entry of a list (6 or more).

    A value written wrongly is a value all the same, and it is the one the
    compiler quotes, because the mistake is what stops the build: a password
    with its closing quote left off, in single quotes, or with no quotes at
    all. So what is left of a setting's line once its well-formed "..." are
    taken out is replaced as well, without its stray quote. Without quotes
    the compiler reads it as code and names it piece by piece ('correct' was
    not declared, then 'horse'), so each run of letters and digits in it (4 or
    more) goes too. What this cannot hide is a piece shorter than that. Call
    this with the whole output and cut it afterwards: a value cut in two no
    longer matches."""
    found = _settings(secrets)
    names = {name for name, _ in found}
    hide = {}                                  # value -> its setting's name

    def add(value, name, least=4):
        for v in {value, value.replace(b'\\"', b'"').replace(b"\\\\", b"\\")}:
            v = v.decode("utf-8", "replace")
            if len(v) >= least:
                hide.setdefault(v, name)

    for name, rest in found:
        rest = rest.strip()
        values = re.findall(_QUOTED, rest)     # written as it should be
        left = re.sub(_QUOTED, b" ", rest).strip().lstrip(b"=").strip()
        head = re.split(rb"//|/\*", left, maxsplit=1)[0].strip().rstrip(b";").strip()
        bare = False
        if b'"' in head or b"'" in head:
            # A quote with no partner (or single quotes): to the compiler the text
            # runs to the end of the line, through anything that looks like a
            # comment ("http://...), so that is taken too; and the part before
            # the comment by itself, for a short password with a real comment after.
            for v in (left, head):
                v = v[1:] if v[:1] in b"\"'" else v
                v = v[:-1] if v[-1:] in b"\"'" else v
                values.append(v.strip())
                # ... and from the quote on, where the line began with something else
                values += [q.strip() for q in re.split(rb"[\"']", v, maxsplit=1)[1:]]
        elif re.search(rb"\w", head) and not _plain(head.decode("utf-8", "replace"), name, names):
            bare = True
            # with what looks like a comment as well: an address without its
            # quotes ends at the "//" for the compiler, and is shown whole
            values += [head, left]
        for v in values:
            add(v, name)
            # a list (QUIET_ROUTERS: address@place; ...) may be quoted in part
            for part in re.split(rb"[;@\s]+", v):
                add(part.strip(b"\"'") if bare else part, name, 6)
        if bare:
            for piece in re.findall(rb"[A-Za-z0-9_]{4,}", head):
                word = piece.decode("ascii")
                if word not in _PLAIN_WORDS and word not in names:
                    add(piece, name)
    for value in sorted(hide, key=lambda v: -len(v)):   # the longest first: a shorter one may be part of it
        text = text.replace(value, f"<{hide[value]}>")
    return text


def run(*cmd, cwd=None, timeout=1800, secrets=None):
    """secrets: the secrets.h the command was given. Its values are taken out of
    what the command printed BEFORE that is cut to its last 1,500 characters: a
    password lying across the cut kept its second half."""
    p = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True, timeout=timeout)
    if p.returncode != 0:
        output = p.stdout + p.stderr
        if secrets is not None:
            output = scrub(output, secrets)
        raise RuntimeError(f"{' '.join(cmd[:3])} failed:\n{output[-1500:]}")
    return p.stdout.strip()


def write_json(name, obj):
    os.makedirs(OUT, exist_ok=True)
    tmp = os.path.join(OUT, name + ".tmp")
    with open(tmp, "w", encoding="utf-8") as f:
        json.dump(obj, f, indent=1)
    os.replace(tmp, os.path.join(OUT, name))


def status(result, target="current", **extra):
    name = "status.json" if target == "current" else f"status_{target}.json"
    write_json(name, {"result": result, "at": now(), **extra})


def current_build(target="current"):
    """The build on offer, or None: also when its .bin is missing (then it is built again)."""
    if not os.path.isfile(os.path.join(OUT, f"{target}.bin")):
        return None
    try:
        with open(os.path.join(OUT, f"{target}.json"), encoding="utf-8") as f:
            return json.load(f).get("build")
    except (OSError, ValueError):
        return None


def update_source():
    if not os.path.isdir(os.path.join(SRC, ".git")):
        shutil.rmtree(SRC, ignore_errors=True)
        run("git", "clone", "--filter=blob:none", "--branch", BRANCH, REPO, SRC, timeout=600)
    else:
        try:
            run("git", "fetch", "--filter=blob:none", "origin", BRANCH, cwd=SRC, timeout=600)
            run("git", "reset", "--hard", "FETCH_HEAD", cwd=SRC)
        except Exception:      # a timeout is not a RuntimeError
            # A kill or a power cut in the middle of git leaves a lock file (or a
            # damaged object), and every later check would fail on it. Nothing in
            # the clone is worth keeping: the next check makes a new one. That
            # also happens after a network error, at the cost of one more clone.
            shutil.rmtree(SRC, ignore_errors=True)
            raise


def local_inputs():
    """secrets.h: what changes without a commit."""
    try:
        with open(SECRETS, "rb") as f:
            return f.read()
    except OSError:
        return b""


def cars():
    """The extra cars: (name, file contents), from cars/<name>.h (lower case)."""
    try:
        names = sorted(n for n in os.listdir(CARS) if CAR_FILE.match(n))
    except OSError:
        return []
    out = []
    for n in names:
        try:
            with open(os.path.join(CARS, n), "rb") as f:
                out.append((n[:-2], f.read()))
        except OSError:
            pass
    return out


# A string or char literal (group 1, kept: "http://..." holds no comment), a
# comment, or (group 2) a "/*" that is never closed.
_C_COMMENT = re.compile(rb"""("(?:\\.|[^"\\\n])*"|'(?:\\.|[^'\\\n])*')|//[^\n]*|/\*.*?\*/|(/\*)""", re.S)


def car_secrets(secrets, car, text):
    """secrets.h with one car's settings on top: each #define in its file
    replaces secrets.h's (#undef first), #undef lines pass through, anything
    else is ignored. Comments are taken out first, as the compiler does: a
    #define inside /* */ is not a setting. #if / #ifdef are not followed (the
    #defines inside them are applied all the same). CAR_NAME is always the
    file's name: the receiver serves this build to the board that asks for that
    car."""
    lines = [b"", b"// ---- car: " + car.encode() + b" (cars/" + car.encode() + b".h) ----"]
    text = text.removeprefix(_BOM)                 # or a #define on the first line is not seen
    text = text.replace(b"\r\n", b"\n").replace(b"\r", b"\n")
    text = text.replace(b"\\\n", b" ")             # a "\\"-continued #define is one line
    unclosed = []

    def blank(m):
        if m.group(2):
            unclosed.append(True)
        return m.group(1) or b" "

    text = _C_COMMENT.sub(blank, text)
    if unclosed:
        # what follows may be meant to be switched off: build none of it
        lines.append(b'#error "cars/' + car.encode() + b'.h: a /* comment is never closed"')
        text = b""
    for raw in text.split(b"\n"):
        line = raw.strip()
        m = re.match(rb"#\s*define\s+([A-Za-z_]\w*)\b(.*)$", line)
        if m and m.group(1) != b"CAR_NAME":
            lines += [b"#undef " + m.group(1), b"#define " + m.group(1) + m.group(2)]
        elif re.match(rb"#\s*undef\s+[A-Za-z_]\w*\s*$", line):
            lines.append(line)
    lines += [b"#undef CAR_NAME", b'#define CAR_NAME "' + car.encode() + b'"', b""]
    return secrets + b"\n".join(lines)


def watched():
    """Checked every minute: secrets.h, the cars' files and the Bluetooth board's chip."""
    return local_inputs() + b"|" + b"|".join(n.encode() + b"=" + t for n, t in cars()) + b"|" + bt_chip().encode()


def check_once():
    if os.path.isdir(SECRETS):
        # Docker makes a folder by that name when the file was missing at the
        # first start. This used to be reported as "no secrets.h", which sent
        # people to copy their file INTO the folder, where it is never read.
        status("waiting", error=f"secrets.h at {SECRETS} is a folder, not a file. Docker made it because "
                                "the file was not there when the container was first started. On the host: "
                                "delete that folder (it belongs to root), put your secrets.h in its place, "
                                "then recreate the container (docker compose up -d --force-recreate "
                                "airwatch-builder); a restart alone keeps the folder")
        log(f"{SECRETS} is a folder, not a file - nothing to build (delete it, put the file there, recreate the container)")
        return
    if not os.path.isfile(SECRETS):
        status("waiting", error=f"no secrets.h at {SECRETS}: mount yours there (read-only)")
        log(f"no {SECRETS} yet - nothing to build")
        return
    secrets = local_inputs()
    if b"UPLOAD_URL" not in secrets:
        log("warning: secrets.h has no UPLOAD_URL - a board running this build cannot update itself")

    update_source()
    failed = False
    for t in TARGETS:
        if not os.path.isdir(os.path.join(SRC, t["sketch"])):
            continue                        # an older repository without that board
        for b in builds_of(t):
            ok = build_target(b, secrets)
            if not ok and b.get("spare"):
                # A failed build keeps the previous one, which is right for the
                # board that is fitted (it has nothing better). For a chip that
                # is not the one reported, the previous one is by now an old
                # build that would be sent to the next board of that chip as
                # the newest, so it goes; that chip is built again once such a
                # board reports. Still a failed build: it is tried again.
                drop_build(b["out"])
                log(f"{b['name']}: its earlier build is taken off offer (it is older than the source)")
            failed = not ok or failed
    main = TARGETS[0]
    names = set()
    for car, text in cars():                # each extra car: the main board's firmware with its settings
        names.add(car)
        t = {**main, "name": f"main ({car})", "out": f"current-{car}"}
        failed = not build_target(t, car_secrets(secrets, car, text)) or failed
    forget_cars(names)
    return failed


def forget_cars(names):
    """A car whose file is gone from cars/: its last result goes too. The review
    page shows each car's result (status_current-<car>.json), and a failure of a
    car that no longer exists would stay there for good. Its last build is kept."""
    try:
        found = os.listdir(OUT)
    except OSError:
        return
    for fn in found:
        m = re.fullmatch(r"status_current-(.+)\.json", fn)
        if m and m.group(1) not in names:
            try:
                os.remove(os.path.join(OUT, fn))
            except OSError:
                pass


def build_target(t, secrets):
    sketch_dir, out = t["sketch"], t["out"]
    st = t.get("status", out)               # the status file's name (the Bluetooth board: one for all its chips)
    commit = run("git", "log", "-1", "--abbrev=7", "--format=%h", "--", sketch_dir, cwd=SRC)
    subject = run("git", "log", "-1", "--format=%s", "--", sketch_dir, cwd=SRC)
    # the build flags and the toolchain are part of the name: a build made
    # by an older builder (other flags or versions) is replaced
    salt = " ".join(t["flags"]) + "|" + os.environ.get("AIRWATCH_TOOLCHAIN", "") + "|" + t["fqbn"]
    inputs = (secrets if t["secrets"] else b"") + b"|" + salt.encode()
    build = f"{commit}.{hashlib.sha256(inputs).hexdigest()[:4]}"
    if build == current_build(out):
        status("up to date", st, build=build, chip=t["chip"])
        log(f"{t['name']}: {build} already built")
        return True

    log(f"{t['name']}: building {build}: {subject}")
    status("building", st, build=build, chip=t["chip"])
    sketch = os.path.join(BUILD, sketch_dir)
    out_dir = os.path.join(BUILD, "out-" + out)
    shutil.rmtree(sketch, ignore_errors=True)
    shutil.rmtree(out_dir, ignore_errors=True)
    shutil.copytree(os.path.join(SRC, sketch_dir), sketch)
    if t["secrets"]:
        with open(os.path.join(sketch, "secrets.h"), "wb") as f:
            f.write(secrets)
    with open(os.path.join(sketch, "build_id.h"), "w", encoding="utf-8") as f:
        f.write(f'#define AIRWATCH_BUILD "{build}"\n')
    try:
        run("arduino-cli", "compile", "--fqbn", t["fqbn"], *t["flags"], "--output-dir", out_dir, sketch,
            secrets=secrets if t["secrets"] else b"")
        with open(os.path.join(out_dir, f"{sketch_dir}.ino.bin"), "rb") as f:
            image = f.read()
        if not image or len(image) > t["slot"]:
            raise RuntimeError(f"firmware is {len(image)} bytes; a slot holds {t['slot']}")
    except Exception as e:
        why = scrub(str(e), secrets if t["secrets"] else b"")[-1500:]
        status("failed", st, build=build, chip=t["chip"], error=why)
        log(f"{t['name']}: build {build} FAILED - it keeps the previous one\n{why}")
        return False
    finally:
        # the copy with your passwords is not kept around
        shutil.rmtree(sketch, ignore_errors=True)

    os.makedirs(OUT, exist_ok=True)
    tmp = os.path.join(OUT, f"{out}.bin.tmp")
    with open(tmp, "wb") as f:
        f.write(image)
        f.flush()
        os.fsync(f.fileno())
    os.replace(tmp, os.path.join(OUT, f"{out}.bin"))   # newest only: replaces the last one
    write_json(f"{out}.json", {"build": build, "md5": hashlib.md5(image).hexdigest(), "size": len(image),
                               "built_at": now(), "commit": commit, "message": subject, "chip": t["chip"]})
    shutil.rmtree(out_dir, ignore_errors=True)
    status("built", st, build=build, chip=t["chip"])
    where = "the board installs it" if t["secrets"] else "the main board passes it on"
    log(f"{t['name']}: built {build} ({len(image):,} bytes): {where} when it next gets home")
    return True


def main():
    if os.environ.get("AIRWATCH_ONCE"):     # one check, then exit (testing)
        return check_once()
    log(f"watching {REPO} ({BRANCH}) every {INTERVAL // 60} min, secrets.h every minute")
    last_check, last_local = 0.0, None
    quick = 0                          # retries in 5 min in a row (a real compile error fails every time)
    while True:
        local = watched()
        if time.time() - last_check >= INTERVAL or local != last_local:
            if last_local is not None and local != last_local:
                log("secrets.h, a car's file or the Bluetooth board's chip changed")
                quick = 0              # new input: its own 3 quick retries
            last_check, last_local = time.time(), local
            try:
                failed = check_once()
            except Exception as e:     # network down, GitHub unreachable ...: try again in 5 min, not 30
                status("error", error=str(e)[-1500:])
                log(f"check failed (trying again in 5 min): {e}")
                last_check = time.time() - INTERVAL + 300
                failed = None
            if failed and quick < 3:   # a build failed (out of disk, memory ...): again in 5 min, 3 times
                quick += 1
                last_check = time.time() - INTERVAL + 300
                log(f"a build failed: trying again in 5 min ({quick} of 3)")
            elif failed is False:
                quick = 0
        time.sleep(60)


if __name__ == "__main__":
    main()
