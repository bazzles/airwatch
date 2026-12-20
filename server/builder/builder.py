#!/usr/bin/env python3
"""AirWatch firmware builder.

Every AIRWATCH_INTERVAL_MIN minutes (and at start-up) it fetches the public
repository and builds the firmware when either the firmware folder
(airwatch_v2/) or your secrets.h has changed since the last build. The result
replaces <data>/firmware/current.bin + current.json: only the newest build is
kept. The receiver serves it at /firmware and the board installs it the next
time it arrives home.

The three-board build's helpers are built too, each on its own (one failing
never holds up the others): airwatch_bt/ -> bt.bin + bt.json (Bluetooth board,
XIAO ESP32-S3) and airwatch_c5/ -> c5.bin + c5.json (5 GHz board, XIAO
ESP32-C5). They have no network and no secrets: the main board fetches them
at home (/firmware?board=bt|c5) and passes them on over the wires between the
boards. Their build name: <short commit of the last change in that folder>.<4 hex of the
toolchain>.

Changes to secrets.h are picked up within a minute; GitHub is checked every
AIRWATCH_INTERVAL_MIN. (The review page's quiet list is not compiled in: the
board fetches it from the receiver on each arrival.)

Build name: <short commit of the last firmware change>.<4 hex of secrets.h>,
so editing secrets.h also reaches the board, and a commit that only touches
the server does not cause an update.

Settings (environment):
  AIRWATCH_REPO          default https://github.com/nullexxx/airwatch.git
  AIRWATCH_BRANCH        default main
  AIRWATCH_INTERVAL_MIN  default 30
  AIRWATCH_SECRETS       default /secrets/secrets.h
  AIRWATCH_DATA          default /data
"""
import datetime
import hashlib
import json
import os
import shutil
import subprocess
import time

REPO = os.environ.get("AIRWATCH_REPO", "https://github.com/nullexxx/airwatch.git")
BRANCH = os.environ.get("AIRWATCH_BRANCH", "main")
INTERVAL = max(5, int(os.environ.get("AIRWATCH_INTERVAL_MIN", "30"))) * 60
SECRETS = os.environ.get("AIRWATCH_SECRETS", "/secrets/secrets.h")
DATA = os.environ.get("AIRWATCH_DATA", "/data")
OUT = os.path.join(DATA, "firmware")
WORK = os.environ.get("AIRWATCH_WORK", "/work")
SRC = os.path.join(WORK, "src")
BUILD = os.path.join(WORK, "build")
FQBN = "esp32:esp32:XIAO_ESP32S3:PSRAM=opi"
# BLE 5 (extended adverts; long range is a switch on the board) without
# patching NimBLE-Arduino's nimconfig.h: the define goes to every C / C++ file,
# libraries included (the ESP32 core leaves these two properties empty).
# NimBLE-Arduino 2.6.0 reads MYNEWT_VAL_BLE_EXT_ADV (and #undefs the older
# CONFIG_BT_NIMBLE_EXT_ADV); both are passed so either version works.
_BLE5 = "-DCONFIG_BT_NIMBLE_EXT_ADV=1 -DMYNEWT_VAL_BLE_EXT_ADV=1"
BLE5_FLAGS = (
    "--build-property", f"compiler.c.extra_flags={_BLE5}",
    "--build-property", f"compiler.cpp.extra_flags={_BLE5}",
)
APP_SLOT = 0x200000          # partitions.csv: each firmware slot is 2 MB

# What gets built. "out" names the files in <data>/firmware.
TARGETS = (
    {"name": "main", "sketch": "airwatch_v2", "fqbn": FQBN, "flags": BLE5_FLAGS,
     "secrets": True, "out": "current", "slot": APP_SLOT},
    {"name": "Bluetooth board", "sketch": "airwatch_bt", "fqbn": "esp32:esp32:XIAO_ESP32S3", "flags": BLE5_FLAGS,
     "secrets": False, "out": "bt", "slot": 0x330000},      # default 8 MB layout: 3.2 MB slots
    {"name": "5 GHz board", "sketch": "airwatch_c5", "fqbn": "esp32:esp32:XIAO_ESP32C5", "flags": (),
     "secrets": False, "out": "c5", "slot": 0x330000},
)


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


def run(*cmd, cwd=None, timeout=1800):
    p = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True, timeout=timeout)
    if p.returncode != 0:
        raise RuntimeError(f"{' '.join(cmd[:3])} failed:\n{(p.stdout + p.stderr)[-1500:]}")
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
        run("git", "fetch", "--filter=blob:none", "origin", BRANCH, cwd=SRC, timeout=600)
        run("git", "reset", "--hard", "FETCH_HEAD", cwd=SRC)


def local_inputs():
    """secrets.h: what changes without a commit."""
    try:
        with open(SECRETS, "rb") as f:
            return f.read()
    except OSError:
        return b""


def check_once():
    if not os.path.isfile(SECRETS):
        status("waiting", error=f"no secrets.h at {SECRETS}: mount yours there (read-only)")
        log(f"no {SECRETS} yet - nothing to build")
        return
    secrets = local_inputs()
    if b"UPLOAD_URL" not in secrets:
        log("warning: secrets.h has no UPLOAD_URL - a board running this build cannot update itself")

    update_source()
    for t in TARGETS:
        if not os.path.isdir(os.path.join(SRC, t["sketch"])):
            continue                        # an older repository without that board
        build_target(t, secrets)


def build_target(t, secrets):
    sketch_dir, out = t["sketch"], t["out"]
    commit = run("git", "log", "-1", "--abbrev=7", "--format=%h", "--", sketch_dir, cwd=SRC)
    subject = run("git", "log", "-1", "--format=%s", "--", sketch_dir, cwd=SRC)
    # the build flags and the toolchain are part of the name: a build made
    # by an older builder (other flags or versions) is replaced
    salt = " ".join(t["flags"]) + "|" + os.environ.get("AIRWATCH_TOOLCHAIN", "")
    inputs = (secrets if t["secrets"] else b"") + b"|" + salt.encode()
    build = f"{commit}.{hashlib.sha256(inputs).hexdigest()[:4]}"
    if build == current_build(out):
        status("up to date", out, build=build)
        log(f"{t['name']}: {build} already built")
        return

    log(f"{t['name']}: building {build}: {subject}")
    status("building", out, build=build)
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
        run("arduino-cli", "compile", "--fqbn", t["fqbn"], *t["flags"], "--output-dir", out_dir, sketch)
        with open(os.path.join(out_dir, f"{sketch_dir}.ino.bin"), "rb") as f:
            image = f.read()
        if not image or len(image) > t["slot"]:
            raise RuntimeError(f"firmware is {len(image)} bytes; a slot holds {t['slot']}")
    except Exception as e:
        status("failed", out, build=build, error=str(e)[-1500:])
        log(f"{t['name']}: build {build} FAILED - it keeps the previous one\n{e}")
        return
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
                               "built_at": now(), "commit": commit, "message": subject})
    shutil.rmtree(out_dir, ignore_errors=True)
    status("built", out, build=build)
    where = "the board installs it" if t["secrets"] else "the main board passes it on"
    log(f"{t['name']}: built {build} ({len(image):,} bytes): {where} when it next gets home")


def main():
    if os.environ.get("AIRWATCH_ONCE"):     # one check, then exit (testing)
        return check_once()
    log(f"watching {REPO} ({BRANCH}) every {INTERVAL // 60} min, secrets.h every minute")
    last_check, last_local = 0.0, None
    while True:
        local = local_inputs()
        if time.time() - last_check >= INTERVAL or local != last_local:
            if last_local is not None and local != last_local:
                log("secrets.h changed")
            last_check, last_local = time.time(), local
            try:
                check_once()
            except Exception as e:     # network down, GitHub unreachable ...: try again in 5 min, not 30
                status("error", error=str(e)[-1500:])
                log(f"check failed (trying again in 5 min): {e}")
                last_check = time.time() - INTERVAL + 300
        time.sleep(60)


if __name__ == "__main__":
    main()
