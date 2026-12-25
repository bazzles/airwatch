"""Smoke test for CI: parse sample logs, index them, run every analysis."""
import os
import shutil
import tempfile

import logparse
from store import Store
from vendors import Vendors

MARKS = """#MARK drive=7 mark=1 saw=POLICE type=DURING_ALERT uptime=480s heard=3 obs_dropped=2 drops=1 ble_drops=0 ie_over=3 q_ie=10/10 q_hdr=12/64 q_ble=2/24 evicted=0 phone_shed=4 build=abc1234.beef ble=on ble_ext=5 ble_coded=0 time=2026-11-25T18:29:18Z lat=40.64214 lon=-75.49438 mph=21 alerting=LOW lead="Cradlepoint GW" in_range=1
WIFI 00:30:44:12:34:56 frames=BR ch=6 rssi=-56 secs=9 ago=1844ms first=16780ms ssid="GRTC-MT Wifi" vie=8CFDF0 fp=1A2B3C4D apch=4 alerted=LOW
WIFI 10:74:6F:00:00:01 frames=PM ch=1 rssi=-82 secs=1 ago=19ms first=19ms ssid="GRTC-Radio" probes="GRTC-Radio|govt" joined="GRTC-Fleet"
BLE  00:25:DF:00:00:02 addr=public rssi=-98 secs=1 ago=6658ms first=6658ms adv=0201060303FDFE07FF4C0012020003 alerted=QUIET
ALERT 00:30:44:12:34:56 tier=LOW src=WIFI rssi=-59 ch=6 ago=1844ms seen=21 in_range_for=14s beeped=yes label="Cradlepoint GW" ssid="GRTC-MT Wifi" best=-55 at=40.64202,-75.49477 mph=32 tl=-80,,-60,-55 from=40.642,-75.495 to=40.6423,-75.4941 why=[PRF_LO|]
#NOTE drive=7 mark=1 saw=POLICE text="patrol truck"
"""
SAMPLES = """#SAMPLE drive=8 n=1 type=NO_ALERT uptime=400s heard=1 obs_dropped=0 time=2026-11-26T12:00:00Z lat=40.7 lon=-75.4 mph=45 alerting=NONE
WIFI AC:91:9B:00:00:03 frames=BR ch=1 rssi=-70 secs=5 ago=500ms first=20000ms ssid="HomeNet_1234"
#SAMPLE drive=8 n=2 type=DURING_ALERT uptime=700s heard=1 obs_dropped=0 time=2026-11-26T12:05:00Z lat=40.8 lon=-75.4 mph=40 alerting=LOW
WIFI 00:30:44:12:34:57 frames=BR ch=6 rssi=-60 secs=5 ago=500ms first=9000ms ssid="Other" fp=1A2B3C4D alerted=LOW
"""
ALERTS = """A drive=7 up=467 time=2026-11-25T18:29:02Z tier=LOW src=WIFI mac=00:30:44:12:34:56 best=-48 ch=6 dur=32 seen=44 label="Cradlepoint GW" ssid="GRTC-MT Wifi" at=40.64222,-75.49419 mph=8 tl=-70,-60 from=40.642,-75.495 to=40.6423,-75.4941 moved=640 cluster=yes why=[PRF_LO|]
"""

# encounters: quick presses on one drive that say the same thing are one sighting
from store import encounters, evidence
_ms = [{"id": 1, "drive": 5, "mark": 1, "uptime": 100, "saw": "POLICE", "saw_effective": "POLICE", "followup_of": None},
       {"id": 2, "drive": 5, "mark": 2, "uptime": 150, "saw": "POLICE", "saw_effective": "POLICE", "followup_of": None},
       {"id": 3, "drive": 5, "mark": 3, "uptime": 400, "saw": "POLICE", "saw_effective": "POLICE", "followup_of": None},
       {"id": 4, "drive": 5, "mark": 4, "uptime": 160, "saw": "NOTHING", "saw_effective": "NOTHING", "followup_of": None},
       {"id": 5, "drive": 6, "n": 1, "mark": 1, "uptime": 120, "saw": "AUTO", "saw_effective": "AUTO", "followup_of": None}]
_e = encounters(_ms)
assert _e[1] == _e[2] != _e[3] and _e[4] != _e[2] and _e[5] == ("s", 5)
assert evidence("[PRF_HI|ECHO|]", "WIFI", None) == "echo only"
assert evidence("[PRF_HI|]", "WIFI", -80) == "Wi-Fi address"
assert evidence("[BLE_ADDR|BLE_SVC|]", "BLE", -70) == "BT address + service"
assert evidence("[SSID_LO|PROBE|]", "WIFI", -58) == "Wi-Fi searched name"
from store import equipment, strength, label_info, LABELS, NAME_ONLY_FAMILIES
# every label the firmware can write has an explicit mapping (no "Other")
_ino = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "airwatch_v2", "airwatch_v2.ino")
if os.path.exists(_ino):
    import re as _re
    _src = open(_ino, encoding="utf-8").read() + "".join(
        open(os.path.join(os.path.dirname(_ino), h), encoding="utf-8").read() for h in ("airwatch_match.h", "airwatch_sigs.h"))
    _fw = (set(_re.findall(r'"([^"]+)",\s*CAT_[A-Z_]+', _src)) | set(_re.findall(r'_LABEL(?:\[\])?\s*=\s*"([^"]+)"', _src))
           | set(_re.findall(r'suppressDevice\([^,]+,\s*"([^"]+)"', _src)) | {"Govt network"})
    assert len(_fw) > 90 and not (_fw - set(LABELS)), sorted(_fw - set(LABELS))
assert equipment("Axon Body Cam") == "Body camera" and equipment("Axon") == "Axon device (camera, TASER or dock)"
assert equipment("VA State Police") == "Agency network" and equipment("Cradlepoint GW") == "Cellular router"
assert label_info("Axon? (WNC)")[2] and not label_info("Axon")[2]           # "?" stays visible as uncertain
# a network NAME is never a police-equipment identification, whatever its tier
for _l, (_eq, _, _) in LABELS.items():
    for _t in ("HIGH", "LOW", "ECHO"):
        for _ev in ("Wi-Fi network name", "Wi-Fi searched name", "Wi-Fi address + network name", "echo only"):
            if _eq in NAME_ONLY_FAMILIES or _ev in ("Wi-Fi network name", "Wi-Fi searched name", "echo only"):
                assert strength(_t, _ev, _l) != "police equipment ID", (_l, _t, _ev)
assert strength("HIGH", "Wi-Fi network name", "VA State Police") == "agency network"
assert strength("HIGH", "Wi-Fi address", "Axon") == "police equipment ID"
# a rugged laptop identified is the equipment, not the agency; a known unit is learned, not a signature
assert strength("HIGH", "WPS", "Panasonic Toughbook") == "equipment family" == strength("HIGH", "WPS", "Getac System HW")
assert strength("HIGH", "Wi-Fi address", "Known police unit") == "known unit"
assert strength("HIGH", "Wi-Fi address", "Axon? (WNC)") == "possible"           # uncertain ID: never more
assert strength("HIGH", "Wi-Fi address + network name", "Police Dept") == "police-type name"
assert strength("LOW", "echo only", "Axon") == "indirect" and strength("HIGH", "BT company", "Axon/TASER BLE") == "maker code only"

# Microsoft CDP beacons: scenario 0x01, then device type in the low 5 bits (drive 220)
from store import ble_ms_device
assert ble_ms_device("1EFF0600010F2022B68D78AA44E23CF440F77F572703BA44E6A1771F5945DC") == "Windows laptop"
assert ble_ms_device("1EFF060001092022CA6284D71E7551406B19969E92FE0902AD6FC005F5C341") == "Windows desktop"
assert ble_ms_device("02010603FF060003") == ""            # not a CDP beacon (Swift Pair scenario)
assert ble_ms_device("0201060303FDFE07FF4C0012020003") == "" and ble_ms_device("zz") == ""

marks, notes = logparse.parse_marks(MARKS)
assert len(marks) == 1 and len(marks[0]["lines"]) == 4 and notes[0]["text"] == "patrol truck"
assert marks[0]["lines"][1]["probes"] == ["GRTC-Radio", "govt"]
assert marks[0]["lines"][1]["joined"] == ["GRTC-Fleet"]
assert marks[0]["lines"][3]["tl"] == [-80, None, -60, -55]
assert logparse.parse_marks(SAMPLES)[0][0]["saw"] == "AUTO"
assert logparse.parse_alerts(ALERTS)[0]["tl"] == [-70, -60]
assert logparse.parse_alerts(ALERTS)[0]["moved"] == 640 and logparse.parse_alerts(ALERTS)[0]["cluster"]
_a = logparse.parse_alerts('A drive=9 up=5 tier=HIGH src=WIFI mac=04:E8:B9:00:00:01 best=-58 label="Govt laptop" asked="govt" wps="HP/OfficeJet" why=[SSID_HI|PROBE|]')[0]
assert _a["asked"] == "govt" and _a["wps"] == "HP/OfficeJet"

with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as d:
    day = os.path.join(d, "2026-11-26")
    os.makedirs(day)
    for name, text in (("1_drive7_marks.log", MARKS), ("2_drive8_samples.log", SAMPLES), ("3_drive7_alerts.log", ALERTS)):
        with open(os.path.join(day, name), "w") as f:
            f.write(text)
    s = Store(d, Vendors(d, log=lambda *a: None), log=lambda *a: None)
    s.ingest_all()
    assert s.summary()["marks"] == 1 and s.summary()["samples"] == 2
    _j = s.journal()["alerts"]
    assert _j and all({"equipment", "strength", "where", "with"} <= set(a["summary"]) for a in _j)
    for fn in (s.marks, s.journal, s.repeat, s.fixed, s.police, s.map, s.drives, s.finder, s.moves):
        fn()
    _m = s.mark(s.marks()[0]["id"])
    assert _m["lines"]
    _h = [l for l in _m["lines"] if l["kind"] in ("WIFI", "BLE")]
    assert all("pn" in l and "spot" in l and "home" in l for l in _h)
    assert any(n["name"] == "govt" and n["searched"] for l in _h for n in l["names"])
    assert "GRTC-MT Wifi" in s.export([7])
    sc = {r["label"]: r for r in s.scorecard()}
    assert sc["Cradlepoint GW"]["alerts"] == 1 and sc["Cradlepoint GW"]["confirmed"] == 1
    assert sc["Cradlepoint GW"]["strength"] == "possible" and sc["Cradlepoint GW"]["equipment"] == "Cellular router"
    _pf = s.performance()
    assert (_pf["police"], _pf["hit"], _pf["miss"], _pf["hit_rate"]) == (1, 1, 0, 100), _pf
    assert all(0.0 <= c["quality"] <= 1.0 for c in s.finder()["candidates"]), "finder quality out of range"
    assert _pf["hits_by_band"] == {"2.4 GHz": 1} and sum(x["police"] for x in _pf["by_setup"]) == 1, _pf
    # movement shows a device is mobile, not that it is in a vehicle; only its kind says "vehicle"
    import store
    assert store.vehicle_association("Cradlepoint GW", "moves").startswith("mobile: in a vehicle or carried"), \
        store.vehicle_association("Cradlepoint GW", "moves")
    assert store.vehicle_association("Coban Unit", "travelled with you") == \
        "travelled the same way as you, and this kind of equipment is usually mounted in a vehicle"
    assert "vehicle-associated" not in store.vehicle_association("Sierra Wireless", "moves")
    assert sc["Cradlepoint GW"]["hit_rate"] == 100 and sc["Cradlepoint GW"]["moved_median"] == 640
    assert any(c["secs"] == 9 for c in s.police()["sightings"][0]["candidates"])
    j = s.journal()["alerts"][0]
    assert j["moved"] == 640 and j["cluster"] == 1
    assert s.channels() == [{"channel": 4, "band": "2.4", "devices": 1, "off_centre": 1}]   # heard on ch 6, says 4
    dr = s.drops()[0]
    assert dr["drive"] == 7 and dr["drops"] == 1 and dr["ie_over"] == 3
    assert dr["queue_peak"] == "details 10/10" and dr["queue_full"]
    assert dr["ble"] == "on" and dr["ble_ext"] == 5 and dr["phone_shed"] == 4
    import store
    assert store.ble_maker_data("07FF4C0012020003") == ["004C:1202"]
    f = {(c["type"], c["value"]): c for c in s.finder()["candidates"]}
    assert f[("Wi-Fi fingerprint", "1A2B3C4D")]["caught"]           # alerted=LOW
    assert f[("Wi-Fi fingerprint", "1A2B3C4D")]["early"]            # one drive only
    assert f[("Wi-Fi fingerprint", "1A2B3C4D")]["base_hits"] == 0   # the DURING_ALERT sample is left out
    assert not f[("Bluetooth maker data", "004C:1202")]["caught"]   # alerted=QUIET is not "caught"
    assert any(c["value"] == "govt" for c in s.finder()["candidates"])
    # ranking: a lead that is far more common at police sightings beats one heard everywhere
    import math as _m
    for _c in s.finder()["candidates"]:
        assert _c["score"] <= max(0.0, _m.log2(_c["lift"])) * _m.log2(1 + _c["places"]) + 1e-6, _c
    assert any(c["type"] == "Network name" and c["value"] == "GRTC-Fleet" for c in s.finder()["candidates"])
    # newer firmware (phone_shed= in the header): joins only from joined=, so a
    # probed name followed by an auth / deauth frame (M) is not a "Network name"
    assert ("Network name", "GRTC-Radio") not in f and ("Searched-for name", "GRTC-Radio") in f
    assert store.strongest_tier({"QUIET", "LOW"}) == "LOW" and store.strongest_tier({"HIGH", "LOW", "ECHO"}) == "HIGH"
    assert store.bad_ie_trailer("#MARK drive=191 phone_shed=0 ble=on") and not store.bad_ie_trailer(MARKS.splitlines()[0])
    assert not store.bad_ie_trailer("#MARK drive=150 evicted=0")      # older firmware: fp= is fine
    assert store.wifi_names("Old", "PM", "Old", None, False) == ({"Old"}, {"Old"})   # older logs: M still counts
    assert store.wifi_names("Old", "PM", "Old", None, True) == (set(), {"Old"})
    assert store.wifi_names("Net", "M", None, "Net", True) == ({"Net"}, set())
    assert store.wifi_names("AP", "BR", None, None, True) == ({"AP"}, set())

# The firmware endpoint, over real HTTP: 404 before any build, the image to
# an older board, 204 to a current one, 403 without the token.
import base64, glob, hashlib, json, threading, urllib.error, urllib.request
# (the receiver rebuilds its quiet list on a thread of its own, which can still
# be writing there when the folder is deleted at the end)
with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as d:
    os.environ.update(AIRWATCH_DATA=d, AIRWATCH_TOKEN="t0ken")
    import receiver
    # the example values once in docker-compose.yml are never taken as a token or a password
    assert receiver.is_placeholder("change-me-to-a-long-random-string") and receiver.is_placeholder("'change-me-too'")
    assert receiver.is_placeholder("Change-Me-Please") and not receiver.is_placeholder("t0ken")
    _compose = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "docker-compose.yml")).read()
    assert "change-me" not in _compose and "${AIRWATCH_TOKEN:?" in _compose and "${AIRWATCH_UI_PASSWORD:?" in _compose
    # the file people copy: both services without root's powers except the two for files (./data may
    # belong to anyone), neither able to gain more, the receiver on a read-only system
    import re
    _svc = re.split(r"\n  (?=airwatch-[a-z]+:\n)", _compose)[1:]
    assert len(_svc) == 2 and all("no-new-privileges:true" in x and re.search(r"cap_drop:\n\s+- ALL\n", x)
                                  and re.search(r"cap_add:\n\s+- DAC_OVERRIDE\n\s+- FOWNER\n", x) for x in _svc), _svc
    assert re.search(r"\n    read_only: true\n    tmpfs:\n      - /tmp\n", _svc[0]) and "read_only" not in _svc[1].replace("# read-only", "")
    # no password and not left open: the page and its data are refused (the board's endpoints are not)
    assert receiver.UI_PASSWORD == "" and not receiver.UI_OPEN
    receiver.UI_OPEN = True                         # the rest of these tests use the open page
    receiver.STORE = Store(d, Vendors(d, log=lambda *a: None), log=lambda *a: None)
    srv = receiver.ThreadingHTTPServer(("127.0.0.1", 0), receiver.Handler)
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    base = f"http://127.0.0.1:{srv.server_port}"

    def get(path, token="t0ken"):
        req = urllib.request.Request(base + path, headers={"X-AirWatch-Token": token})
        try:
            with urllib.request.urlopen(req) as r:
                return r.status, r.read(), r.headers
        except urllib.error.HTTPError as e:
            return e.code, e.read(), e.headers

    assert get("/firmware?have=dev")[0] == 404
    image = b"\xe9" + os.urandom(5000)
    os.makedirs(os.path.join(d, "firmware"), exist_ok=True)
    with open(os.path.join(d, "firmware", "current.bin"), "wb") as f:
        f.write(image)
    with open(os.path.join(d, "firmware", "current.json"), "w") as f:
        json.dump({"build": "abc1234.beef", "md5": hashlib.md5(image).hexdigest(), "size": len(image)}, f)
    code, body, h = get("/firmware?have=dev")
    assert code == 200 and body == image and h["X-Build"] == "abc1234.beef" and h["X-MD5"] == hashlib.md5(image).hexdigest()
    assert get("/firmware?have=abc1234.beef")[0] == 204
    assert get("/firmware?have=dev", token="nope")[0] == 403
    fw = json.loads(get("/api/firmware")[1])
    assert fw["current"]["build"] == "abc1234.beef" and fw["board"]["have"] == "abc1234.beef"
    assert get("/firmware/current.bin")[1] == image
    assert get("/firmware?have=dev&bad=x1.beef")[0] == 200
    assert json.loads(get("/api/firmware")[1])["board"]["bad"] == "x1.beef"
    assert get("/firmware?have=dev&bad=x1.beef&bad_why=no_home")[0] == 200     # a build that never reached home
    assert json.loads(get("/api/firmware")[1])["board"]["bad_why"] == "no_home"
    code, body, h = get("/firmware?have=dev&bad=abc1234.beef")                 # the build on hand is the one it went back from:
    assert code == 204 and not body and h["X-Skipped"] == "abc1234.beef"       # not sent again (the board would hang up on it)

    # the three-board build's helpers: their own builds, and what each says it runs
    assert get("/firmware?board=bt&have=dev")[0] == 404          # none built yet
    assert get("/firmware?board=zz&have=dev")[0] == 404          # no such board
    bt = b"\xe9" + os.urandom(3000)
    with open(os.path.join(d, "firmware", "bt.bin"), "wb") as f:
        f.write(bt)
    with open(os.path.join(d, "firmware", "bt.json"), "w") as f:
        json.dump({"build": "bbb2222.0a0a", "md5": hashlib.md5(bt).hexdigest(), "size": len(bt)}, f)
    code, body, h = get("/firmware?board=bt&have=old1.0a0a")
    assert code == 200 and body == bt and h["X-Build"] == "bbb2222.0a0a"
    assert get("/firmware?board=bt&have=bbb2222.0a0a")[0] == 204
    assert get("/firmware?have=abc1234.beef")[0] == 204          # the main board's build is unchanged
    fw = json.loads(get("/api/firmware")[1])
    assert fw["bt"]["build"] == "bbb2222.0a0a" and fw["board_bt"]["have"] == "bbb2222.0a0a"
    assert fw["board"]["have"] == "abc1234.beef" and fw["c5"] is None
    # the Bluetooth board can be an S3 (the default when not said), C3 or C6: a build is
    # only handed to the chip it was made for, and the chip asked about is kept for the builder
    assert fw["board_bt"]["chip"] == "s3"
    assert get("/firmware?board=bt&chip=s3&have=old1.0a0a")[0] == 200
    assert get("/firmware?board=bt&chip=c6&have=old1.0a0a")[0] == 404      # the build is for the S3
    assert json.loads(get("/api/firmware")[1])["board_bt"]["chip"] == "c6"
    assert get("/firmware?board=bt&chip=c5&have=old1.0a0a")[0] == 404      # not a Bluetooth board chip
    with open(os.path.join(d, "firmware", "bt.json"), "w") as f:
        json.dump({"build": "ccc3333.0a0a", "md5": hashlib.md5(bt).hexdigest(), "size": len(bt), "chip": "c6"}, f)
    assert get("/firmware?board=bt&chip=c6&have=old1.0a0a")[0] == 200
    assert get("/firmware?board=bt&have=old1.0a0a")[0] == 404              # an old main board: S3
    # A download that takes longer than the receiver's timeout in all, from a board that reads
    # steadily, arrives whole: the timeout is the wait for one piece, not for the image (a 1 s
    # timeout here for the 30 s; the board's small buffer and segments, or the loopback takes
    # the whole image at once). The page's download too. A board that stops reading is still
    # dropped, and that is in the log.
    import socket as _so, time as _ti
    _big = os.urandom(1_200_000)
    with open(os.path.join(d, "firmware", "c5.bin"), "wb") as f:
        f.write(_big)
    with open(os.path.join(d, "firmware", "c5.json"), "w") as f:
        json.dump({"build": "slow1.0c0c", "md5": hashlib.md5(_big).hexdigest(), "size": len(_big)}, f)
    _said, _log_was = [], receiver.log
    receiver.log = _said.append

    class _Impatient(receiver.Handler):
        timeout = 1
    _srv1 = receiver.ThreadingHTTPServer(("127.0.0.1", 0), _Impatient)
    threading.Thread(target=_srv1.serve_forever, daemon=True).start()

    def _slow_get(path, rate):
        c = _so.socket()
        c.setsockopt(_so.SOL_SOCKET, _so.SO_RCVBUF, 5744)
        c.setsockopt(_so.IPPROTO_TCP, _so.TCP_MAXSEG, 1460)
        c.connect(_srv1.server_address)
        c.settimeout(20)
        c.sendall(f"GET {path} HTTP/1.1\r\nHost: x\r\nX-AirWatch-Token: t0ken\r\n\r\n".encode())
        t0, got = _ti.time(), b""
        if not rate:                            # reads nothing for 3 s, then whatever is left
            _ti.sleep(3)
        while len(got) < len(_big) + 2000:
            piece = c.recv(2048)
            if not piece:
                break
            got += piece
            if rate and b"\r\n\r\n" in got and len(got.split(b"\r\n\r\n", 1)[1]) >= len(_big):
                break
            if rate:                            # the clock is read once: a second reading could make the wait negative
                ahead = len(got) / rate - (_ti.time() - t0)
                if ahead > 0:
                    _ti.sleep(ahead)
        c.close()
        return got.split(b"\r\n\r\n", 1)[1], _ti.time() - t0
    _body, _took = _slow_get("/firmware?board=c5&have=old1.0c0c", 400_000)
    assert _body == _big and _took > 2.5, (len(_body), _took)
    with open(os.path.join(d, "firmware", "current.bin"), "wb") as f:      # the page's download: the main board's image
        f.write(_big)
    with open(os.path.join(d, "firmware", "current.json"), "w") as f:
        json.dump({"build": "slow1.beef", "md5": hashlib.md5(_big).hexdigest(), "size": len(_big)}, f)
    _body, _took = _slow_get("/firmware/current.bin", 400_000)
    assert _body == _big and _took > 2.5, (len(_body), _took)
    assert not any("cut off" in l for l in _said), _said
    _body, _took = _slow_get("/firmware?board=c5&have=old1.0c0c", 0)
    assert len(_body) < len(_big), len(_body)
    _cut = [l for l in _said if "cut off" in l]
    assert len(_cut) == 1 and "update: sending slow1.0c0c for the c5 board to 127.0.0.1 was cut off after" in _cut[0] \
        and f"of {len(_big)} bytes (no progress for 1 s)" in _cut[0], _said
    receiver.log = _log_was
    _srv1.shutdown()
    with open(os.path.join(d, "firmware", "current.bin"), "wb") as f:      # as it was, for what follows
        f.write(image)
    with open(os.path.join(d, "firmware", "current.json"), "w") as f:
        json.dump({"build": "abc1234.beef", "md5": hashlib.md5(image).hexdigest(), "size": len(image)}, f)
    for _n in ("c5.bin", "c5.json", "board_c5.json"):
        if os.path.exists(os.path.join(d, "firmware", _n)):
            os.remove(os.path.join(d, "firmware", _n))
    import builder.builder as _bld
    _bld.OUT = os.path.join(d, "firmware")
    with open(os.path.join(d, "firmware", "board_bt.json"), "w") as f:
        json.dump({"have": "x", "chip": "c3"}, f)
    t = _bld.resolve(_bld.TARGETS[1])
    assert (t["chip"], t["fqbn"], t["slot"]) == ("c3", "esp32:esp32:XIAO_ESP32C3", 0x140000)
    assert _bld.resolve(_bld.TARGETS[0])["fqbn"].startswith("esp32:esp32:XIAO_ESP32S3")
    os.environ["AIRWATCH_BT_CHIP"] = "c6"
    assert _bld.bt_chip() == "c6"
    del os.environ["AIRWATCH_BT_CHIP"]

    # Two cars whose Bluetooth boards are different chips: each chip's build has its own
    # files, so one car's check no longer makes the other's build disappear (there was one
    # bt.bin, rebuilt for whichever chip had asked last).
    assert [receiver.bt_target(c) for c in ("s3", "c3", "c6")] == ["bt", "bt-c3", "bt-c6"]
    for _chip in _bld.BT_CHIPS:                    # the builder writes where the receiver reads
        os.environ["AIRWATCH_BT_CHIP"] = _chip
        t = _bld.resolve(_bld.TARGETS[1])
        assert (t["out"], t["status"], t["chip"]) == (receiver.bt_target(_chip), "bt", _chip), t
    del os.environ["AIRWATCH_BT_CHIP"]
    assert "status" not in _bld.resolve(_bld.TARGETS[2]) and _bld.resolve(_bld.TARGETS[2])["out"] == "c5"
    bt_s3, bt_c6 = b"\xe9" + os.urandom(2000), b"\xe9" + os.urandom(2100)
    for _name, _img, _build, _chip in (("bt", bt_s3, "eee5555.0a0a", "s3"), ("bt-c6", bt_c6, "ddd4444.0b0b", "c6")):
        with open(os.path.join(d, "firmware", _name + ".bin"), "wb") as f:
            f.write(_img)
        with open(os.path.join(d, "firmware", _name + ".json"), "w") as f:
            json.dump({"build": _build, "md5": hashlib.md5(_img).hexdigest(), "size": len(_img), "chip": _chip}, f)
    for _ in range(2):                             # one car, then the other, and again: each gets its own
        code, body, h = get("/firmware?board=bt&chip=c6&have=old1.0a0a")
        assert code == 200 and body == bt_c6 and h["X-Build"] == "ddd4444.0b0b"
        assert json.loads(get("/api/firmware")[1])["bt"]["build"] == "ddd4444.0b0b"     # the page: the chip that asked last
        code, body, h = get("/firmware?board=bt&chip=s3&have=old1.0a0a")
        assert code == 200 and body == bt_s3 and h["X-Build"] == "eee5555.0a0a"
        assert json.loads(get("/api/firmware")[1])["bt"]["build"] == "eee5555.0a0a"
    assert get("/firmware?board=bt&chip=c6&have=ddd4444.0b0b")[0] == 204
    assert get("/firmware?board=bt&chip=s3&have=eee5555.0a0a")[0] == 204
    assert get("/firmware?board=bt&chip=c3&have=old1.0a0a")[0] == 404      # none built for the C3 yet
    assert get("/firmware?board=bt&have=old1.0a0a")[1] == bt_s3            # an old main board: the S3's

    # A chip's build that is kept while another chip is the one reported must not go
    # stale: only the reported chip was built at each check, so a C3 build stayed at the
    # commit it was made from, and a C3 board fitted again later (flashed with today's
    # source) was handed that old build as the newest. The builder's own check, with git
    # and the compiler replaced by stand-ins, in a folder of its own.
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as _w:
        _keep = {k: getattr(_bld, k) for k in ("OUT", "SRC", "BUILD", "SECRETS", "CARS", "run", "update_source", "log")}
        _commit, _broken, _compiled = ["aaaaaaa"], set(), []
        def _run(*cmd, cwd=None, timeout=0, **_more):
            if cmd[:2] == ("git", "log"):
                return _commit[0] if "--format=%h" in cmd else "a change"
            if cmd[:2] == ("arduino-cli", "compile"):
                fqbn, out_dir = cmd[cmd.index("--fqbn") + 1], cmd[cmd.index("--output-dir") + 1]
                _compiled.append(fqbn)
                if fqbn in _broken:
                    raise RuntimeError("arduino-cli compile failed:\nerror: out of memory")
                os.makedirs(out_dir, exist_ok=True)
                with open(os.path.join(out_dir, os.path.basename(cmd[-1]) + ".ino.bin"), "wb") as f:
                    f.write(b"\xe9" + f"{_commit[0]} {fqbn}".encode() * 20)
            return ""
        _bld.OUT, _bld.SRC, _bld.BUILD = (os.path.join(_w, n) for n in ("firmware", "src", "build"))
        _bld.SECRETS, _bld.CARS = os.path.join(_w, "secrets.h"), os.path.join(_w, "cars")
        _bld.run, _bld.update_source, _bld.log = _run, (lambda: None), (lambda m: None)
        with open(_bld.SECRETS, "w") as f:
            f.write('#define UPLOAD_URL "http://192.0.2.10:8077/upload"\n')
        for _s in ("airwatch_v2", "airwatch_bt"):
            os.makedirs(os.path.join(_bld.SRC, _s))
        os.makedirs(_bld.OUT)
        def _reported(chip):
            with open(os.path.join(_bld.OUT, "board_bt.json"), "w") as f:
                json.dump({"have": "x", "chip": chip}, f)
        def _offer(name):                           # the build on offer under that name, its commit only
            b = _bld.current_build(name)
            return b and b.split(".")[0]
        def _status():
            with open(os.path.join(_bld.OUT, "status_bt.json")) as f:
                st = json.load(f)
            return st["result"], st["chip"]
        _C3, _S3 = _bld.BT_CHIPS["c3"][0], _bld.BT_CHIPS["s3"][0]
        try:
            _reported("c3")                         # a C3 Bluetooth board is in use
            assert _bld.check_once() is False
            assert (_offer("bt"), _offer("bt-c3"), _offer("bt-c6")) == (None, "aaaaaaa", None)
            _reported("s3")                         # it is swapped for an S3: the C3's build stays
            assert _bld.check_once() is False
            assert (_offer("bt"), _offer("bt-c3"), _offer("bt-c6")) == ("aaaaaaa", "aaaaaaa", None)
            _commit[0] = "bbbbbbb"                  # a firmware commit: both builds on offer follow it,
            del _compiled[:]
            assert _bld.check_once() is False
            assert (_offer("bt"), _offer("bt-c3"), _offer("bt-c6")) == ("bbbbbbb", "bbbbbbb", None), \
                "the C3's build stayed at the earlier commit"
            assert _compiled.index(_C3) < _compiled.index(_S3)      # the reported chip last:
            assert _status() == ("built", "s3")                     # the page shows the board that is fitted
            assert _bld.BT_CHIPS["c6"][0] not in _compiled          # a chip never used is not built
            del _compiled[:]                        # nothing new: nothing compiled, the status still the S3's
            assert _bld.check_once() is False and not _compiled and _status() == ("up to date", "s3")
            _commit[0] = "ccccccc"                  # the next commit does not build for the C3:
            _broken.add(_C3)
            assert _bld.check_once() is True        # that counts as a failed build (tried again),
            assert _offer("bt") == "ccccccc" and _status() == ("built", "s3")
            assert not os.path.exists(os.path.join(_bld.OUT, "bt-c3.bin"))      # and the old C3 build is not left
            assert not os.path.exists(os.path.join(_bld.OUT, "bt-c3.json"))     # to be handed out as the newest
            del _compiled[:]                        # with no C3 build on offer it is not tried again
            assert _bld.check_once() is False and not _compiled     # until a C3 board reports
            _broken.clear()
            _reported("c3")                         # which gets today's build, and the S3's stays current
            assert _bld.check_once() is False
            assert (_offer("bt"), _offer("bt-c3")) == ("ccccccc", "ccccccc") and _status() == ("built", "c3")
            _commit[0] = "ddddddd"                  # the chip that IS reported failing keeps its previous
            _broken.add(_C3)                        # build, as before: the board has nothing better
            assert _bld.check_once() is True
            assert (_offer("bt"), _offer("bt-c3")) == ("ddddddd", "ccccccc") and _status() == ("failed", "c3")
            os.environ["AIRWATCH_BT_CHIP"] = "s3"   # the chip set by hand counts as the reported one
            _commit[0] = "eeeeeee"
            assert _bld.check_once() is True and _status() == ("built", "s3")
            assert _offer("bt") == "eeeeeee" and not os.path.exists(os.path.join(_bld.OUT, "bt-c3.bin"))
        finally:
            os.environ.pop("AIRWATCH_BT_CHIP", None)
            for k, v in _keep.items():
                setattr(_bld, k, v)

    # Updates are signed, HMAC-SHA256 over a line saying what the image is for and then
    # the image: X-Sig with the token, and with AIRWATCH_UPDATE_KEY set also X-Sig-Key with
    # that key (a board built with UPDATE_KEY takes nothing without it; one built without
    # still checks X-Sig, so the build that brings the key in installs).
    import hmac as _hm
    def _sig(key, what, img):
        return _hm.new(key, what + img, hashlib.sha256).hexdigest()
    assert receiver.UPDATE_KEY == ""
    _n = "0123456789abcdef"
    _main = b"AirWatch update|main|s3||" + _n.encode() + b"|abc1234.beef\n"
    assert receiver.firmware_sig_what("", "s3", "", _n, "abc1234.beef") == _main
    code, body, h = get("/firmware?have=dev&car=&n=" + _n)
    assert code == 200 and h["X-Sig"] == _sig(b"t0ken", _main, image) and len(h["X-Sig"]) == 64
    assert h["X-Sig-Key"] is None                                          # no key set: only the token's
    _c6 = b"AirWatch update|bt|c6||" + _n.encode() + b"|ddd4444.0b0b\n"
    assert get("/firmware?board=bt&chip=c6&have=x&n=" + _n)[2]["X-Sig"] == _sig(b"t0ken", _c6, bt_c6)
    assert get("/firmware?have=abc1234.beef&n=" + _n)[2]["X-Sig"] is None  # nothing sent, nothing signed
    # RFC 4231, test case 2: plain HMAC-SHA256, as the board's mbedtls works it out
    assert receiver.firmware_sig(b"what do ya want for nothing?", "Jefe") == \
        "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843"
    # line and image: tools/guard_test.cpp gets the same digits from the board's own code
    assert receiver.firmware_sig_what("", "s3", "truck-2", _n, "abc1234.beef") == \
        b"AirWatch update|main|s3|truck-2|0123456789abcdef|abc1234.beef\n"
    assert receiver.firmware_sig(b"what do ya want for nothing?", "Jefe",
                                 receiver.firmware_sig_what("", "s3", "truck-2", _n, "abc1234.beef")) == \
        "d207a9f2c94ff9163c574032835c0501d5b7380de9e42e5f4da4188c08ed91fa"
    receiver.UPDATE_KEY = "Jefe"
    h = get("/firmware?have=dev&n=" + _n)[2]
    assert h["X-Sig-Key"] == _sig(b"Jefe", _main, image)
    assert h["X-Sig"] == _sig(b"t0ken", _main, image)                      # both: see above
    _s3 = b"AirWatch update|bt|s3||" + _n.encode() + b"|eee5555.0a0a\n"
    h = get("/firmware?board=bt&chip=s3&have=x&n=" + _n)[2]                # the helpers' builds too
    assert h["X-Sig-Key"] == _sig(b"Jefe", _s3, bt_s3)
    # The signature was over the image alone: the Bluetooth board's build for the S3,
    # recorded once, passed the main board's check (the same chip) in answer to any later
    # request, as did an older build or another car's. It is now for one board, chip, car
    # and request: what the main board works out for its own request fits none of these.
    assert h["X-Sig-Key"] != _sig(b"Jefe", b"", bt_s3)                     # not the image alone
    assert h["X-Sig-Key"] != _sig(b"Jefe", b"AirWatch update|main|s3||" + _n.encode() + b"|eee5555.0a0a\n", bt_s3)
    assert get("/firmware?board=bt&have=x&n=" + _n)[2]["X-Sig-Key"] == h["X-Sig-Key"]   # no chip named: the S3's
    _later = get("/firmware?have=dev&n=fedcba9876543210")[2]["X-Sig-Key"]   # the same build, asked for again
    assert _later == _sig(b"Jefe", _main.replace(_n.encode(), b"fedcba9876543210"), image)
    assert _later != _sig(b"Jefe", _main, image)                           # the first answer does not fit it
    # another car's build is signed for that car (the board signs its own CAR_NAME, filed as car_key does)
    for _ext in (".bin", ".json"):
        with open(os.path.join(d, "firmware", "current" + _ext), "rb") as f, \
             open(os.path.join(d, "firmware", "current-sigcar" + _ext), "wb") as g:
            g.write(f.read())
    _car = get("/firmware?have=dev&car=SigCar&n=" + _n)
    assert _car[0] == 200 and _car[1] == image
    assert _car[2]["X-Sig-Key"] == _sig(b"Jefe", _main.replace(b"|s3||", b"|s3|sigcar|"), image) != _sig(b"Jefe", _main, image)
    for _ext in (".bin", ".json"):
        os.remove(os.path.join(d, "firmware", "current-sigcar" + _ext))
    os.remove(os.path.join(d, "firmware", "board-sigcar.json"))
    # a request without the number (or with one that is not hex): signed with none, which no board's line has
    for _bad in ("", "&n=", "&n=xyz", "&n=0123456789ABCDEF", "&n=" + "0" * 33, "&n=0123%0a4567"):
        assert get("/firmware?have=dev" + _bad)[2]["X-Sig-Key"] == _sig(b"Jefe", _main.replace(_n.encode(), b""), image), _bad
    receiver.UPDATE_KEY = ""
    # a key that is not ASCII: as UTF-8, as the board's compiler stores it
    assert receiver.firmware_sig(b"x", "cl\u00e9") == _hm.new("cl\u00e9".encode("utf-8"), b"x", hashlib.sha256).hexdigest()
    assert receiver.firmware_sig(b"x", "") == ""                           # no key: no header
    print("firmware: a build per Bluetooth chip side by side; updates are signed for one board, car and request")

    # quiet list: add, re-add (replaces), remove; refused without the page's header
    def post(body, header=True):
        req = urllib.request.Request(base + "/api/quiet", data=json.dumps(body).encode(), method="POST",
                                     headers={"X-AirWatch": "1"} if header else {})
        try:
            with urllib.request.urlopen(req) as r:
                return r.status, json.loads(r.read())
        except urllib.error.HTTPError as e:
            return e.code, None
    assert post({"add": {"mac": "00:30:44:aa:bb:cc", "lat": 40.5, "lon": -75.5, "note": "shop\n#x"}}, header=False)[0] == 403
    code, q = post({"add": {"mac": "00:30:44:aa:bb:cc", "lat": 40.5, "lon": -75.5, "note": "shop\n#x"}})
    assert code == 200 and q == [{"mac": "00:30:44:AA:BB:CC", "lat": 40.5, "lon": -75.5, "note": "shop  x"}]
    code, q = post({"add": {"mac": "00:30:44:AA:BB:CC", "lat": 40.6, "lon": -75.6}})
    assert len(q) == 1 and q[0]["lat"] == 40.6
    assert post({"add": {"mac": "nope", "lat": 1, "lon": 2}})[0] == 400
    post({"add": {"mac": "D4:13:F8:00:00:01", "lat": 40.1, "lon": -75.1}})
    code, q = post({"remove": "00:30:44:aa:bb:cc"})
    assert [e["mac"] for e in q] == ["D4:13:F8:00:00:01"]
    assert json.loads(get("/api/quiet")[1]) == q
    # the board's copy of the list (token, not the page)
    assert get("/quiet")[1] == b"D4:13:F8:00:00:01@40.10000,-75.10000;\n"
    assert get("/quiet", token="nope")[0] == 403
    # the board's drive number: the highest uploaded drive, and when its newest file came
    _day = os.path.join(d, "2026-12-01")
    os.makedirs(_day, exist_ok=True)
    for _n, _t in (("103000_drive239_marks.log", 1000), ("103001_drive240_alerts.log", 2000),
                   ("103002_drive240_marks.log", 3000), ("103003_drive99_marks_1.log", 4000)):
        open(os.path.join(_day, _n), "w").close()
        os.utime(os.path.join(_day, _n), (_t, _t))
    open(os.path.join(d, "all-marks.log"), "a").close()        # the running copies carry no drive
    assert get("/drive")[:2] == (200, b"last=240 at=3000\n"), get("/drive")
    assert get("/drive", token="nope")[0] == 403
    # journal / marks filters (the MCP server's): what matches, and nothing else
    assert json.loads(get("/api/journal?drive=999999")[1])["alerts"] == []
    assert json.loads(get("/api/marks?drive=999999")[1]) == []
    assert get("/api/journal?drive=x")[0] == 200            # a bad number is no filter

    # compressed upload: the reply confirms the original size and CRC
    import zlib as _z
    assert get("/healthz")[1] == b"ok zlib zblocks seen"
    raw = SAMPLES.encode() * 20
    req = urllib.request.Request(base + "/upload?kind=samples&drive=8", data=_z.compress(raw), method="POST",
                                 headers={"X-AirWatch-Token": "t0ken", "X-AirWatch-Encoding": "zlib"})
    assert urllib.request.urlopen(req).read().decode() == f"OK {len(raw)} {_z.crc32(raw) & 0xFFFFFFFF:08x}"
    req = urllib.request.Request(base + "/upload?kind=samples&drive=8", data=b"not zlib", method="POST",
                                 headers={"X-AirWatch-Token": "t0ken", "X-AirWatch-Encoding": "zlib"})
    try:
        urllib.request.urlopen(req)
        raise AssertionError("a bad compressed upload was accepted")
    except urllib.error.HTTPError as e:
        assert e.code == 400

    # logs the board keeps compressed (airwatch_zlog.h): frame "AZ" 1 0 + length + one zlib stream each.
    # The reply confirms the bytes as sent; they are saved unpacked. A damaged block is skipped
    # and the raw upload is kept beside the text.
    def _blk(t):
        z = _z.compress(t)
        return b"AZ\x01\x00" + len(z).to_bytes(4, "little") + z
    _b1, _b2, _b3 = SAMPLES.encode(), SAMPLES.encode().replace(b"drive=", b"drive="), b"#SAMPLE drive=8 n=9 type=NO_ALERT uptime=999s heard=0 alerting=NONE\n"
    _zs = _blk(_b1) + _blk(_b2) + _blk(_b3)
    def _zpost(data):
        req = urllib.request.Request(base + "/upload?kind=samples&drive=8", data=data, method="POST",
                                     headers={"X-AirWatch-Token": "t0ken", "X-AirWatch-Encoding": "zblocks"})
        return urllib.request.urlopen(req).read().decode()
    assert _zpost(_zs) == f"OK {len(_zs)} {_z.crc32(_zs) & 0xFFFFFFFF:08x}"
    _saved = sorted(glob.glob(os.path.join(d, "*", "*_drive8_samples*.log")), key=os.path.getmtime)[-1]
    assert open(_saved, "rb").read() == _b1 + _b2 + _b3 and not os.path.exists(_saved + ".z")
    _bad = bytearray(_zs)
    _bad[len(_blk(_b1)) + 8 + 5] ^= 0x5A                                  # inside the second block
    assert _zpost(bytes(_bad)) == f"OK {len(_bad)} {_z.crc32(bytes(_bad)) & 0xFFFFFFFF:08x}"
    _saved = sorted(glob.glob(os.path.join(d, "*", "*_drive8_samples*.log")), key=os.path.getmtime)[-1]
    assert open(_saved, "rb").read() == _b1 + _b3                          # the others come back whole
    assert open(_saved + ".z", "rb").read() == bytes(_bad)                 # nothing is lost
    # ... and the kept copy can be fetched: the files page links it, always as a download
    _zrel = "/" + os.path.relpath(_saved + ".z", d).replace(os.sep, "/")
    assert f'href="{_zrel}"'.encode() in get("/files")[1]
    for _q in ("", "?dl=1"):
        _code, _got, _h = get(_zrel + _q)
        assert _code == 200 and _got == bytes(_bad), (_q, _code)
        assert _h["Content-Type"] == "application/octet-stream" and _h["Content-Disposition"].startswith("attachment"), dict(_h)
    _text, _info = receiver.zlog_unpack(_zs[:-3], 10**7)                               # cut off: the whole blocks, and it says so
    assert _text == _b1 + _b2 and _info["partial"] and _info["blocks"] == 2
    _text, _info = receiver.zlog_unpack(_blk(_b1) + b"#NOTE plain text", 10**7)        # not a frame: stops there
    assert _text == _b1 and _info["lost"]
    _fut = bytearray(_blk(_b2)); _fut[3] = 1                                          # a format this receiver doesn't know
    _text, _info = receiver.zlog_unpack(_blk(_b1) + bytes(_fut), 10**7)
    assert _text == _b1 and _info["lost"]

    # arrival timing report, shown on the Overview
    req = urllib.request.Request(base + "/upload?kind=arrival&drive=9", data=b"drive=9 heard_to_join_start=3100 join=2400 fast=1 rssi=-61 ch=6 upload=8200 bytes=812000 area=near home_m=112 loop_stack=13060 last_update=21000 last_update_bytes=1540000\n",
                                 method="POST", headers={"X-AirWatch-Token": "t0ken"})
    assert urllib.request.urlopen(req).read().startswith(b"OK ")
    a0 = json.loads(get("/api/arrivals")[1])[0]
    assert a0["join_ms"] == 2400 and a0["fast"] and a0["upload_ms"] == 8200 and a0["update_ms"] == 21000
    assert a0["area"] == "near" and a0["home_m"] == 112 and a0["loop_stack"] == 13060

    # crash log upload, shown on the Overview
    req = urllib.request.Request(base + "/upload?kind=resets&drive=9", data=b"drive=9 time=2026-11-29T10:00:00Z POWER DIPPED (brownout)\n",
                                 method="POST", headers={"X-AirWatch-Token": "t0ken"})
    assert urllib.request.urlopen(req).read().startswith(b"OK ")
    assert "POWER DIPPED" in json.loads(get("/api/resets")[1])[0]["line"]

    # home Wi-Fi log upload, shown on the Overview and added to the export
    req = urllib.request.Request(base + "/upload?kind=homelog&drive=9", data=b'drive=9 up=40s time=2026-11-29T10:00:00Z mph=0 home_m=110 wifi=-70 heard=1s_ago "home Wi-Fi in view, not joining: 75-150 m from the home spot, not stopped yet"\n',
                                 method="POST", headers={"X-AirWatch-Token": "t0ken"})
    assert urllib.request.urlopen(req).read().startswith(b"OK ")
    h0 = json.loads(get("/api/homelog")[1])[0]["line"]
    assert "not joining" in h0 and "5:00 AM EST" in h0         # 10:00Z shown in Eastern
    assert "home Wi-Fi log" in receiver.STORE.export([8]) and "POWER DIPPED" in receiver.STORE.export([8])

    # correcting a mark from the review page (kept as its own file, so a rebuild keeps it)
    day = os.path.join(d, "2026-11-26")
    os.makedirs(day, exist_ok=True)
    with open(os.path.join(day, "1_drive7_marks.log"), "w") as f:
        f.write(MARKS)
    receiver.STORE.ingest_all()
    mid = receiver.STORE.marks()[0]["id"]
    def note(body):
        req = urllib.request.Request(base + "/api/note", data=json.dumps(body).encode(), method="POST",
                                     headers={"X-AirWatch": "1"})
        try:
            return urllib.request.urlopen(req).status
        except urllib.error.HTTPError as e:
            return e.code
    assert receiver.STORE.mark(mid)["saw_effective"] == "POLICE"
    assert note({"drive": 7, "mark": 1, "saw": "NOTHING"}) == 200
    assert receiver.STORE.mark(mid)["saw_effective"] == "NOTHING"
    assert note({"drive": 7, "mark": 1, "saw": "POLICE", "text": 'it was "there"'}) == 200
    m = receiver.STORE.mark(mid)
    assert m["saw_effective"] == "POLICE" and any(n["text"] == "it was  there" for n in m["notes"])
    assert note({"drive": 7, "mark": 1, "saw": "MAYBE"}) == 400
    # unsure: kept, shown, counted as neither police nor nothing
    assert note({"drive": 7, "mark": 1, "saw": "UNSURE"}) == 200
    m = receiver.STORE.mark(mid)
    assert m["saw_effective"] == "UNSURE" and m["kind"] == "unsure"
    assert receiver.STORE.police()["sightings"] == [] and receiver.STORE.finder()["police_snapshots"] == 0
    assert all(r["confirmed"] == 0 and r["false"] == 0 for r in receiver.STORE.scorecard())
    assert note({"drive": 7, "mark": 1, "saw": "POLICE"}) == 200
    # a rebuilt database keeps the corrections
    os.environ["AIRWATCH_DB"] = os.path.join(d, "rebuilt", "airwatch.db")
    rebuilt = Store(d, Vendors(d, log=lambda *a: None), log=lambda *a: None)
    rebuilt.ingest_all()
    del os.environ["AIRWATCH_DB"]
    r = rebuilt.mark(rebuilt.marks()[0]["id"])
    assert r["saw_effective"] == "POLICE" and any(n["text"] == "it was  there" for n in r["notes"])

    # a request body of negative or huge length is refused (-1 used to read until the client hung up)
    import http.client
    for length, want in (("-1", 400), ("999999", 413)):
        hc = http.client.HTTPConnection("127.0.0.1", srv.server_port, timeout=5)
        hc.putrequest("POST", "/api/note")
        hc.putheader("X-AirWatch", "1"); hc.putheader("Content-Length", length); hc.endheaders()
        assert hc.getresponse().status == want, length
        hc.close()
    # A request the page's own script never sends still gets an answer: a body that is
    # not a JSON object, a field of the wrong kind, a number the index cannot hold and
    # a NUL in a file name each closed the connection without a status line.
    import sys as _sys
    def _raw(method, path, body=None):
        hc = http.client.HTTPConnection("127.0.0.1", srv.server_port, timeout=10)
        try:
            hc.request(method, path, body=body, headers={"X-AirWatch": "1"} if method == "POST" else {})
            return hc.getresponse().status
        finally:
            hc.close()
    _big, _huge = "9" * 23, "9" * 5000              # past an SQLite integer; past what int() reads
    _before = (receiver.quiet_read(), receiver.cars_read(), len(receiver.STORE.marks()), sorted(os.listdir(os.path.join(d, "notes"))))
    for _path in ("/api/quiet", "/api/note", "/api/cars", "/api/drive/delete", "/api/mark/delete"):
        for _body in ("5", "null", '"forget"', "[]", "[1,2]", "true", "1.5", "[" * 30000, _huge, b"\xff\xfe", "{"):
            assert _raw("POST", _path, _body) == 400, (_path, _body[:20])
    for _path, _bodies in (
            ("/api/note", ('{"drive":1e400,"mark":1,"saw":"POLICE"}', '{"drive":7,"mark":1e400,"saw":"POLICE"}',
                           '{"drive":%s,"mark":1,"saw":"POLICE"}' % _big, '{"drive":7,"mark":%s,"saw":"POLICE"}' % _big,
                           '{"drive":[7],"mark":1,"saw":"POLICE"}', '{"drive":7.5,"mark":1,"saw":"POLICE"}',
                           '{"drive":-7,"mark":1,"saw":"POLICE"}', '{"drive":true,"mark":1,"saw":"POLICE"}',
                           '{"drive":7,"mark":1,"saw":["POLICE"]}', '{"drive":7,"mark":1,"text":{"a":1}}',
                           # half a character pair: text no file can hold (it left an empty notes file)
                           '{"drive":7,"mark":1,"text":"\\ud800"}', '{"drive":7,"mark":1,"saw":"\\udfff"}')),
            ("/api/cars", ('{"key":5,"name":"x"}', '{"key":["a"]}', '{"key":{"a":1}}', '{"key":true}',
                           '{"key":"","name":5}', '{"key":"","owner":["x"]}', '{"key":"","name":"\\ud800"}',
                           '{"key":"\\ud800"}', '{"key":"","owner":"a\\udc00b"}')),
            ("/api/drive/delete", ('{"drive":1e400,"confirm":1}', '{"drive":7,"confirm":1e400}',
                                   '{"drive":%s,"confirm":%s}' % (_big, _big), '{"drive":7.9,"confirm":7.2}',
                                   '{"drive":[7],"confirm":[7]}', '{"drive":"7x","confirm":"7x"}')),
            ("/api/mark/delete", ('{"drive":%s,"mark":1}' % _big, '{"drive":7,"mark":%s}' % _big, '{"drive":1e400,"mark":1}',
                                  '{"drive":7,"mark":1,"uptime":1e400}', '{"drive":7,"mark":1,"uptime":%s}' % _big,
                                  '{"drive":7,"mark":1,"uptime":[480]}', '{"drive":7,"mark":1,"uptime":"x"}')),
            ("/api/quiet", ('{"add":5}', '{"add":[1]}', '{"add":{"mac":"00:0B:A5:00:00:01","lat":1e400,"lon":2}}',
                            '{"add":{"mac":"00:0B:A5:00:00:01","lat":[1],"lon":2}}',
                            '{"add":{"mac":"00:0B:A5:00:00:01","lat":40.5,"lon":-75.5,"note":{"a":1}}}',
                            '{"add":{"mac":"00:0B:A5:00:00:01","lat":1.5,"lon":2.5,"note":"\\ud800"}}',
                            '{"add":{"mac":"\\ud800","lat":1.5,"lon":2.5}}',
                            '{"forget":5}', '{"keep":{"a":1}}', '{"unkeep":null}', '{"remove":["x"]}', '{"remove":null}'))):
        for _body in _bodies:
            assert _raw("POST", _path, _body) == 400, (_path, _body[:60])
    # ... and none of them changed anything
    assert _before == (receiver.quiet_read(), receiver.cars_read(), len(receiver.STORE.marks()),
                       sorted(os.listdir(os.path.join(d, "notes"))))
    assert not os.path.exists(receiver.QUIET + ".tmp")             # nor left half a file behind
    # an address that cannot be taken apart is a bad request, with or without the password
    import socket as _socket
    def _line(first):                               # http.client will not send such an address
        with _socket.create_connection(("127.0.0.1", srv.server_port), timeout=10) as _s:
            _s.sendall(first.encode() + b"\r\nX-AirWatch: 1\r\nContent-Length: 0\r\n\r\n")
            return _s.makefile("rb").readline().split()[1:2]
    for _method in ("GET", "POST"):
        for _path in ("http://[x/", "http://[::1/api/summary"):
            assert _line(f"{_method} {_path} HTTP/1.1") == [b"400"], (_method, _path)
    for _path in ("/api/track?drive=", "/api/mark?id=", "/api/journal?drive=", "/api/seen?drive=", "/api/drops?drive=",
                  "/api/homelog?drive=", "/api/marks?drive=", "/api/marks?mark=", "/api/seen?drive=7&limit="):
        for _v in (_big, "-" + _big, _huge, "-5"):
            assert _raw("GET", _path + _v) == 400, (_path, _v[:25])
        # not a number: no filter, or 400 where the request is nothing without it
        _want = 400 if _path in ("/api/track?drive=", "/api/mark?id=", "/api/seen?drive=") else 200
        for _v in ("7x", "1.5", "%00"):
            assert _raw("GET", _path + _v) == _want, (_path, _v)
    assert _raw("GET", "/export?drives=" + _big) == 400            # was cut into drives 9999999999 and 999
    for _path in ("/x%00.log", "/%00", "/firmware/current-%00.bin", "/notes/%00/x.log"):
        assert _raw("GET", _path) == 404, _path
    # what they do answer is unchanged: no number is no filter, a number given as text is a number
    assert _raw("GET", "/api/marks?drive=") == 200 and len(json.loads(get("/api/marks?drive=7&mark=1")[1])) == 1
    assert json.loads(get("/api/marks?drive=8")[1]) == [] and _raw("GET", "/api/track?drive=") == 200
    assert _raw("GET", "/api/mark?id=%d" % mid) == 200 and _raw("GET", "/api/mark?id=999999999999999999") == 404
    assert receiver.body_int("7") == receiver.body_int(7.0) == receiver.body_int(" 7 ") == 7
    assert note({"drive": "7", "mark": 1.0, "saw": "POLICE"}) == 200 and receiver.STORE.mark(mid)["saw_effective"] == "POLICE"
    assert _raw("POST", "/api/mark/delete", '{"drive":999999999999999999,"mark":1,"uptime":999999999999999999}') == 404
    # Something nobody foresaw is a 500 with the error in the log, not a closed connection
    _summary, _err = receiver.STORE.summary, srv.handle_error
    _failed = []
    receiver.STORE.summary = lambda: 1 // 0
    srv.handle_error = lambda *a: _failed.append(_sys.exc_info()[0])
    try:
        assert _raw("GET", "/api/summary") == 500
    finally:
        receiver.STORE.summary = _summary
    for _ in range(50):                             # the handler thread reports after the reply is out
        if _failed:
            break
        _ti.sleep(0.02)
    srv.handle_error = _err
    assert _failed == [ZeroDivisionError] and _raw("GET", "/api/summary") == 200
    # A file error (a full disk, a folder that cannot be written) is one of those: the
    # client is still there. Only when the connection itself failed is nobody answered.
    def _fails(e):
        def f():
            raise e
        return f
    _failed = []
    srv.handle_error = lambda *a: _failed.append(_sys.exc_info()[0])
    try:
        for _e in (OSError(28, "No space left on device"), PermissionError(13, "Permission denied"),
                   FileExistsError(17, "File exists")):
            receiver.STORE.summary = _fails(_e)
            assert _raw("GET", "/api/summary") == 500, _e
        for _e in (ConnectionResetError(104, "Connection reset by peer"), BrokenPipeError(32, "Broken pipe"),
                   TimeoutError("timed out")):
            receiver.STORE.summary = _fails(_e)
            try:
                _raw("GET", "/api/summary")
                raise AssertionError(f"answered after {_e!r}")
            except (http.client.HTTPException, ConnectionError):
                pass
    finally:
        receiver.STORE.summary = _summary
    for _ in range(50):
        if len(_failed) >= 5:
            break
        _ti.sleep(0.02)
    srv.handle_error = _err
    # (each is reported by its own thread after its reply is out: in any order)
    assert {OSError, PermissionError, FileExistsError} <= set(_failed), _failed
    assert _raw("GET", "/api/summary") == 200
    print("review page requests: a wrong body, field or number is answered 400, never a dropped connection")
    # The open page (no password) answers only under a name that can be this machine's:
    # another web site whose name is pointed at this address (DNS rebinding) is refused,
    # for the page, its data and its buttons. The boards' endpoints (token) are not touched.
    for _h, _ok in (("192.0.2.10:8077", True), ("[2001:db8::1]:8077", True), ("localhost:8077", True), ("nas", True),
                    ("nas.local:8077", True), ("airwatch.lan", True), ("", True), ("NAS.Local.", True),
                    ("evil.example.com:8077", False), ("192.0.2.10.evil.example.com", False),
                    ("localhost.evil.example.com", False), ("a b", False), ("[nope]:80", False)):
        assert receiver.host_allowed(_h) is _ok, _h
    assert receiver.host_allowed("air.example.org:8077", {"air.example.org"})
    assert receiver.host_allowed("x.example.org", {".example.org"})
    assert not receiver.host_allowed("example.org.evil.test", {".example.org", "air.example.org"})

    def _as(host, path, data=None, hdr=None):
        req = urllib.request.Request(base + path, data=data, headers={"Host": host, **(hdr or {})})
        try:
            with urllib.request.urlopen(req) as r:
                return r.status
        except urllib.error.HTTPError as e:
            return e.code
    assert _as("evil.example.com:8077", "/api/summary") == 403 and _as("evil.example.com", "/") == 403
    assert _as("evil.example.com", "/api/quiet", data=b'{"remove": "D4:13:F8:00:00:01"}', hdr={"X-AirWatch": "1"}) == 403
    assert _as("nas.local:8077", "/api/summary") == 200 and _as("192.0.2.10:8077", "/api/summary") == 200
    assert _as("evil.example.com", "/healthz") == 200
    assert _as("evil.example.com", "/firmware?have=abc1234.beef", hdr={"X-AirWatch-Token": "t0ken"}) == 204
    receiver.HOSTS.add("air.example.org")                # AIRWATCH_HOSTS
    assert _as("air.example.org", "/api/summary") == 200
    receiver.HOSTS.clear()
    receiver.UI_PASSWORD = "page-pass"                   # with a password the browser has none for the other site
    _basic = {"Authorization": "Basic " + base64.b64encode(b"x:page-pass").decode()}
    assert _as("evil.example.com", "/api/summary") == 401 and _as("evil.example.com", "/api/summary", hdr=_basic) == 200
    receiver.UI_PASSWORD = ""

    # without a password the page is not served unless AIRWATCH_UI_OPEN; the board's endpoints still are
    receiver.UI_OPEN = False
    try:
        code, body, _h = get("/api/summary")
        assert code == 503 and b"AIRWATCH_UI_PASSWORD" in body, code
        assert get("/")[0] == 503
        assert get("/healthz")[0] == 200 and get("/firmware?have=abc1234.beef")[0] == 204
    finally:
        receiver.UI_OPEN = True
    # the review page's password (AIRWATCH_UI_PASSWORD): asked for, and accepted
    receiver.UI_PASSWORD = "pw"
    try:
        assert get("/api/summary")[0] == 401
        req = urllib.request.Request(base + "/api/summary",
                                     headers={"Authorization": "Basic " + base64.b64encode(b"any:pw").decode()})
        with urllib.request.urlopen(req) as rr:
            assert rr.status == 200
    finally:
        receiver.UI_PASSWORD = ""
    # quieting a router heard where you marked police needs the page's second confirmation (force)
    f0 = {"mac": "00:30:44:AA:BB:CC", "lat": 40.64222, "lon": -75.49419, "at_police": True, "near_police_m": None}
    receiver.STORE.fixed = lambda *a, **k: [f0]          # a stationary router heard where you marked police
    try:
        add = {"add": {"mac": f0["mac"], "lat": f0["lat"], "lon": f0["lon"]}}
        assert post(add)[0] == 409 and post({**add, "force": True})[0] == 200
        post({"remove": f0["mac"]})
    finally:
        del receiver.STORE.fixed
    print("quiet near police: needs the second confirmation (force)")
    srv.shutdown()
# Automatic quiet: a generic router at one spot on 3 drives over 2+ days
# qualifies; an Axon at the same spot, and a router at a place marked
# POLICE, do not; the keep list overrides.
with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as d:
    os.environ["AIRWATCH_DB"] = os.path.join(d, "aq.db")
    day = os.path.join(d, "2026-11-05")
    os.makedirs(day)
    al = []
    for drive, date in ((1, "2026-11-01"), (2, "2026-11-02"), (3, "2026-11-03")):
        for mac, label, lat in (("00:30:44:AA:00:01", "Cradlepoint GW", 40.7), ("00:25:DF:AA:00:02", "Axon", 40.7),
                                ("00:30:44:BB:10:50", "Cradlepoint GW", 40.8),
                                ("00:30:44:BB:10:51", "Cradlepoint GW", 40.9)):   # another radio of the one at 40.8
            al.append(f'A drive={drive} up=100 time={date}T12:00:00Z tier=LOW src=WIFI mac={mac} best=-60 ch=6 dur=3 '
                      f'seen=3 label="{label}" at={lat:.5f},-75.40000 mph=30 why=[PRF_LO|]')
    with open(os.path.join(day, "1_drive3_alerts.log"), "w") as f:
        f.write("\n".join(al) + "\n")
    with open(os.path.join(day, "2_drive4_marks.log"), "w") as f:
        f.write("#MARK drive=4 mark=1 saw=POLICE type=NO_ALERT uptime=100s heard=0 obs_dropped=0 "
                "time=2026-11-04T12:00:00Z lat=40.80010 lon=-75.40000 mph=20 alerting=NONE\n")
    s = Store(d, Vendors(d, log=lambda *a: None), log=lambda *a: None)
    s.ingest_all()
    aq = s.auto_quiet()
    assert [e["mac"] for e in aq] == ["00:30:44:AA:00:01"] and aq[0]["drives"] == 3 and aq[0]["ratio"] == 1.0, aq
    assert s.auto_quiet(keep=["00:30:44:aa:00:01"]) == []
    receiver.STORE = s
    receiver.QUIET, receiver.KEEP = os.path.join(d, "quiet.txt"), os.path.join(d, "keep.txt")
    assert [e["mac"] for e in receiver.auto_quiet_list()] == ["00:30:44:AA:00:01"]
    receiver.quiet_write([{"mac": "00:30:44:AA:00:01", "lat": 40.7, "lon": -75.4, "note": "by hand"}])
    assert receiver.auto_quiet_list() == []                  # already on the hand-made list
    receiver.quiet_write([])
    receiver.keep_write(["00:30:44:AA:00:01"])
    assert receiver.auto_quiet_list() == [] and receiver.auto_quiet_read()["keep"] == ["00:30:44:AA:00:01"]
    del os.environ["AIRWATCH_DB"]
# LE sites: an agency network NAME at one spot on 3 drives over 2+ days is a
# site even beside a POLICE mark; an Axon there, or a name alerting by address
# too, is not; the keep list overrides.
with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as d:
    os.environ["AIRWATCH_DB"] = os.path.join(d, "site.db")
    day = os.path.join(d, "2026-11-05")
    os.makedirs(day)
    al = []
    for drive, date in ((1, "2026-11-01"), (2, "2026-11-02"), (3, "2026-11-03")):
        for mac, label, tier, why in (("24:62:CE:00:00:01", "VA State Police", "HIGH", "[SSID_HI|]"),
                                      ("00:25:DF:AA:00:02", "Axon", "HIGH", "[PRF_HI|]"),
                                      ("24:62:CE:00:00:09", "State Police", "LOW", "[PRF_LO|SSID_LO|]")):
            al.append(f'A drive={drive} up=100 time={date}T12:00:00Z tier={tier} src=WIFI mac={mac} best=-70 ch=6 '
                      f'dur=3 seen=3 label="{label}" ssid="COVA-VASP" at=40.70000,-75.40000 mph=30 why={why}')
    with open(os.path.join(day, "1_drive3_alerts.log"), "w") as f:
        f.write("\n".join(al) + "\n")
    with open(os.path.join(day, "2_drive4_marks.log"), "w") as f:
        f.write("#MARK drive=3 mark=1 saw=POLICE type=DURING_ALERT uptime=100s heard=0 obs_dropped=0 "
                "time=2026-11-03T12:00:01Z lat=40.70010 lon=-75.40000 mph=20 alerting=HIGH\n")
    s = Store(d, Vendors(d, log=lambda *a: None), log=lambda *a: None)
    s.ingest_all()
    assert [e["mac"] for e in s.le_sites()] == ["24:62:CE:00:00:01"], s.le_sites()
    assert s.le_sites(keep=["24:62:ce:00:00:01"]) == []
    receiver.STORE = s
    receiver.QUIET, receiver.KEEP = os.path.join(d, "quiet.txt"), os.path.join(d, "keep.txt")
    assert [e["mac"] for e in receiver.le_sites_list()] == ["24:62:CE:00:00:01"]
    del os.environ["AIRWATCH_DB"]
# Known police units: the device that LED a confirmed encounter and has since
# been heard a mile away is learned; one merely alerting alongside is not;
# forget works; the board's list carries it as "=unit".
with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as d:
    os.environ["AIRWATCH_DB"] = os.path.join(d, "units.db")
    day = os.path.join(d, "2026-11-05")
    os.makedirs(day)
    with open(os.path.join(day, "1_drive43_marks.log"), "w") as f:
        f.write('#MARK drive=43 mark=1 saw=POLICE type=DURING_ALERT uptime=600s heard=2 obs_dropped=0 '
                'time=2026-11-03T17:30:26Z lat=40.50000 lon=-75.50000 mph=0 alerting=LOW lead="Cradlepoint R1900"\n'
                'ALERT 00:30:44:67:00:01 tier=LOW src=WIFI rssi=-61 ch=6 ago=500ms seen=9 in_range_for=40s beeped=yes '
                'label="Cradlepoint R1900" ssid="R1900-001" best=-61 why=[PRF_LO|SSID_LO|]\n'
                'ALERT 00:30:44:43:00:02 tier=LOW src=WIFI rssi=-80 ch=1 ago=900ms seen=3 in_range_for=5s beeped=yes '
                'label="Cradlepoint GW" ssid="FLEETNAME" best=-80 why=[PRF_LO|]\n')
    al = []
    for drv, lat in ((43, 40.50000), (128, 40.58000)):          # ~5.5 mi apart
        for mac, label, ssid in (("00:30:44:67:00:01", "Cradlepoint R1900", "R1900-001"),
                                 ("00:30:44:43:00:02", "Cradlepoint GW", "FLEETNAME")):
            al.append(f'A drive={drv} up=600 time=2026-11-0{3 if drv == 43 else 4}T17:30:00Z tier=LOW src=WIFI mac={mac} '
                      f'best=-60 ch=6 dur=40 seen=9 label="{label}" ssid="{ssid}" at={lat:.5f},-75.50000 mph=20 why=[PRF_LO|]')
    with open(os.path.join(day, "2_drive128_alerts.log"), "w") as f:
        f.write("\n".join(al) + "\n")
    s = Store(d, Vendors(d, log=lambda *a: None), log=lambda *a: None)
    s.ingest_all()
    ku = s.known_units()
    assert [u["mac"] for u in ku] == ["00:30:44:67:00:01"] and ku[0]["span_m"] > 1609, ku
    assert ku[0]["presses"] == [(43, 1)] and ku[0]["one_press"] and ku[0]["against"] == 0, ku
    assert ku[0]["leads"] == ["Cradlepoint R1900"] and "lead" in ku[0]["why"], ku
    assert s.known_units(forget=["00:30:44:67:00:01"]) == []
    import receiver as _rcv2
    _rcv2.STORE = s
    _rcv2.QUIET, _rcv2.KEEP, _rcv2.FORGET = (os.path.join(d, "quiet.txt"), os.path.join(d, "keep.txt"),
                                             os.path.join(d, "forget.txt"))
    assert [u["mac"] for u in _rcv2.known_units_list()] == ["00:30:44:67:00:01"]
    _rcv2.forget_write(["00:30:44:67:00:01"])
    assert _rcv2.known_units_list() == [] and _rcv2.auto_quiet_read()["forgotten"] == ["00:30:44:67:00:01"]
    assert label_info("Known police unit")[0].startswith("Known police unit")
    # police spots: presses at one place on 3 different days; 2 days is not enough
    with open(os.path.join(day, "3_drive201_marks.log"), "w") as f:
        for drv, date in ((201, "2026-11-10"), (202, "2026-11-11"), (203, "2026-11-12"), (204, "2026-11-12")):
            f.write(f"#MARK drive={drv} mark=1 saw=POLICE type=NO_ALERT uptime=100s heard=0 obs_dropped=0 "
                    f"time={date}T20:00:00Z lat=40.90000 lon=-75.9000{drv % 3} mph=70 alerting=NONE\n")
        f.write("#MARK drive=205 mark=1 saw=POLICE type=NO_ALERT uptime=100s heard=0 obs_dropped=0 "
                "time=2026-11-13T20:00:00Z lat=41.20000 lon=-75.90000 mph=70 alerting=NONE\n")
    s.ingest_all()
    sp = s.police_spots()
    assert len(sp) == 1 and len(sp[0]["days"]) == 3 and sp[0]["presses"] == 4, sp
    del os.environ["AIRWATCH_DB"]
# Historical scenarios (made-up addresses and places, modelled on drives 220,
# 168, 173 and 219): each alert's what / how strong / where / vehicle.
with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as d:
    os.environ["AIRWATCH_DB"] = os.path.join(d, "hist.db")
    day = os.path.join(d, "2026-11-05")
    os.makedirs(day)
    A = lambda drive, up, tier, mac, label, why, at, mph, extra="": (
        f'A drive={drive} up={up} time=2026-11-0{drive % 9 + 1}T12:{up % 60:02d}:00Z tier={tier} src={"BLE" if "BLE" in why else "WIFI"} '
        f'mac={mac} best={"--" if "ECHO" in why and "PRF_HI|ECHO" in why and "best" not in extra else -70} ch=6 dur=5 seen=3 '
        f'label="{label}" at={at} mph={mph} {extra} why={why}')
    al = [
        # 220: an Axon probing while you drive past, a laptop searching for "govt" at the same moment
        A(20, 100, "HIGH", "00:25:DF:00:00:01", "Axon", "[PRF_HI|]", "40.10000,-75.10000", 29, "moved=119"),
        A(20, 101, "LOW", "04:E8:B9:00:00:02", "Govt laptop", "[SSID_LO|PROBE|]", "40.10010,-75.10000", 29, "moved=0"),
        # 173: Axon Bluetooth while you are stopped, and traffic merely sent to an Axon address
        A(73, 200, "HIGH", "00:25:DF:00:00:03", "Axon", "[BLE_ADDR|BLE_SVC|]", "40.20000,-75.20000", 0, "moved=0"),
        A(73, 205, "LOW", "00:25:DF:00:00:04", "Axon", "[PRF_HI|ECHO|]", "40.20000,-75.20000", 0, "moved=0"),
        A(73, 210, "HIGH", "AA:BB:CC:00:00:05", "Axon Body Cam", "[BLE_NAME|]", "40.20000,-75.20000", 0, "moved=0"),
        # 219: Fire/EMS router silenced, an old weak "govt" laptop
        A(19, 300, "IGNORED_FLEET", "00:30:44:00:00:06", "Fire/EMS/school", "[PRF_LO|FLEET_SSID|]", "40.30000,-75.30000", 35),
        A(19, 240, "LOW", "64:D6:9A:00:00:07", "Govt laptop", "[SSID_LO|PROBE|]", "40.30500,-75.30000", 0, "moved=0"),
    ]
    # 168: a State Police office's own Wi-Fi and a building router, same spot on 3 drives
    for drv in (61, 62, 68):
        al.append(A(drv, 400, "HIGH", "24:62:CE:00:00:08", "VA State Police", "[SSID_HI|]", "40.40000,-75.40000", 0, 'ssid="COVA-VASP"'))
        al.append(A(drv, 401, "LOW", "00:30:44:00:00:09", "Cradlepoint GW", "[PRF_LO|]", "40.40010,-75.40000", 0))
    al.append(A(68, 402, "LOW", "10:74:6F:00:00:0A", "Motorola Solutions", "[PRF_LO|]", "40.40020,-75.40000", 0))
    with open(os.path.join(day, "1_drive99_alerts.log"), "w") as f:
        f.write("\n".join(al) + "\n")
    s = Store(d, Vendors(d, log=lambda *a: None), log=lambda *a: None)
    s.ingest_all()
    J = {(a["drive"], a["mac"][-2:]): a["summary"] for a in s.journal()["alerts"]}
    axon, laptop = J[(20, "01")], J[(20, "02")]
    assert axon["strength"] == "police equipment ID" and axon["vehicle"] == "in a vehicle or carried", axon
    assert laptop["strength"] == "possible" and laptop["equipment"] in axon["with"], (axon, laptop)
    # stopped, not moving with a cruiser: still identified, still relevant
    assert J[(73, "03")]["strength"] == "police equipment ID" and J[(73, "03")]["where"] == "you were stopped"
    assert J[(73, "05")]["strength"] == "police equipment ID" and J[(73, "05")]["vehicle"].startswith("worn")
    assert J[(73, "04")]["strength"] == "indirect" and J[(73, "04")]["equipment"] not in J[(73, "03")]["with"]
    assert J[(19, "06")]["strength"] == "silenced" and J[(19, "07")]["strength"] == "possible"
    assert not any(v["strength"] == "police equipment ID" for (dr, _), v in J.items() if dr == 19)
    site, router = J[(68, "08")], J[(68, "09")]
    assert site["strength"] == "agency network" and site["where"] == "fixed spot" and site["vehicle"] == "fixed infrastructure", site
    assert router["where"] == "fixed spot" and "Cellular router" not in J[(68, "0A")]["with"], J[(68, "0A")]
    assert "Agency network" not in J[(68, "0A")]["with"]
    # the MCP server (mcp/airwatch_mcp.py) answers Claude from this review server
    _mcp = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "mcp", "airwatch_mcp.py")
    if os.path.exists(_mcp):
        import subprocess, sys as _sys, threading as _th, receiver as _rcv
        _rcv.STORE = s
        _srv = _rcv.ThreadingHTTPServer(("127.0.0.1", 0), _rcv.Handler)
        _th.Thread(target=_srv.serve_forever, daemon=True).start()
        _p = subprocess.Popen([_sys.executable, _mcp], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True,
                              env=dict(os.environ, AIRWATCH_URL=f"http://127.0.0.1:{_srv.server_port}",
                                       AIRWATCH_HIDE_NEAR="40.40000,-75.40000,1000"))
        def _rpc(i, method, params=None):
            _p.stdin.write(json.dumps({"jsonrpc": "2.0", "id": i, "method": method, "params": params or {}}) + "\n")
            _p.stdin.flush()
            return json.loads(_p.stdout.readline())
        assert _rpc(1, "initialize", {"protocolVersion": "2025-06-18"})["result"]["protocolVersion"] == "2025-06-18"
        _names = {t["name"] for t in _rpc(2, "tools/list")["result"]["tools"]}
        assert {"overview", "get_drive", "get_mark", "get_device", "export_drives"} <= _names
        _d = _rpc(3, "tools/call", {"name": "get_device", "arguments": {"mac": "00:25:DF:00:00:01"}})["result"]
        assert not _d["isError"] and "police equipment ID" in _d["content"][0]["text"]
        _site = _rpc(4, "tools/call", {"name": "get_device", "arguments": {"mac": "24:62:CE:00:00:08"}})["result"]
        assert "near-home" in _site["content"][0]["text"] and "40.40000" not in _site["content"][0]["text"]
        assert _rpc(5, "tools/call", {"name": "nope"})["error"]["code"] == -32602
        # a long answer is cut with where to go on, and offset= gives the rest: nothing is out of reach
        _whole = _rpc(6, "tools/call", {"name": "get_device", "arguments": {"mac": "00:25:DF:00:00:01"}})["result"]["content"][0]["text"]
        _tail = _rpc(7, "tools/call", {"name": "get_device", "arguments": {"mac": "00:25:DF:00:00:01", "offset": 10}})["result"]["content"][0]["text"]
        assert _tail.startswith(_whole[10:]) and f"of {len(_whole)})" in _tail, _tail[-80:]
        assert all("offset" in t["inputSchema"]["properties"] and t["annotations"]["openWorldHint"]
                   for t in _rpc(8, "tools/list")["result"]["tools"])
        # positions as bare number pairs (track points) are hidden and the JSON stays valid
        _chk = subprocess.run([_sys.executable, "-c",
            "import importlib.util, json; s = importlib.util.spec_from_file_location('m', %r); m = importlib.util.module_from_spec(s); "
            "s.loader.exec_module(m); "
            "print(json.dumps(m.scrub({'track': [[40.40001, -75.40001, 't'], [41.5, -75.4, 't']], 'at': 'lat=40.40002 lon=-75.40002', "
            "'lat': 40.4, 'lon': -75.4})))" % _mcp],
            capture_output=True, text=True, env=dict(os.environ, AIRWATCH_HIDE_NEAR="40.40000,-75.40000,1000"))
        _sc = json.loads(_chk.stdout)
        assert _sc["track"] == [["near-home", "near-home", "t"], [41.5, -75.4, "t"]], _sc
        assert "40.40002" not in _sc["at"] and _sc["lat"] is None and _sc["position"] == "near-home", _sc
        _p.stdin.close()
        _p.wait(timeout=10)
        _srv.shutdown()
    del os.environ["AIRWATCH_DB"]
print("smoke test ok")

# The board link's shared files: an Arduino sketch only sees its own folder, so
# each board has a copy. They must be the same, or the boards talk past each other.
_root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
def _read(*parts):
    with open(os.path.join(_root, *parts), "rb") as f:
        return f.read()
assert _read("airwatch_v2", "airwatch_link.h") == _read("airwatch_bt", "airwatch_link.h") == _read("airwatch_c5", "airwatch_link.h"), \
    "airwatch_link.h differs between airwatch_v2/, airwatch_bt/ and airwatch_c5/"
assert _read("airwatch_bt", "airwatch_helper.h") == _read("airwatch_c5", "airwatch_helper.h"), \
    "airwatch_helper.h differs between airwatch_bt/ and airwatch_c5/"
print("link files: the same in every board's folder")

# Review fixes: local dates, a correction never reaching a background sample,
# phone services, the radio of a Bluetooth device, 5 GHz channels, rebuild order.
import store as _st
assert _st.local_day("2026-12-19T00:30:00Z") == "2026-12-18"     # 7:30 pm EST the evening before
assert _st.local_day("2026-07-04T03:30:00Z") == "2026-07-03"     # 11:30 pm EDT
assert _st.Store._file_time("/d/notes/20261219-101500-123_review_marks.log") > \
       _st.Store._file_time("/d/2026-12-19/100000_drive9_marks.log")
assert _st.Store._file_time("/d/notes/20261218-101500-123_review_marks.log") < \
       _st.Store._file_time("/d/2026-12-19/100000_drive9_marks.log")
with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as d:
    day = os.path.join(d, "2026-11-25")
    os.makedirs(day)
    with open(os.path.join(day, "182918_drive5_marks.log"), "w") as f:
        f.write("""#MARK drive=5 mark=1 saw=NOTHING type=NO_ALERT uptime=180s heard=2 time=2026-11-25T18:29:18Z lat=40.6 lon=-75.4 mph=21 alerting=NONE
BLE  AA:BB:CC:00:00:01 addr=random rssi=-60 secs=3 ago=100ms first=900ms svc=FE2C
EARLIER AA:BB:CC:00:00:02 tier=LOW src=BLE rssi=-70 ago=40000ms seen=3 in_range_for=5s beeped=yes label="Axon device?" why=[BLE_COMPANY]
BLE  AA:BB:CC:00:00:02 addr=random rssi=-70 secs=3 ago=100ms first=900ms cid=0BE6
BLE  00:1B:66:00:00:09 addr=public rssi=-65 secs=3 ago=100ms first=900ms cid=0BE6
#NOTE drive=5 mark=1 saw=POLICE
""")
    with open(os.path.join(day, "183000_drive5_samples.log"), "w") as f:
        f.write("""#SAMPLE drive=5 n=1 type=NO_ALERT uptime=180s heard=1 time=2026-11-25T18:29:18Z lat=40.7 lon=-75.4 mph=45 alerting=NONE
WIFI 11:22:33:44:55:66 frames=B ch=40 rssi=-70 secs=2 ago=100ms first=900ms ssid="Five" apch=36
""")
    s5 = Store(d, Vendors(d, log=lambda *a: None), log=lambda *a: None)
    s5.ingest_all()
    with s5.db() as c:
        rows = {(m["saw"], m["saw_effective"]) for m in s5._marks(c, samples=True)}
    assert rows == {("NOTHING", "POLICE"), ("AUTO", "AUTO")}, rows     # same number and uptime: both kept, only the mark corrected
    # helper boards' capture per drive (three-board build): complete, a gap, never connected
    day2 = os.path.join(d, "2026-11-26")
    os.makedirs(day2)
    H = ("bt_heard={h} bt_sent={s} bt_lost={l} bt_cut={c} bt_down_s={dn} bt_gone={g} bt_bad=0 bt_setup={st} "
         "c5_heard=900 c5_sent=800 c5_lost=0 c5_cut=0 c5_down_s=0 c5_gone=0 c5_bad=0 c5_setup=ok")
    for n, kw in ((21, dict(h=5000, s=4000, l=2, c=1, dn=0, g=0, st="ok")),
                  (22, dict(h=5000, s=4000, l=100, c=0, dn=95, g=2, st="ok")),
                  (23, None)):
        with open(os.path.join(day2, f"10{n}00_drive{n}_samples.log"), "w") as f:
            f.write(f"#SAMPLE drive={n} n=1 type=NO_ALERT uptime=600s heard=0 time=2026-11-26T10:00:00Z ble=on "
                    f"bt_board={'b1.0001' if kw else 'off'} c5_board=c1.0001 {H.format(**kw) if kw else H.split(' c5_')[0].replace('bt_', 'zz_') + ' c5_heard=900 c5_sent=800 c5_lost=0 c5_cut=0 c5_down_s=0 c5_gone=0 c5_bad=0 c5_setup=ok'}\n")
    s5b = Store(d, Vendors(d, log=lambda *a: None), log=lambda *a: None)
    s5b.ingest_all()
    hd = {e["drive"]: e for e in s5b.drops()}
    assert hd[21]["incomplete"] == [] and hd[21]["bt"]["cut"] == 1, hd[21]
    assert any("gone or not listening 95 s (gone 2 times)" in w for w in hd[22]["incomplete"]), hd[22]
    assert any("lost 2.4%" in w for w in hd[22]["incomplete"]), hd[22]
    assert hd[23]["incomplete"] == ["Bluetooth board never connected (it did on the drives before)"], hd[23]
    assert hd[23]["c5"]["incomplete"] == []
    assert hd[21]["partial"] and "first 255 bytes" in hd[21]["partial"][0], hd[21]     # cut: partial, not incomplete
    # 5 GHz channels it could not tune to, and the main board's Wi-Fi restart that had a step fail
    with open(os.path.join(day2, "103000_drive30_samples.log"), "w") as f:
        f.write("#SAMPLE drive=30 n=1 type=NO_ALERT uptime=600s heard=0 time=2026-11-26T11:00:00Z ble=on "
                "wifi_rearms=2 wifi_rearm_fail=1 wifi_rearm_step=callback wifi_ch_err=1 bt_board=off c5_board=c1.0001 "
                "c5_heard=900 c5_sent=800 c5_lost=0 c5_cut=0 c5_down_s=0 c5_gone=0 c5_bad=0 c5_setup=ok "
                "c5_chfail=4 c5_chfail_ch=52,100 loop_stack=9000\n"
                "#SAMPLE drive=30 n=2 type=NO_ALERT uptime=900s heard=0 time=2026-11-26T11:05:00Z ble=on "
                "wifi_rearms=2 wifi_rearm_fail=1 wifi_rearm_step=callback wifi_ch_err=1 bt_board=off c5_board=c1.0001 "
                "c5_heard=990 c5_sent=880 c5_lost=0 c5_cut=0 c5_down_s=0 c5_gone=0 c5_bad=0 c5_setup=ok "
                "c5_chfail=6 c5_chfail_ch=52,64,100 loop_stack=1500\n")
    s5c = Store(d, Vendors(d, log=lambda *a: None), log=lambda *a: None)
    s5c.ingest_all()
    h30 = {e["drive"]: e for e in s5c.drops()}[30]
    assert h30["loop_stack"] == 1500 and hd[21]["loop_stack"] is None, h30       # the lowest; older firmware: not known
    assert h30["c5"]["chfail"] == 6 and h30["c5"]["chfail_ch"] == "52,64,100", h30["c5"]
    assert any("could not tune to channels 52,64,100" in w for w in h30["incomplete"]), h30["incomplete"]
    assert any("could not be fully restarted" in w and "callback" in w for w in h30["incomplete"]), h30["incomplete"]
    mv = {m["mac"]: m for m in s5.moves(min_places=1)}
    assert all(m["radio"] == "BLE" for k, m in mv.items() if k.startswith("AA:BB:CC")), mv
    assert mv["00:1B:66:00:00:09"]["radio"] == "BLE", mv     # unnamed (no label / name): still Bluetooth
    assert {"channel": 36, "band": "5", "devices": 1, "off_centre": 1} in s5.channels()
    s5.finder()                                     # runs with the phone-service check
print("review fixes: local dates, corrections, radios, 5 GHz channels, rebuild order")

# The MCP server's police-maker hints are the review page's list.
import importlib.util as _ilu
_spec = _ilu.spec_from_file_location("airwatch_mcp", os.path.join(_root, "mcp", "airwatch_mcp.py"))
_mcp = _ilu.module_from_spec(_spec); _spec.loader.exec_module(_mcp)
assert set(_mcp.POLICE_HINTS) == set(_st.POLICE_HINTS), set(_st.POLICE_HINTS) ^ set(_mcp.POLICE_HINTS)
_two = [{"drive": _st.CAR_SPAN + n} for n in range(30, 0, -1)] + [{"drive": n} for n in range(271, 241, -1)]
assert [r["drive"] for r in _mcp.per_car(_two, 2)] == [_st.CAR_SPAN + 30, _st.CAR_SPAN + 29, 271, 270]   # both cars
print("MCP police hints match the store's")

# A drive older than the newest 30 has its capture health too, where one drive is looked at:
# the drive page and the MCP server's get_drive took it from the Board tab's list (30 drives
# a car), and a miss on a drive where Bluetooth never started came with no word about the board.
# The same for its home Wi-Fi log lines, picked out of the newest 80.
with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as d:
    for n in range(1, 36):
        _day = os.path.join(d, f"2026-{10 + (n - 1) // 28:02d}-{(n - 1) % 28 + 1:02d}")
        os.makedirs(_day)
        _bad = n == 2      # Bluetooth never started, 12 target frames lost, the Bluetooth board silent 10 minutes
        with open(os.path.join(_day, f"183000_drive{n}_marks.log"), "w") as f:
            f.write(f"#MARK drive={n} mark=1 saw=POLICE type=NO_ALERT uptime=900s heard=1 obs_dropped=0 "
                    f"drops={12 if _bad else 0} ble_drops=0 ble={'off' if _bad else 'on'} ble_ext=0 ble_coded=0 "
                    f"bt_heard=10 bt_sent=10 bt_lost=0 bt_cut=0 bt_down_s={600 if _bad else 0} bt_gone={3 if _bad else 0} "
                    f"bt_bad=0 bt_setup=ok time={os.path.basename(_day)}T18:29:18Z lat=40.1{n:02d} lon=-75.1 mph=30 alerting=NONE\n"
                    f'WIFI 00:0B:A5:00:00:{n:02X} frames=B ch=1 rssi=-70 secs=5 ago=500ms first=20000ms ssid="net{n}"\n')
        with open(os.path.join(_day, f"183100_drive{n}_homelog.log"), "w") as f:
            f.write("".join(f"drive={n} up={900 + i}s waiting\n" for i in range(4)))
    # drive 1 was on older firmware: no counters at all, so no row
    with open(os.path.join(d, "2026-10-01", "183000_drive1_marks.log"), "w") as f:
        f.write("#MARK drive=1 mark=1 saw=POLICE type=NO_ALERT uptime=900s heard=0 time=2026-10-01T18:29:18Z "
                "lat=40.2 lon=-75.1 mph=30 alerting=NONE\n")
    _sh = Store(d, Vendors(d, log=lambda *a: None), log=lambda *a: None)
    _sh.ingest_all()
    assert sorted(r["drive"] for r in _sh.drops()) == list(range(6, 36)), [r["drive"] for r in _sh.drops()]             # the Board tab: as before
    _h2 = _sh.drops(2)
    assert len(_h2) == 1 and (_h2[0]["drops"], _h2[0]["ble"]) == (12, "off"), _h2
    assert any("gone or not listening 600 s" in w for w in _h2[0]["incomplete"]), _h2
    assert _sh.drops(1) == [] and _sh.drops(999) == []
    _was = receiver.STORE, receiver.DATA, receiver.UI_OPEN
    receiver.STORE, receiver.DATA, receiver.UI_OPEN = _sh, d, True
    assert receiver.drops_filtered({"drive": ["2"]}) == _h2
    assert len(receiver.drops_filtered({})) == 30 and len(receiver.drops_filtered({"drive": ["x"]})) == 30   # a bad number is no filter
    assert len(receiver.homelog_read()) == 80 and not any("drive=2 " in l["line"] for l in receiver.homelog_read())
    assert [l["line"] for l in receiver.homelog_read(2)] == [f"drive=2 up={900 + i}s waiting" for i in (3, 2, 1, 0)]
    assert receiver.homelog_read(20) and all(l["line"].startswith("drive=20 ") for l in receiver.homelog_read(20))   # not drive 2's
    _srvh = receiver.ThreadingHTTPServer(("127.0.0.1", 0), receiver.Handler)
    threading.Thread(target=_srvh.serve_forever, daemon=True).start()
    _url_was, _mcp.URL = _mcp.URL, f"http://127.0.0.1:{_srvh.server_port}"
    assert [r["drive"] for r in _mcp.get("api/drops", drive=2)] == [2] and len(_mcp.get("api/drops")) == 30
    _g2 = json.loads(_mcp.call("get_drive", {"drive": 2}))
    assert _g2["capture_health"][0]["ble"] == "off" and _g2["capture_health"][0]["drops"] == 12, _g2
    assert "capture_health_note" not in _g2 and len(_g2["home_wifi_log"]) == 4, _g2
    assert json.loads(_mcp.call("get_drive", {"drive": 35}))["capture_health"][0]["ble"] == "on"
    _g1 = json.loads(_mcp.call("get_drive", {"drive": 1}))                        # none on record: said, not left out
    assert "capture_health" not in _g1 and _g1["marks"] and "not known" in _g1["capture_health_note"], _g1
    assert "capture_health_note" not in json.loads(_mcp.call("get_drive", {"drive": 999}))     # no such drive: no note about it
    _mcp.URL = _url_was
    _srvh.shutdown()
    receiver.STORE, receiver.DATA, receiver.UI_OPEN = _was
print("one drive's capture health and home Wi-Fi lines, whatever its age")

# The review page's police-maker hints are the store's too, and the sibling
# rule (board, store, page) treats a byte rollover as neighbours.
import re
_page = open(os.path.join(_root, "server", "static", "index.html"), encoding="utf-8").read()
_m = re.search(r"const POLICE_HINT=/(.*?)/i;", _page)
assert _m and set(_m.group(1).split("|")) == set(_st.POLICE_HINTS), "index.html POLICE_HINT differs from store.py"
assert _st.mac_siblings("00:30:44:01:01:FE", "00:30:44:01:02:01")          # 3 apart across a byte
assert _st.mac_siblings("02:30:44:01:02:01", "00:30:44:01:01:FE")          # derived BSSID, same
assert not _st.mac_siblings("00:30:44:01:01:FE", "00:30:44:01:01:FE")      # the same address is not a sibling
assert not _st.mac_siblings("00:30:44:01:01:00", "00:30:44:01:01:20")      # 32 apart
print("page hints and sibling rule match")
# the drive page asks for its own drive's capture health (not the Board tab's newest 30 of each car)
assert 'get("api/drops?drive="+n)' in _page and 'get("api/drops")]);DRV=' not in _page
assert re.search(r"const \{j,ms,dr\}=await driveOne\(\+arg\);if\(my!==viewSeq\)return;return driveDetail\(\+arg,ds,j,ms,dr\)", _page)
# The Drives page asks the receiver for one drive at a time, and a slower answer for a
# drive opened earlier used to replace the drive opened last. Only the newest call draws.
# Read off the page always; run for real (the page's own three functions, a stub receiver
# that answers drive 5 after drive 6) where node is installed.
_dv = re.search(r"^async function driveView\(arg\)\{.*?^let driveSeq", _page, re.S | re.M).group(0)
assert "my=++viewSeq" in _dv.split("await", 1)[0], "driveView must take its number before it first waits"
_waits = _dv.split("const newest=")[0].split("await ")[1:]     # every wait before it draws anything
assert len(_waits) == 4 and all(re.match(
    r'(driveData\(\)\)?|driveOne\(\+arg\)|get\("api/cars"\)[^;]*\.catch\(\(\)=>\{\}\));\s*if\(my!==viewSeq\)return', part)
    for part in _waits), "driveView draws without checking it is still the newest call"
assert "catch(e){if(my===viewSeq)" in _dv
import shutil, subprocess
if shutil.which("node"):
    _js = r"""
const src=require("fs").readFileSync(process.argv[1],"utf8");
const grab=n=>src.match(new RegExp("^async function "+n+"\\([\\s\\S]*?\\n(?=//|let |async function |const |function )","m"))[0];
const loaded={};let DRV=null,viewSeq=0,driveOpen=null,first=+process.argv[2];const el={innerHTML:""};const $=()=>el;const esc=s=>s;
const get=u=>new Promise(ok=>{const m=u.match(/drive=(\d+)/),d=m?+m[1]:0;
  setTimeout(()=>ok(u.startsWith("api/journal")?{alerts:[]}:[]),m?(d===5?80:10):(first&&(first=0,1)?150:5))});
const driveDetail=n=>{el.innerHTML="drive "+n};
eval(grab("driveData")+grab("driveOne")+grab("driveView")+
  "\n(async()=>{driveView('5');await new Promise(r=>setTimeout(r,20));driveView('6');await new Promise(r=>setTimeout(r,300));console.log(el.innerHTML+' '+driveOpen)})()");
"""
    for _slow_list in ("0", "1"):      # and with the first call's drive list itself arriving last
        _o = subprocess.run(["node", "-e", _js, "--", os.path.join(_root, "server", "static", "index.html"), _slow_list],
                            capture_output=True, text=True, timeout=30)
        assert _o.stdout.strip() == "drive 6 6", (_o.stdout, _o.stderr[-400:])
print("drive page: the drive opened last is the one shown")
# A page left open holds the drive list it fetched first, while Home and the other views
# fetch afresh and link to drives that came in since: "Drive 57 not found" until refresh.
# A drive the list lacks has it fetched again, once, and the car list with it (that drive
# can be a new car's first). A drive that really is not there still says so.
if shutil.which("node"):
    _js = r"""
const src=require("fs").readFileSync(process.argv[1],"utf8");
const grab=n=>src.match(new RegExp("^async function "+n+"\\([\\s\\S]*?\\n(?=//|let |async function |const |function )","m"))[0];
const loaded={};let DRV=null,viewSeq=0,driveOpen=null,CARS=["a"];const el={innerHTML:""};const $=()=>el,esc=s=>s;
let drives=[56],cars=["a"],noCars=false,slow=0,asked=[];
const get=async u=>{asked.push(u);
  if(u==="api/cars"){if(noCars)throw new Error(u);return cars.slice()}
  if(u==="api/drives"){const a=drives.map(d=>({drive:d}));if(slow)await new Promise(r=>setTimeout(r,slow));return a}
  return []};
const driveDetail=(n,ds)=>{el.innerHTML=(ds.some(d=>d.drive===n)?"drew ":"no ")+n+" cars "+CARS.length};
const tap=async n=>{asked=[];await driveView(n);
  console.log(el.innerHTML+" / "+["api/drives","api/cars"].map(u=>asked.filter(a=>a===u).length).join(" "))};
eval(grab("driveData")+grab("driveOne")+grab("driveView")+`
(async()=>{await tap("56");
  drives=[57,56];await tap("57");await tap("56");
  drives=[1000001,57,56];cars=["a","b"];await tap("1000001");
  await tap("99");
  noCars=true;drives.unshift(58);await tap("58");
  slow=100;drives.unshift(59);const old=driveView("59");await new Promise(r=>setTimeout(r,20));
  slow=0;await tap("56");await old;console.log(el.innerHTML+" "+driveOpen)})()`);
"""
    _o = subprocess.run(["node", "-e", _js, "--", os.path.join(_root, "server", "static", "index.html")],
                        capture_output=True, text=True, timeout=30)
    assert _o.stdout.split("\n")[:7] == ["drew 56 cars 1 / 1 0", "drew 57 cars 1 / 1 1", "drew 56 cars 1 / 0 0",
        "drew 1000001 cars 2 / 1 1", "no 99 cars 2 / 1 1", "drew 58 cars 2 / 1 1", "drew 56 cars 2 / 1 0"], (_o.stdout, _o.stderr[-600:])
    assert _o.stdout.split("\n")[7] == "drew 56 cars 2 56", (_o.stdout, _o.stderr[-600:])
print("drive page: a drive newer than the list is looked for again before 'not found'")
# The same for the finder's Backtest and the full-record search: "test" on one row and then on
# the next put the first signature's slower answer under the second one's name. Only the test
# asked for last may answer, and the answer says which signature it is for (as the receiver
# echoes it, escaped: it can be a network name).
_bt = re.search(r"^  const bt=async\(\)=>\{.*?^  \$\(\"#btgo\"\)", _page, re.S | re.M).group(0)
assert "my=++btSeq" in _bt.split("await", 1)[0] and re.search(r"^let btSeq=0,seenSeq=0;", _page, re.M)
assert re.match(r"\s*get\([^\n]*\);\s*if\(my!==btSeq\)return", _bt.split("await", 1)[1]), "Backtest draws an answer that is not the newest"
assert "catch(err){if(my===btSeq)" in _bt and "${esc(r.rule.kind)}, ${esc(r.rule.mode)}: <b>${esc(r.rule.value)}</b>" in _bt
_sf = re.search(r"^  const seenFind=async\(\)=>\{.*?^  \$\(\"#seengo\"\)", _page, re.S | re.M).group(0)
assert "my=++seenSeq" in _sf.split("await", 1)[0] and _sf.count("if(my===seenSeq)out.innerHTML=") == 2 and '$("#seenres").innerHTML' not in _sf
if shutil.which("node"):
    _js = r"""
const src=require("fs").readFileSync(process.argv[1],"utf8");
const body=src.match(/^  const bt=async[\s\S]*?\n(?=  \$\("#btgo"\))/m)[0];
const els={};const $=s=>els[s]||(els[s]={value:"",set textContent(t){this.innerHTML=t},innerHTML:""});
const esc=s=>String(s),DN=n=>n;let btSeq=0;
const get=u=>new Promise((ok,no)=>{const v=decodeURIComponent(u.match(/value=([^&]*)/)[1]);
  setTimeout(()=>v==="GONE"?no(new Error("gone")):ok({rule:{kind:"Network name",value:v,mode:"exact"},
    police:{matched:v==="SLOW-NET"?9:0,encounters:9,already_detected:0,new_catches:0,examples:[]},
    places:{own:0,of:5,matched:0,here:0,here_of:0},nothing:{matched:0,encounters:4},samples:{matched:0,total:9},
    record:{stays:0,devices:0,drives_heard:0,drives:3,hours:2,per_hour:0}}),v==="FAST-NET"?10:80)});
eval(body+`
(async()=>{for(const first of ["SLOW-NET","GONE"]){
  $("#btv").value=first;bt();await new Promise(r=>setTimeout(r,20));$("#btv").value="FAST-NET";bt();
  await new Promise(r=>setTimeout(r,200));console.log($("#btout").innerHTML.replace(/<[^>]+>/g,"").split("\\n")[0].trim()+" / "+
    /heard at: 0 of 9/.test($("#btout").innerHTML.replace(/<[^>]+>/g,"")))}})()`);
"""
    _o = subprocess.run(["node", "-e", _js, "--", os.path.join(_root, "server", "static", "index.html")],
                        capture_output=True, text=True, timeout=30)
    assert _o.stdout.split("\n")[:2] == ["Tested: Network name, exact: FAST-NET / true"] * 2, (_o.stdout, _o.stderr[-600:])
print("finder backtest and full-record search: the answer shown is the one asked for last, and says what it is for")

# "Load everything again" loads the car list again too: a car that first uploaded
# while the page was open otherwise shows as drive 1000001. A list that can't be
# had leaves the old one, and the page still reloads.
if shutil.which("node"):
    _js = r"""
const src=require("fs").readFileSync(process.argv[1],"utf8");
const handler=src.match(/^\$\("#refresh"\)\.onclick=.*$/m)[0];
const el={},$=()=>el,loaded={home:1};let CARS=["one"],fail=false,drawn=[];
const get=async u=>{if(fail||u!=="api/cars")throw new Error(u);return ["one","two"]};
const route=()=>drawn.push(CARS.length+" "+Object.keys(loaded).length);
eval(handler);
(async()=>{const w=()=>new Promise(r=>setTimeout(r,10));el.onclick();await w();
  fail=true;loaded.home=1;el.onclick();await w();console.log(drawn.join(","))})();
"""
    _o = subprocess.run(["node", "-e", _js, "--", os.path.join(_root, "server", "static", "index.html")],
                        capture_output=True, text=True, timeout=30)
    assert _o.stdout.strip() == "2 0,2 0", (_o.stdout, _o.stderr[-400:])
print("refresh: the car list is loaded again with everything else")

# The vendor lists: a page that is not the list (a maintenance page served with
# 200) never replaces the working copy.
import vendors as _vd
with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as d:
    v = _vd.Vendors(d, log=lambda *a: None)
    os.makedirs(v.dir)
    good = "Registry,Assignment,Organization Name\nMA-L,003044,CradlePoint Inc\n"
    for name in _vd.SOURCES:
        open(os.path.join(v.dir, name), "w").write(good if name.endswith("csv") else "x")
        os.utime(os.path.join(v.dir, name), (0, 0))                  # old: due for a refresh
    class _Page:
        def __enter__(self): return self
        def __exit__(self, *a): return False
        def read(self): return b"<html><body>Please wait while we check your browser</body></html>"
    _real = _vd.urllib.request.urlopen
    _vd.urllib.request.urlopen = lambda *a, **k: _Page()
    try:
        v.refresh()
    finally:
        _vd.urllib.request.urlopen = _real
    assert open(os.path.join(v.dir, "oui.csv")).read() == good          # kept
    assert v.for_mac("00:30:44:12:34:56")
print("vendor lists: a non-list download is refused")

# One toolchain: the builder image and the GitHub check install the same versions.
_df = open(os.path.join(_root, "server", "builder", "Dockerfile"), encoding="utf-8").read()
_ci = open(os.path.join(_root, ".github", "workflows", "firmware-check.yml"), encoding="utf-8").read()
_ver = lambda t: (set(re.findall(r"esp32:esp32@([\d.]+)", t)), set(re.findall(r'"([A-Za-z][\w -]+@[\d.]+)"', t)))
assert _ver(_df) == _ver(_ci), (_ver(_df), _ver(_ci))
# the builder image is published only after the server tests (they cover the builder) have passed
_bw = open(os.path.join(_root, ".github", "workflows", "builder-image.yml"), encoding="utf-8").read()
assert re.search(r"\n  build:\n    needs: test\n", _bw) and re.search(r"\n  test:\n(?:.*\n)*?.*python test_smoke\.py", _bw), "builder-image.yml"
print("builder and CI use the same core and library versions; the builder image waits for the tests")


# Fleet rules: server/fleet.py is the same as the board's airwatch_v2/airwatch_match.h
# (tables read from that file), gives every name in tools/fleet_cases.txt the
# answer the board's own code gives (tools/fleet_test.cpp), and the review
# page's "Silenced as fleet" list finds what the rules catch in the logs.
import fleet as _fl
_h = _read("airwatch_v2", "airwatch_match.h").decode()
def _tab(name):
    i = _h.index(name)
    return _h[i:_h.index("};", i)]
_cat = {"CAT_HIGH_CONF": "police", "CAT_LOW_CONF": "maybe", "CAT_MINOR": "minor"}
_mode = {"MATCH_EXACT": "exact", "MATCH_PREFIX": "prefix", "MATCH_SUBSTRING": "substring",
         "MATCH_WORD": "word", "MATCH_TOKEN_END": "token_end", "MATCH_TOKEN_START": "token_start"}
assert [(p, l, _cat[c], _mode[m]) for p, l, c, m in re.findall(
    r'\{"([^"]*)",\s*"([^"]*)",\s*(CAT_\w+),\s*(MATCH_\w+)\}', _tab("const SSIDTarget ssidTargets[]"))] == \
    [tuple(t) for t in _fl.SSID_TARGETS], "server/fleet.py SSID_TARGETS differs from airwatch_match.h"
_flab = dict(re.findall(r'constexpr char (FLEET_\w+)\[\]\s*=\s*"([^"]*)"', _h))
assert [(p, _mode[m], _flab[l]) for p, m, l in re.findall(r'\{"([^"]*)",\s*(MATCH_\w+),\s*(FLEET_\w+)\}',
                                               _tab("const IgnoredSSIDTarget ignoredSsidTargets[]"))] == \
    [tuple(t) for t in _fl.FLEET_RULES], "server/fleet.py FLEET_RULES differs from airwatch_match.h"
assert re.findall(r'"([^"]*)"', _tab("const char* const ignoredSsidExceptions[]").split("{", 1)[1]) == _fl.FLEET_EXCEPTIONS
assert re.findall(r'"([^"]*)"', _tab("const char* const fleetProofSsidPatterns[]").split("{", 1)[1]) == _fl.FLEET_PROOF
assert re.findall(r'"([^"]*)"', _tab("const char* const fireSearchPrefixes[]").split("{", 1)[1]) == _fl.FIRE_SEARCH
_n = 0
for _line in _read("tools", "fleet_cases.txt").decode().splitlines():
    if not _line.strip() or _line.lstrip().startswith("#"):
        continue
    _name, _now = [x.strip() for x in _line.split("|")[:2]]
    assert _fl.decide(_name)[0] == _now, (_name, _fl.decide(_name), _now)
    _n += 1
assert _n >= 50
assert _fl.matches("AXON3-X1234", "AXON", "token_start") and not _fl.matches("JAXONS-LAPTOP", "AXON", "token_start")
assert _fl.word_continues("TRANSITION HOUSE", "TRANSIT") and not _fl.word_continues("HenricoFire", "FIRE")
with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as d:
    day = os.path.join(d, "2026-11-27")
    os.makedirs(day)
    with open(os.path.join(day, "120000_drive40_marks.log"), "w") as f:
        f.write("""#MARK drive=40 mark=1 saw=NOTHING type=NO_ALERT uptime=180s heard=4 time=2026-11-27T12:00:00Z lat=40.6 lon=-75.4 mph=21 alerting=NONE
WIFI 00:30:44:11:22:33 frames=B ch=6 rssi=-60 secs=3 ago=100ms first=900ms ssid="HenricoFire" alerted=IGNORED_FLEET
WIFI 00:30:44:11:22:44 frames=B ch=6 rssi=-70 secs=3 ago=100ms first=900ms ssid="TRANSITION HOUSE"
WIFI 00:30:44:11:22:55 frames=B ch=6 rssi=-70 secs=3 ago=100ms first=900ms ssid="Sheriff School Unit"
WIFI 3C:22:FB:00:00:01 frames=P ch=6 rssi=-50 secs=3 ago=100ms first=900ms ssid="Engine 12"
""")
    sf = Store(d, Vendors(d, log=lambda *a: None), log=lambda *a: None)
    sf.ingest_all()
    fn = {e["name"]: e for e in sf.fleet_names()}
    assert fn["HenricoFire"]["silenced"] and fn["HenricoFire"]["rule"] == "FIRE", fn
    assert fn["TRANSITION HOUSE"]["word_continues"] and not fn["TRANSITION HOUSE"]["silenced"], fn
    assert "Sheriff School Unit" not in fn      # an agency name wins over the fleet word
    assert "Engine 12" not in fn                # only searched for (a probe), never broadcast
    assert list(fn)[0] == "HenricoFire"         # what the board actually silenced comes first
print("fleet rules: server copy = board code, cases and the silenced list")

# Finder hints: common consumer names are tagged (score halved), car infotainment is tagged
# only, and nothing that names police gear is ever called "consumer".
import store as _st2
assert _st2.common_hint("Network name", "iPhone")[0] == "consumer"
assert _st2.common_hint("WPS device", "gm/gminfo36/gminfo36/full_gminfo36_ga")[0] == "car"
assert _st2.common_hint("Bluetooth name", "WatchGuard 4RE") == (None, None)
assert _st2.common_hint("Bluetooth name", "Apple Watch")[0] == "consumer"
assert _st2.common_hint("Network name", "Sheriff Guest") == (None, None)       # a police name wins
assert _st2.common_hint("Network name", "NextDVP-###") == (None, None)
assert _st2.common_hint("Bluetooth maker data", "004C:1202")[0] == "consumer"
# more of a Bluetooth advert for the finder: longer maker data, readable text in it, service data
_adv = "020106" + "0CFF" + "C809" + "544E31323334353637" + "06" + "16" + "F3FE" + "0102AA"
assert _st2.ble_maker_long(_adv) == ["09C8:544E3132"] and _st2.ble_maker_text(_adv) == ["09C8 TN#"]
assert _st2.ble_service_data(_adv) == ["FEF3:0102"] and _st2.ble_maker_data(_adv) == ["09C8:544E"]
_two = "0CFFC809544E31323334353637" * 2                                   # the same maker field twice
assert _st2.ble_maker_long(_two) == ["09C8:544E3132"] and _st2.ble_maker_text(_two) == ["09C8 TN#"]
_sp = "12FFC809" + "20202020" + "00" + "20202020" + "00" + "4142434431"   # two space-only runs, then text
assert _st2.ble_maker_text(_sp) == ["09C8 ABCD#"], _st2.ble_maker_text(_sp)
assert _st2.ble_maker_text("05FF4C001219") == [] and _st2.ble_maker_long("zz") == [] and _st2.ble_service_data("") == []
assert _st2.common_hint("Bluetooth maker text", "004C ABCD")[0] == "consumer"     # Apple: everywhere
# custom 128-bit Bluetooth services: kept for the finder; ones on the base UUID are 16-bit IDs
_u = bytes.fromhex("6E400001B5A3F393E0A9E50E24DCCA9E")[::-1].hex()            # Nordic UART service
_b = bytes.fromhex("0000FEF300001000800000805F9B34FB")[::-1].hex()            # FEF3 on the base UUID
assert _st2.ble_services128("1107" + _u) == ["6E400001-B5A3-F393-E0A9-E50E24DCCA9E"], _st2.ble_services128("1107" + _u)
assert _st2.ble_services128("1107" + _b) == [] and _st2.ble_services128("") == []
assert _st2.ble_services128("1321" + _u + "0102") == ["6E400001-B5A3-F393-E0A9-E50E24DCCA9E"]
# ... and listed as such: a 16-bit service sent in 128-bit form was in neither list
# (a second _BT_BASE, 16 bytes long, had replaced the 12 bytes ble_services compares)
assert len(_st2._BT_BASE) == 12
assert _st2.ble_services("1107" + _b) == [0xFEF3] == _st2.ble_services("0303F3FE"), _st2.ble_services("1107" + _b)
assert _st2.ble_services("1107FB349B5F80000080001000006DFE0000") == [0xFE6D]
assert _st2.ble_services128("1107FB349B5F80000080001000006DFE0000") == []
assert _st2.ble_services("1321" + _b + "0102") == [0xFEF3] and _st2.ble_services("1107" + _u) == []
# Bluetooth members' 16-bit service IDs, named in the finder
with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as _vd:
    os.makedirs(os.path.join(_vd, "vendors"))
    open(os.path.join(_vd, "vendors", "member_uuids.yaml"), "w").write(
        "uuids:\n - uuid: 0xFDF7\n   name: HP Inc.\n - uuid: 0xFE04\n   name: \"Motorola Solutions, Inc.\"\n"
        " - uuid: 0xFE05\n   name: 'O''Brien Ltd'\n")
    open(os.path.join(_vd, "vendors", "company_identifiers.yaml"), "w").write(
        "company_identifiers:\n  - value: 0x09C8\n    name: 'XUNTONG'\n")
    from vendors import Vendors as _V
    _v = _V(_vd, log=lambda *a: None); _v.load()
    assert (_v.for_svc("FDF7"), _v.for_svc("fe04"), _v.for_svc("FE05"), _v.for_svc("5A02")) == \
           ("HP Inc.", "Motorola Solutions, Inc.", "O'Brien Ltd", ""), _v.svc
    assert _v.for_cid("09C8") == "XUNTONG"
print("finder hints: consumer / car, police names never consumer")


# Review-server speed-ups keep the same answers: the grid finds every place /
# police spot the brute-force search did, @cached computes once for callers
# asking at the same time, and one "nothing there" press does not cancel a
# police unit confirmed more often than that.
import random as _rnd
_rnd.seed(7)
for _lat0 in (0.0, 40.0, 64.0, -45.0):
    _pts = [(_lat0 + _rnd.uniform(-0.05, 0.05), -75 + _rnd.uniform(-0.05, 0.05)) for _ in range(1500)]
    _pts += _pts[:300]                                   # repeats (lines sharing their mark's position)
    _brute, _gridded, _g = [], [], _st._Grid(500, max(abs(p[0]) for p in _pts))
    for la, lo in _pts:
        if all(_st.dist_m(la, lo, q[0], q[1]) > 500 for q in _brute):
            _brute.append((la, lo))
        if all(_st.dist_m(la, lo, q[0], q[1]) > 500 for q in _g.near(la, lo)):
            _gridded.append((la, lo)); _g.add(la, lo)
    assert _brute == _gridded, (_lat0, len(_brute), len(_gridded))
    for la, lo in _pts[:200]:                            # nearest within 500 m: the same
        _b = min((d for d in (_st.dist_m(la, lo, q[0], q[1]) for q in _brute) if d <= 500), default=None)
        _n = min((d for d in (_st.dist_m(la, lo, q[0], q[1]) for q in _g.near(la, lo)) if d <= 500), default=None)
        assert _b == _n, (_lat0, _b, _n)


class _SlowStore:
    def __init__(self):
        self._gen, self._cache, self._inflight, self._cache_lock, self.calls = 0, {}, {}, threading.Lock(), 0
        self.vendors = None

    @_st.cached
    def slow(self):
        self.calls += 1
        time.sleep(0.3)
        return {"n": self.calls}


import time
_ss = _SlowStore()
_res = []
_ths = [threading.Thread(target=lambda: _res.append(_ss.slow())) for _ in range(6)]
[t.start() for t in _ths]; [t.join() for t in _ths]
assert _ss.calls == 1 and all(r == {"n": 1} for r in _res), (_ss.calls, _res)
_ss._gen += 1
assert _ss.slow() == {"n": 2}


class _FailStore(_SlowStore):
    @_st.cached
    def boom(self):
        self.calls += 1
        raise ValueError("no")


_fs = _FailStore()
for _ in range(2):                                       # an error leaves nothing stuck "in flight"
    try:
        _fs.boom()
    except ValueError:
        pass
assert _fs.calls == 2 and not _fs._inflight

with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as d:
    os.environ["AIRWATCH_DB"] = os.path.join(d, "veto.db")
    day = os.path.join(d, "2026-12-01")
    os.makedirs(day)
    _u = "00:30:44:67:00:07"
    _lines = []
    # confirmed twice (two drives), "nothing there" once (it was on the EARLIER lines of
    # another press, and once alerting at one): still a unit; a second "nothing" press: not
    for _drv, _saw, _kind in ((50, "POLICE", "ALERT"), (51, "POLICE", "ALERT"), (52, "NOTHING", "EARLIER"),
                              (53, "NOTHING", "ALERT")):
        _lines.append(f'#MARK drive={_drv} mark=1 saw={_saw} type=DURING_ALERT uptime=600s heard=1 obs_dropped=0 '
                      f'time=2026-12-0{_drv - 49}T17:30:26Z lat=40.50000 lon=-75.50000 mph=0 alerting=LOW '
                      f'lead="Cradlepoint R1900"\n{_kind} {_u} tier=LOW src=WIFI rssi=-61 ch=6 ago=500ms seen=9 '
                      f'in_range_for=40s beeped=yes label="Cradlepoint R1900" ssid="R1900-007" best=-61 why=[PRF_LO|]\n')
    with open(os.path.join(day, "1_drive50_marks.log"), "w") as f:
        f.write("".join(_lines))
    with open(os.path.join(day, "2_drive50_alerts.log"), "w") as f:
        for _drv, _lat in ((50, 40.50000), (51, 40.58000)):
            f.write(f'A drive={_drv} up=600 time=2026-12-0{_drv - 49}T17:30:00Z tier=LOW src=WIFI mac={_u} best=-60 ch=6 '
                    f'dur=40 seen=9 label="Cradlepoint R1900" ssid="R1900-007" at={_lat:.5f},-75.50000 mph=20 why=[PRF_LO|]\n')
    s9 = Store(d, Vendors(d, log=lambda *a: None), log=lambda *a: None)
    s9.ingest_all()
    assert [u["mac"] for u in s9.known_units()] == [_u], s9.known_units()
    with open(os.path.join(day, "3_drive54_marks.log"), "w") as f:
        f.write(_lines[3].replace("drive=53", "drive=54").replace("2026-12-04", "2026-12-05"))
    s9.ingest_all()
    assert s9.known_units() == [], s9.known_units()
    del os.environ["AIRWATCH_DB"]
print("review server: grid = brute force, one computation per key, nothing-there weighed against confirmations")
# "Nothing there" is about what was alerting at the press: an alert that had ended
# before it (EARLIER: a camera passed a mile back) is no false alarm, on the
# Scorecard or under "Alerted on 2+ drives". It still counts for a police press.
with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as d:
    os.environ["AIRWATCH_DB"] = os.path.join(d, "ended.db")
    day = os.path.join(d, "2026-12-01")
    os.makedirs(day)
    _C, _A = "00:30:44:68:00:01", "00:25:DF:68:00:02"
    _lab = {_C: "Cradlepoint R1900", _A: "Axon Fleet/Body"}
    _marks, _als = [], []
    for _drv, _saw in ((60, "NOTHING"), (61, "NOTHING"), (62, "POLICE")):
        _marks.append(f'#MARK drive={_drv} mark=1 saw={_saw} type=DURING_ALERT uptime=600s heard=2 obs_dropped=0 '
                      f'time=2026-12-0{_drv - 59}T17:30:00Z lat=40.50000 lon=-75.50000 mph=30 alerting=LOW '
                      f'lead="{_lab[_C]}"\n')
        for _k, _m, _ago in (("ALERT", _C, 500), ("EARLIER", _A, 80000)):
            _marks.append(f'{_k} {_m} tier=LOW src=WIFI rssi=-61 ch=6 ago={_ago}ms seen=9 in_range_for=40s '
                          f'beeped=yes shown=yes label="{_lab[_m]}" best=-61 why=[PRF_LO|]\n')
            _als.append(f'A drive={_drv} up=500 time=2026-12-0{_drv - 59}T17:28:00Z tier=LOW src=WIFI mac={_m} best=-60 '
                        f'ch=6 dur=40 seen=9 label="{_lab[_m]}" why=[PRF_LO|]\n')
    with open(os.path.join(day, "1_drive60_marks.log"), "w") as f:
        f.write("".join(_marks))
    with open(os.path.join(day, "2_drive60_alerts.log"), "w") as f:
        f.write("".join(_als))
    se = Store(d, Vendors(d, log=lambda *a: None), log=lambda *a: None)
    se.ingest_all()
    _sc = {r["label"]: (r["confirmed"], r["false"], r["hit_presses"], r["false_presses"], r["hit_rate"]) for r in se.scorecard()}
    assert _sc == {_lab[_C]: (1, 2, 1, 2, 33), _lab[_A]: (1, 0, 1, 0, 100)}, _sc
    _rp = {e["mac"]: ([p["said"] for p in e["drives"]], e["confirmed"], e["false"]) for e in se.repeat()["alerting"]}
    assert _rp == {_C: (["false", "false", "hit"], 1, 2), _A: (["none", "none", "hit"], 1, 0)}, _rp
    del os.environ["AIRWATCH_DB"]
print("review server: an alert that had ended before a nothing-there press is not a false alarm")
# The board's own Repeat offenders list, the same rule: a device that had ended before
# every press has nothing said about it, so it is not put up for the quiet list.
if shutil.which("node"):
    _js = r"""
const src=require("fs").readFileSync(process.argv[1],"utf8");
const a=src.indexOf("const isPolice=k=>"),b=src.indexOf("// ---- devices ----",a);
const el=(t,c,x)=>({textContent:x||"",kids:[],append(...k){this.kids.push(...k)}});
const nodes={};const $=s=>nodes[s]||(nodes[s]=el());
const KINDS={false:["False","f"],hit:["Hit","h"]};const kindOf=m=>m.k;
const C="ALERT 00:30:44:68:00:01 tier=LOW",A="EARLIER 00:25:DF:68:00:02 tier=LOW";
const MARKS=[{id:"60-1",k:"false",lines:[C,A]},{id:"61-1",k:"false",lines:[C,A]}];
eval(src.slice(a,b)+";repeats()");
for(const r of $("#repA").kids){const [d,,y]=r.kids;
  console.log(d.kids[1].textContent.split(" ")[0]+" "+y.kids.filter(k=>k.kids).map(k=>k.textContent).join()+"/"+d.kids[2].textContent)}
"""
    _o = subprocess.run(["node", "-e", _js, "--", os.path.join(_root, "airwatch_v2", "airwatch_v2.ino")],
                        capture_output=True, text=True, timeout=30)
    assert _o.stdout.splitlines() == ["00:30:44:68:00:01 False 2/Never with police: likely fixed. Quiet-list candidate.",
                                      "00:25:DF:68:00:02 /Had ended before each press."], (_o.stdout, _o.stderr[-600:])
# Quiet rows the old firmware labelled "Cradlepoint E-series": they get the
# device's own label back (from its alerts that were not quiet, and from mark
# lines), also when that label arrives in a later upload; a real E-series
# factory name with nothing better keeps it; the raw text is left alone.
with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as d:
    os.environ["AIRWATCH_DB"] = os.path.join(d, "ql.db")
    day = os.path.join(d, "2026-12-20")
    os.makedirs(day)
    _pep, _va, _e110 = "A8:C0:EA:00:00:01", "E8:26:89:00:00:01", "00:30:44:00:01:10"
    with open(os.path.join(day, "1_drive60_alerts.log"), "w") as f:
        f.write(f'A drive=60 up=100 time=2026-12-20T12:00:00Z tier=LOW src=WIFI mac={_pep} best=-70 ch=1 dur=3 seen=3 '
                f'label="Pepwave Router" why=[PRF_LO|]\n'
                f'A drive=60 up=200 time=2026-12-20T12:10:00Z tier=QUIET src=WIFI mac={_pep} best=-70 ch=1 dur=3 seen=3 '
                f'label="Cradlepoint E-series" why=[PRF_LO|ECHO|DATA]\n'
                f'A drive=60 up=300 time=2026-12-20T12:20:00Z tier=QUIET src=WIFI mac={_va} best=-80 ch=11 dur=1 seen=2 '
                f'label="Cradlepoint E-series" ssid="Virginia_Hotspot" why=[SSID_LO|]\n'
                f'A drive=60 up=400 time=2026-12-20T12:30:00Z tier=QUIET src=WIFI mac={_e110} best=-80 ch=6 dur=1 seen=2 '
                f'label="Cradlepoint E-series" ssid="E110-110" why=[PRF_LO|]\n')
    sq = Store(d, Vendors(d, log=lambda *a: None), log=lambda *a: None)
    sq.ingest_all()
    _lab = {(a["mac"], a["tier"]): a["label"] for a in sq.journal()["alerts"]}
    assert _lab[(_pep, "QUIET")] == "Pepwave Router", _lab
    assert _lab[(_va, "QUIET")] == "Cradlepoint E-series" and _lab[(_e110, "QUIET")] == "Cradlepoint E-series", _lab
    with open(os.path.join(day, "2_drive61_alerts.log"), "w") as f:     # the state network's own label, later
        f.write(f'A drive=61 up=100 time=2026-12-21T12:00:00Z tier=LOW src=WIFI mac={_va} best=-75 ch=11 dur=3 seen=3 '
                f'label="VA State Hotspot" ssid="Virginia_Hotspot" why=[SSID_LO|]\n')
    sq.ingest_all()
    _al = sq.journal()["alerts"]
    _lab = {(a["mac"], a["tier"]): a["label"] for a in _al}
    assert _lab[(_va, "QUIET")] == "VA State Hotspot" and _lab[(_e110, "QUIET")] == "Cradlepoint E-series", _lab
    # newer firmware: the real label, and quiet= says why (parsed without complaint)
    assert logparse.parse_alerts('A drive=62 up=1 tier=QUIET src=WIFI mac=00:30:44:00:00:09 label="Cradlepoint GW" '
                                 'quiet=router why=[PRF_LO|]')[0]["label"] == "Cradlepoint GW"
    del os.environ["AIRWATCH_DB"]
print("quiet labels: old placeholder rows get the device's own label back")
# Automatic quiet for a home cable modem matched only on its "Motorola" WPS:
# only when it is certainly a Surfboard gateway (factory name, consumer modem
# maker, WPS the only evidence) and passes the same tests as a router.
with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as d:
    os.environ["AIRWATCH_DB"] = os.path.join(d, "cm.db")
    day = os.path.join(d, "2026-12-10")
    os.makedirs(day)
    _ok, _addr, _name, _maker = "1C:49:7B:00:00:01", "1C:49:7B:00:00:21", "1C:49:7B:00:00:41", "00:11:22:00:00:61"
    _cm = [(_ok, "SBG6700AC-CBA9A", "[WPS_LO|]", 40.70), (_addr, "SBG6700AC-11111", "[PRF_LO|WPS_LO|]", 40.75),
           (_name, "Smith Family", "[WPS_LO|]", 40.80), (_maker, "SBG6900AC-AD08A", "[WPS_LO|]", 40.85)]
    with open(os.path.join(day, "1_drive70_alerts.log"), "w") as f:
        for drive, date in ((70, "2026-12-10"), (71, "2026-12-11"), (72, "2026-12-12")):
            for mac, ssid, why, lat in _cm:
                f.write(f'A drive={drive} up=100 time={date}T12:00:00Z tier=LOW src=WIFI mac={mac} best=-70 ch=6 dur=3 '
                        f'seen=3 label="Motorola Device HW" ssid="{ssid}" wps="Motorola" at={lat:.5f},-75.40000 mph=30 '
                        f'why={why}\n')
    # A line that was cut says nothing about what it lost: the modem with one cut before its
    # why= is still quiet (a missing why= read as "none" kept it alerting for good). One whose
    # cut why= began with its address is not: that much it did say.
    _cutw = "1C:49:7B:00:00:81"
    with open(os.path.join(day, "2_drive73_alerts.log"), "w") as f:
        for drive, date in ((70, "2026-12-10"), (71, "2026-12-11"), (72, "2026-12-12")):
            f.write(f'A drive={drive} up=100 time={date}T12:00:00Z tier=LOW src=WIFI mac={_cutw} best=-70 ch=6 dur=3 '
                    f'seen=3 label="Motorola Device HW" ssid="SBG6700AC-22222" wps="Motorola" at=40.90000,-75.40000 mph=30 '
                    f'why=[WPS_LO|]\n')
        for mac, lat, end in ((_ok, 40.70, ""), (_cutw, 40.90, " mph=30 why=[PRF_LO|WP")):
            f.write(f'A drive=73 up=100 time=2026-12-13T12:00:00Z tier=LOW src=WIFI mac={mac} best=-70 ch=6 dur=3 '
                    f'seen=3 label="Motorola Device HW" ssid="SBG6700AC-CBA9A" wps="Motorola" at={lat:.5f},-75.40000{end}\n')
    sc = Store(d, Vendors(d, log=lambda *a: None), log=lambda *a: None)
    sc.vendors.for_mac = lambda m: "Some Radio Maker" if m.upper() == _maker else "Gemtek Technology Co., Ltd."
    sc.ingest_all()
    assert [e["mac"] for e in sc.auto_quiet()] == [_ok], sc.auto_quiet()
    with sc.db() as c:
        c.execute("DELETE FROM alerts WHERE drive = 73 AND mac = ?", (_cutw,))
    sc = Store(d, Vendors(d, log=lambda *a: None), log=lambda *a: None)
    sc.vendors.for_mac = lambda m: "Some Radio Maker" if m.upper() == _maker else "Gemtek Technology Co., Ltd."
    assert [e["mac"] for e in sc.auto_quiet()] == [_ok, _cutw], sc.auto_quiet()     # (it was that cut line alone)
    del os.environ["AIRWATCH_DB"]
print("automatic quiet: certain Surfboard cable modems only")

# Nothing automatic silences what it should not. A router that was not heard on
# most drives past its spot (seen only in the full record) is not quieted; one
# that left its spot with the car is not; a network you confirmed as police at
# its spot is not an "LE site"; and a router the board silenced as Fire/EMS
# mid-alert (the journal says ended=fleet) never becomes a known police unit.
def _ws_alert(drive, mac, lat=37.5, label="Cradlepoint", ssid="IBR600-abc", why="SSID_LO", extra=""):
    return (f'A drive={drive} up=300 time=2026-12-{drive:02d}T15:00:00Z tier=LOW src=WIFI mac={mac} best=-60 ch=6 dur=10 '
            f'seen=9 label="{label}" ssid="{ssid}" at={lat:.5f},-77.50000 mph=30{extra} why=[{why}|]\n')
def _ws_store(d, files):
    day = os.path.join(d, "2026-12-01")
    os.makedirs(day, exist_ok=True)
    for i, (kind, text) in enumerate(files):
        with open(os.path.join(day, f"{i:06d}_drive1_{kind}.log"), "w") as f:
            f.write(text)
    st = Store(d, Vendors(d, log=lambda *a: None), log=lambda *a: None)
    st.ingest_all()
    return st
_R = "00:30:44:11:22:33"
with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as d:
    os.environ["AIRWATCH_DB"] = os.path.join(d, "ws1.db")
    _files = [("alerts", _ws_alert(n, _R)) for n in (1, 2, 3)]
    _st = _ws_store(d, _files)
    assert [e["mac"] for e in _st.auto_quiet()] == [_R]                 # heard on every drive past it: quiet
    del os.environ["AIRWATCH_DB"]
with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as d:
    os.environ["AIRWATCH_DB"] = os.path.join(d, "ws2.db")
    for n in range(4, 14):          # ten more drives past the spot that did not hear it; their samples fell 2 km on
        _files.append(("seen", f'#SEEN drive={n} n=1 uptime=400s lines=2 total=2 lost=0\n' + "".join(
            f'WIFI 10:00:00:00:{n:02X}:{i:02X} frames=B ch=6 rssi=-70 secs=3 start={280 + i}s dur=5s best_at={282 + i}s '
            f'at=37.{50000 + 40 * i:05d},-77.50000 mph=30\n' for i in range(2))))
        _files.append(("samples", f'#SAMPLE drive={n} n=1 type=NO_ALERT uptime=400s heard=0 time=2026-12-{n:02d}T15:06:40Z '
                                  'lat=37.52000 lon=-77.50000 mph=30\n'))
    _st = _ws_store(d, _files)
    assert _st.auto_quiet() == [], _st.auto_quiet()                     # 3 of 13 passes: not "always there"
    del os.environ["AIRWATCH_DB"]
with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as d:
    os.environ["AIRWATCH_DB"] = os.path.join(d, "ws3.db")
    _st = _ws_store(d, [("alerts", _ws_alert(n, _R)) for n in (1, 2, 3)] + [("alerts", _ws_alert(
        4, _R, extra=" from=37.50000,-77.50000 to=37.54500,-77.50000 moved=5000"))])
    assert _st.auto_quiet() == [], _st.auto_quiet()                     # it came along for 5 km: not a fixed router
    del os.environ["AIRWATCH_DB"]
with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as d:
    # ... and still not after a long history: the Moves tab shows 300 rows, and the rule read
    # that cut list. With 320 other vehicles' routers met along the road before it, the one
    # that left its spot once (two places: the first to fall off) was quieted as fixed.
    os.environ["AIRWATCH_DB"] = os.path.join(d, "ws3b.db")
    _road = "".join(_ws_alert(1, f"00:0A:E4:A0:{i >> 8:02X}:{i & 255:02X}", lat=38 + i * 0.01,
                              extra=f" from={37.989 + i * 0.01:.5f},-77.50000 to={38.011 + i * 0.01:.5f},-77.50000 moved=2400")
                    for i in range(320))
    # (and one more that went by on one drive, heard at three places like those 320: the
    # journal's note on it is not read from the cut list either)
    _M = "00:0A:E4:B0:00:01"
    _st = _ws_store(d, [("alerts", _road)] + [("alerts", _ws_alert(n, _R)) for n in (1, 2, 3)] + [("alerts", _ws_alert(
        4, _R, extra=" from=37.50000,-77.50000 to=37.54500,-77.50000 moved=5000")), ("alerts", _ws_alert(
        5, _M, lat=36.5, extra=" from=36.48900,-77.50000 to=36.51100,-77.50000 moved=2400"))])
    assert len(_st._all_moves()) == 322 and len(_st.moves(min_places=2)) == _st2.MOVES_SHOWN == 300
    assert len(_st.moves(min_places=3)) == 300 and _M not in {m["mac"] for m in _st.moves(min_places=3)}
    _sm = next(a["summary"] for a in _st.journal()["alerts"] if a["mac"] == _M)
    assert (_sm["where"], _sm["where_note"][:20]) == ("moves", "heard in 3 places, w"), _sm
    assert _R not in {m["mac"] for m in _st.moves(min_places=2)}        # off the page's list ...
    assert _R in _st._movers() and _st.auto_quiet() == [], _st.auto_quiet()   # ... and still a mover to the rules
    assert _st.device(_R)["moves"]["with_you"]                         # and its own page still says it moved
    del os.environ["AIRWATCH_DB"]
# Near a place police were seen: quieted only when heard there on 10+ passes and it
# (or its other radio) was never what alerted at a police press.
def _ws_police(n, alerting_mac, heard_mac):
    return (f'#MARK drive={n} mark=1 saw=POLICE type=DURING_ALERT uptime=305s heard=2 lat=37.50010 lon=-77.50000 mph=20 '
            f'time=2026-12-{n:02d}T15:00:05Z alerting=LOW lead="Cradlepoint"\n'
            f'ALERT {alerting_mac} tier=LOW src=WIFI rssi=-60 ch=6 ago=500ms seen=9 in_range_for=20s beeped=yes '
            f'label="Cradlepoint" best=-60 why=[PRF_LO|]\n'
            f'WIFI {heard_mac} frames=B ch=6 rssi=-70 secs=5 ago=300ms first=9000ms\n')
for _case, _drives, _alerting, _want in (("12 passes, a cruiser beside it", 12, "00:30:44:99:99:99", [_R]),
                                          ("its 5 GHz radio heard near the press once", 12, "00:30:44:99:99:99", [_R]),
                                          ("3 passes only", 3, "00:30:44:99:99:99", []),
                                          ("it was the alert", 12, _R, []),
                                          ("its other radio was the alert", 12, "00:30:44:11:22:34", [])):
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as d:
        os.environ["AIRWATCH_DB"] = os.path.join(d, "wsp.db")
        _extra = ([("alerts", _ws_alert(21, "00:30:44:11:22:34", ssid="IBR600-abc-5G"))]
                  if _case.startswith("its 5 GHz radio heard") else [])
        _st = _ws_store(d, [("alerts", _ws_alert(n, _R)) for n in range(1, _drives + 1)]
                        + [("marks", _ws_police(20, _alerting, _R))] + _extra)
        assert [e["mac"] for e in _st.auto_quiet()] == _want, (_case, _st.auto_quiet())
        del os.environ["AIRWATCH_DB"]
# Place: a house router beside a spot where police sit is heard at every sighting there, and
# on the drives past it without police: not a candidate. A device that is only there when police
# are counts, though it never moves with us (a cruiser running radar).
def _pl_snap(n, saw, lat, lines, up=300):
    kind = "SAMPLE" if saw is None else "MARK"
    head = (f"#SAMPLE drive={n} n=1 type=NO_ALERT " if saw is None else f"#MARK drive={n} mark=1 saw={saw} type=NO_ALERT ")
    return (kind.lower() + "s", head + f"uptime={up}s heard=2 time=2026-12-{n:02d}T15:00:00Z lat={lat:.5f} lon=-77.50000 "
            f"mph=60 alerting=NONE\n" + "".join(
                f'WIFI {mac} frames=B ch=6 rssi=-70 secs=3 ago=300ms first=3000ms ssid="{ssid}"\n' for mac, ssid in lines))
with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as d:
    os.environ["AIRWATCH_DB"] = os.path.join(d, "place.db")
    _H, _far = ("10:00:00:00:00:01", "HouseNet"), 37.9
    _st = _ws_store(d, [
        _pl_snap(1, "POLICE", 37.5, [_H, ("20:00:00:00:00:01", "RadarCar")]),
        _pl_snap(2, "POLICE", 37.5, [_H]),
        _pl_snap(3, "POLICE", 37.6, [("20:00:00:00:00:02", "RadarCar")]),
        _pl_snap(4, "POLICE", 37.7, [("20:00:00:00:00:03", "RadarCar")]),
        _pl_snap(5, None, 37.5005, [_H]), _pl_snap(6, None, 37.5005, [_H]),
        _pl_snap(7, None, 37.6005, [("30:00:00:00:00:01", "Other")])]
        + [_pl_snap(n, None, _far, [("30:00:00:00:00:01", "Other")]) for n in range(8, 20)])
    _c = {c["value"]: c for c in _st.finder()["candidates"] if c["type"] == "Network name"}
    assert (_c["HouseNet"]["own_places"], _c["HouseNet"]["places"], _c["HouseNet"]["score"]) == (0, 1, 0), _c["HouseNet"]
    assert (_c["HouseNet"]["here_hits"], _c["HouseNet"]["here_of"]) == (2, 2), _c["HouseNet"]
    assert (_c["RadarCar"]["own_places"], _c["RadarCar"]["places_of"]) == (3, 3) and _c["RadarCar"]["score"] > 3, _c["RadarCar"]
    _p = _st.backtest("Network name", "HouseNet")["places"]
    assert _p == {"of": 3, "matched": 1, "own": 0, "here": 2, "here_of": 2}, _p
    _p = _st.backtest("Network name", "RadarCar")["places"]
    assert _p == {"of": 3, "matched": 3, "own": 3, "here": 0, "here_of": 3}, _p
    # a car driving along with us through three sightings on one drive is one, not three
    os.environ["AIRWATCH_DB"] = os.path.join(d, "place3.db")
    _st = _ws_store(os.path.join(d, "three"), [("marks", "".join(
        _pl_snap(1, "POLICE", 37.5 + 0.1 * i, [("40:00:00:00:00:01", "NextLane")], up=300 + 600 * i)[1].replace(
            "mark=1", f"mark={i + 1}") for i in range(3)))])
    _p = _st.backtest("Network name", "NextLane")
    assert _p["police"]["matched"] == 3 and (_p["places"]["matched"], _p["places"]["own"]) == (3, 1), _p
    # heard passing the spot later on a full-record drive only: still part of the place
    os.environ["AIRWATCH_DB"] = os.path.join(d, "place2.db")
    d2 = os.path.join(d, "two")
    _st = _ws_store(d2, [_pl_snap(1, "POLICE", 37.5, [_H]), ("seen", "#SEEN drive=2 n=1 uptime=400s lines=1 total=1 lost=0\n"
        "WIFI 10:00:00:00:00:01 frames=B ch=6 rssi=-70 secs=3 start=280s dur=5s best_at=282s at=37.50050,-77.50000 mph=30\n")])
    assert _st.backtest("Network name", "HouseNet")["places"]["own"] == 0
    # A cruiser still parked there when you come back the same way 20 minutes later, no second
    # press: that sample made it "there without police", part of the place, and three sightings
    # at three places scored 0. Hearing it again on the press's own drive says nothing ...
    for _back in (False, True):
        os.environ["AIRWATCH_DB"] = os.path.join(d, f"place4{_back}.db")
        _fl = []
        for n in (1, 2, 3):
            _cop = (f"00:0B:A5:00:00:0{n}", f"UNIT-{n}{n}{n}")
            _fl.append(_pl_snap(n, "POLICE", 37.5 + n * 0.1, [_cop], up=600))
            if _back:
                _fl.append(_pl_snap(n, None, 37.5 + n * 0.1, [_cop], up=1800))
            _fl.append(("samples", "".join(_pl_snap(n, None, 38.5 + k * 0.1 + n * 0.01, [(f"10:00:00:00:0{n}:0{k}", "Other")],
                                                    up=2400 + 180 * k)[1].replace(" n=1 ", f" n={2 + k} ") for k in range(3))))
        _st = _ws_store(os.path.join(d, f"four{_back}"), _fl)
        _c = next(c for c in _st.finder()["candidates"] if c["type"] == "Name pattern" and c["value"] == "UNIT-###")
        assert (_c["own_places"], _c["places"], _c["here_hits"], _c["here_of"]) == (3, 3, 0, 0) and _c["score"] > 10, (_back, _c)
        _p = _st.backtest("Name pattern", "UNIT-###")["places"]
        assert _p == {"of": 3, "matched": 3, "own": 3, "here": 0, "here_of": 0}, (_back, _p)
    # ... but a "nothing there" press on the way back does (there you looked), and so does another drive
    for _n, (_more, _own) in enumerate(((_pl_snap(1, "NOTHING", 37.5, [_H], up=1800)[1].replace("mark=1", "mark=2"), 0),
                                        (_pl_snap(1, None, 37.5, [_H], up=1800)[1], 1))):
        os.environ["AIRWATCH_DB"] = os.path.join(d, f"place5{_n}.db")
        _st = _ws_store(os.path.join(d, f"five{_n}"), [_pl_snap(1, "POLICE", 37.5, [_H], up=600), ("marks", _more)])
        assert _st.backtest("Network name", "HouseNet")["places"]["own"] == _own, (_n, _st.backtest("Network name", "HouseNet"))
    # The way back in the full record instead of a sample: a stay 20 minutes after the press. On
    # the press's own drive it says nothing; the same stay on another drive makes it part of the place.
    for _n, _own in ((1, 1), (2, 0)):
        os.environ["AIRWATCH_DB"] = os.path.join(d, f"place6{_n}.db")
        _st = _ws_store(os.path.join(d, f"six{_n}"), [_pl_snap(1, "POLICE", 37.5, [_H], up=600), (
            "seen", f"#SEEN drive={_n} n=1 uptime=1900s lines=1 total=1 lost=0\nWIFI {_H[0]} frames=B ch=6 rssi=-70 secs=3 "
                    "start=1800s dur=5s best_at=1802s at=37.50000,-77.50000 mph=30\n")])
        assert _st.backtest("Network name", "HouseNet")["places"]["own"] == _own, (_n, _st.backtest("Network name", "HouseNet"))
    # The same cruiser at the same speed trap on drives 1 and 2, a press on each, and passed again
    # on the way back on each. Each drive's return pass was "another drive" for the other's press,
    # so the trap was a place with nothing heard there without police whose device was part of it.
    for _back in ((), (1,), (1, 2)):
        os.environ["AIRWATCH_DB"] = os.path.join(d, f"place7{len(_back)}.db")
        _fl = []
        for n, _lat, _unit in ((1, 37.6, 1), (2, 37.6, 1), (3, 37.7, 3), (4, 37.8, 4)):
            _cop = (f"00:0B:A5:00:00:0{_unit}", f"UNIT-{_unit}{_unit}{_unit}")
            _fl.append(_pl_snap(n, "POLICE", _lat, [_cop], up=600))
            if n in _back:
                _fl.append(_pl_snap(n, None, _lat, [_cop], up=1800))
            _fl.append(("samples", "".join(_pl_snap(n, None, 38.5 + k * 0.1 + n * 0.01, [(f"10:00:00:00:0{n}:0{k}", "Other")],
                                                    up=2400 + 180 * k)[1].replace(" n=1 ", f" n={2 + k} ") for k in range(3))))
        _st = _ws_store(os.path.join(d, f"seven{len(_back)}"), _fl)
        _c = next(c for c in _st.finder()["candidates"] if c["type"] == "Name pattern" and c["value"] == "UNIT-###")
        assert (_c["own_places"], _c["places"], _c["here_hits"], _c["here_of"]) == (3, 3, 0, 0) and _c["score"] > 10, (_back, _c)
        _p = _st.backtest("Name pattern", "UNIT-###")["places"]
        assert _p == {"of": 3, "matched": 3, "own": 3, "here": 0, "here_of": 0}, (_back, _p)
    del os.environ["AIRWATCH_DB"]
print("place: a router that is always there is not a candidate; a parked cruiser is, also when passed again on the way back, "
      "on one drive or on two at the same spot")
_V = "00:0A:0B:11:22:33"
def _ws_press(n, mac, label, ssid, why, kind="ALERT"):
    return (f'#MARK drive={n} mark=1 saw=POLICE type=DURING_ALERT uptime=305s heard=0 lat=37.50010 lon=-77.50000 mph=60 '
            f'time=2026-12-{n:02d}T15:00:05Z alerting=LOW lead="{label}"\n'
            f'{kind} {mac} tier=LOW src=WIFI rssi=-60 ch=6 ago=100ms seen=9 in_range_for=5s beeped=yes label="{label}" '
            f'ssid="{ssid}" best=-60 at=37.50000,-77.50000 mph=60 why=[{why}|]\n')
with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as d:
    os.environ["AIRWATCH_DB"] = os.path.join(d, "ws4.db")
    _site = [("alerts", _ws_alert(n, _V, label="State Police", ssid="VSP-417")) for n in (1, 2, 3)]
    _st = _ws_store(d, _site)
    assert [e["mac"] for e in _st.le_sites()] == [_V]                   # always there, name only: a site
    del os.environ["AIRWATCH_DB"]
with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as d:
    os.environ["AIRWATCH_DB"] = os.path.join(d, "ws5.db")
    # police pressed nearby while it had ended (EARLIER): police near a police site is expected, still a site
    _st = _ws_store(d, _site + [("marks", _ws_press(1, _V, "State Police", "VSP-417", "SSID_LO", kind="EARLIER"))])
    assert [e["mac"] for e in _st.le_sites()] == [_V]
    del os.environ["AIRWATCH_DB"]
with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as d:
    os.environ["AIRWATCH_DB"] = os.path.join(d, "ws6.db")
    # the only thing alerting when "police" was pressed: that was the patrol car
    _st = _ws_store(d, _site + [("marks", _ws_press(1, _V, "State Police", "VSP-417", "SSID_LO"))])
    assert _st.le_sites() == [], _st.le_sites()
    del os.environ["AIRWATCH_DB"]
# The same patrol car with a hotspot on two bands: two addresses under the lead, one vehicle.
# "Two under the lead, which was police can't be told" made neither of them the one that led,
# and both were listed as a site. And with only one radio alerting at the press, the other was
# listed: the board silences a site's other radios with it, so the one that led went quiet too.
_V5 = "00:0A:0B:11:22:34"
_site2 = _site + [("alerts", _ws_alert(n, _V5, label="State Police", ssid="VSP-417")) for n in (1, 2, 3)]
_press1 = _ws_press(1, _V, "State Police", "VSP-417", "SSID_LO")
for _case, _marks, _led in (("no press", "", set()), ("both radios at the press", _press1 + _press1.split("\n")[1].replace(_V, _V5) + "\n", {_V, _V5}),
                            ("one radio at the press", _press1, {_V})):
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as d:
        os.environ["AIRWATCH_DB"] = os.path.join(d, "ws6b.db")
        _st = _ws_store(d, _site2 + ([("marks", _marks)] if _marks else []))
        with _st.db() as c:
            assert _st._led_police(c) == _led, (_case, _st._led_police(c))
        assert [e["mac"] for e in _st.le_sites()] == ([] if _led else [_V, _V5]), (_case, _st.le_sites())
        del os.environ["AIRWATCH_DB"]
# The board applies a quiet entry, an LE site and a known unit to the listed address AND its
# other radios, so each rule has to be asked of the router. Asked of the one address, the radio
# beside it carried the entry: a router one radio of which came along for 5 km, was on the keep
# list, or was what alerted at a police press 11 km from its usual spot (journaled on that one
# drive, so not in fixed() at all) was still silenced at its spot, both radios.
_R5, _came = "00:30:44:11:22:34", " from=37.50000,-77.50000 to=37.54500,-77.50000 moved=5000"
assert _st2.mac_siblings(_R, _R5) and _st2._or_radio(_R, {_R5}) and _st2._or_radio(_R, {_R})
assert not _st2._or_radio(_R, {"00:30:44:11:22:53"}) and not _st2._or_radio(_R, ())
_lot = [("alerts", _ws_alert(n, m)) for n in (1, 2, 3) for m in (_R, _R5)]
_O6 = "00:30:44:99:99:97"          # some other router, no radio of _R
def _far_press(n, lines):          # a police press 11 km up the road from the lot
    return ("marks", f'#MARK drive={n} mark=1 saw=POLICE type=DURING_ALERT uptime=305s heard=1 lat=37.60010 lon=-77.50000 '
                     f'mph=20 time=2026-12-{n:02d}T15:00:05Z alerting=LOW lead="Cradlepoint"\n' + lines)
_al5 = (f'ALERT {_R5} tier=LOW src=WIFI rssi=-60 ch=36 ago=500ms seen=9 in_range_for=20s beeped=yes shown=yes '
        'label="Cradlepoint" ssid="IBR600-abc" best=-60 at=37.60000,-77.50000 mph=20 why=[SSID_LO|]\n')
_heard5 = f'WIFI {_R5} frames=B ch=36 rssi=-70 secs=5 ago=300ms first=9000ms ssid="IBR600-abc"\n'
for _case, _files, _keep, _want in (
        ("neither moved", _lot, (), [_R, _R5]),
        # (the one that stayed behind in the journal is heard at the lot on that drive as on the others)
        ("one radio came along", _lot + [("alerts", _ws_alert(4, _R, extra=_came) + _ws_alert(4, _R5))], (), []),
        ("the other one did", _lot + [("alerts", _ws_alert(4, _R5, extra=_came) + _ws_alert(4, _R))], (), []),
        ("one radio is kept alerting", _lot, (_R5.lower(),), []),
        ("only one radio at the lot", _lot[::2], (), [_R]),
        ("... its other radio kept, never heard", _lot[::2], (_R5,), []),
        # the 5 GHz radio is the alert at a police press far from the lot, on that drive only
        ("... its other radio led a far police press", _lot[::2] + [
            ("alerts", _ws_alert(4, _R5, lat=37.6)), _far_press(4, _al5 + _heard5)], (), []),
        # ... and the same with the router on 12 drives: with fewer than 10 passes the "too few
        # passes for a router heard at a press" rule below hides whether the press itself counts
        ("... on 12 drives, its other radio led a far police press", [("alerts", _ws_alert(n, _R)) for n in range(1, 13)] + [
            ("alerts", _ws_alert(13, _R5, lat=37.6)), _far_press(13, _al5 + _heard5)], (), []),
        ("... on 12 drives, an unrelated router led it", [("alerts", _ws_alert(n, _R)) for n in range(1, 13)] + [
            ("alerts", _ws_alert(13, _O6, lat=37.6)), _far_press(13, (_al5 + _heard5).replace(_R5, _O6))], (), [_R]),
        # its other radio alerted POLICE once, on one drive far away and with no press: it is in
        # no list of fixed routers, and the board would still silence it at the lot with this one
        ("... its other radio alerted POLICE once", _lot[::2] + [
            ("alerts", _ws_alert(4, _R5, lat=37.6).replace("tier=LOW", "tier=HIGH"))], (), []),
        ("... on 12 drives, the same", [("alerts", _ws_alert(n, _R)) for n in range(1, 13)] + [
            ("alerts", _ws_alert(13, _R5, lat=37.6).replace("tier=LOW", "tier=HIGH"))], (), []),
        ("... an unrelated router alerted POLICE once", _lot[::2] + [
            ("alerts", _ws_alert(4, _O6, lat=37.6).replace("tier=LOW", "tier=HIGH"))], (), [_R]),
        # ... or was merely heard there while something else alerted: the router was at a police
        # press, and three passes of its spot are too few to call it background (as for itself)
        ("... its other radio heard at a far police press", _lot[::2] + [
            _far_press(4, _al5.replace(_R5, "00:30:44:99:99:99") + _heard5)], (), []),
        ("... something else heard there", _lot[::2] + [
            _far_press(4, _al5.replace(_R5, "00:30:44:99:99:99") + _heard5.replace(_R5, "00:30:44:99:99:98"))], (), [_R])):
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as d:
        os.environ["AIRWATCH_DB"] = os.path.join(d, "ws6c.db")
        _st = _ws_store(d, _files)
        assert [e["mac"] for e in _st.auto_quiet(keep=_keep)] == _want, (_case, _st.auto_quiet(keep=_keep))
        del os.environ["AIRWATCH_DB"]
# The same for an LE site: an agency-named hotspot whose other radio was heard travelling is in a car
_came5 = _ws_alert(4, _V5, label="State Police", ssid="VSP-417", extra=_came)
_site4 = _site + [("alerts", _ws_alert(4, _V, label="State Police", ssid="VSP-417"))]
for _case, _files, _keep, _want in (("four drives, never seen moving", _site4, (), [_V]),
                                    ("its other radio came along", _site4 + [("alerts", _came5)], (), []),
                                    ("it came along itself", _site4 + [("alerts", _came5.replace(_V5, _V))], (), []),
                                    ("its other radio is kept alerting", _site, (_V5,), []),
                                    ("an unrelated address is kept", _site, ("00:0A:0B:11:22:53",), [_V])):
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as d:
        os.environ["AIRWATCH_DB"] = os.path.join(d, "ws6d.db")
        _st = _ws_store(d, _files)
        assert [e["mac"] for e in _st.le_sites(keep=_keep)] == _want, (_case, _st.le_sites(keep=_keep))
        del os.environ["AIRWATCH_DB"]
assert [sorted(g) for g in _st2._devices({_V5, "00:30:44:00:00:01", _V, "00:0A:0B:11:22:3A"})] == [
    [_V, _V5, "00:0A:0B:11:22:3A"], ["00:30:44:00:00:01"]]      # radios of one router, chained, are one device
with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as d:
    os.environ["AIRWATCH_DB"] = os.path.join(d, "ws7.db")
    _unit = [("marks", _ws_press(1, _R, "Cradlepoint GW", "", "PRF_LO")),
             ("alerts", _ws_alert(1, _R, label="Cradlepoint GW", ssid="", why="PRF_LO").replace(' ssid=""', ""))]
    _far = _ws_alert(2, _R, lat=37.52, label="Cradlepoint GW", ssid="", why="PRF_LO").replace(' ssid=""', "")
    _st = _ws_store(d, _unit + [("alerts", _far)])
    assert [u["mac"] for u in _st.known_units()] == [_R]                # led a police press, then a mile away: a unit
    del os.environ["AIRWATCH_DB"]
for _how in (" ended=fleet", ' ssid="HENRICOFIRE"'):                    # silenced mid-alert / broadcasts a fleet's name
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as d:
        os.environ["AIRWATCH_DB"] = os.path.join(d, "ws8.db")
        _st = _ws_store(d, _unit + [("alerts", _far.replace(" at=", _how + " at="))])
        assert _st.known_units() == [], (_how, _st.known_units())
        del os.environ["AIRWATCH_DB"]
# A device that searches for a fire department's network is the fire department's: the board
# logs its MAYBE as QUIET (quiet=fire), and it is no unit either (a unit is announced as POLICE,
# which lifts that silence). Unless it also searches for a police agency's network, as on the board.
def _fire_row(names="HenricoFire", quiet=" quiet=fire", mac=_R):
    _asked = f' asked="{names}"' if names else ""
    return ("alerts", _ws_alert(3, mac, lat=37.55, label="Govt laptop", ssid="", extra=_asked + quiet)
            .replace(' ssid=""', "").replace("tier=LOW", "tier=QUIET" if quiet else "tier=LOW"))
def _fire_seen(probes, mac=_R):
    return ("seen", "#SEEN drive=3 n=1 uptime=400s lines=1 total=1 lost=0\n"
            f'WIFI {mac} frames=P ch=6 rssi=-60 secs=3 start=100s dur=10s best_at=105s probes="{probes}"\n')
def _fire_line(field):
    return ("marks", "#MARK drive=3 mark=1 saw=AUTO uptime=305s heard=1 phone_shed=0 time=2026-12-03T15:00:05Z\n"
            f'WIFI {_R} frames=P ch=6 rssi=-60 {field} first=5000ms ago=100ms\n')
for _case, _more, _want in (
        ("silenced as a fire department's in the journal", [_fire_row()], []),
        ("the journal's quiet=fire alone", [_fire_row(names="")], []),
        ("it asked for HenricoFire (older journal row, no token)", [_fire_row(quiet="")], []),
        ("HenricoFire the second name it searched for, full record", [_fire_seen("govt|HenricoFire")], []),
        ("... in a mark's device line", [_fire_line('probes="govt|HenricoFire"')], []),
        ("... joined", [_fire_line('joined="HenricoFire"')], []),
        ("fire and a Sheriff's network: still a unit", [_fire_row(), _fire_seen("HenricoFire|Sheriff-Net")], [_R]),
        ("fire and State Police, asked in the journal", [_fire_row(), _fire_row("VSP-417", quiet="")], [_R]),
        ("a maker's name is no agency's", [_fire_row(), _fire_seen("IBR900-abc")], []),
        ("another radio of it is the fire laptop: its silence is its own", [_fire_row(mac="00:30:44:11:22:34")], [_R]),
        ("quiet=fire only inside a searched name", [_fire_row("x quiet=fire", quiet="")], [_R])):
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as d:
        os.environ["AIRWATCH_DB"] = os.path.join(d, "ws8a.db")
        _st = _ws_store(d, _unit + [("alerts", _far)] + _more)
        assert [u["mac"] for u in _st.known_units()] == _want, (_case, _st.known_units())
        del os.environ["AIRWATCH_DB"]
# Known units, per router as well. A patrol car's two radios under the lead are one device that
# led (they were two that "cannot be told apart", so a dual-band hotspot never became a unit from
# one press); two unrelated routers under it still cannot be told apart. And a router is no unit
# when another radio of it is on record as Fire/EMS, or on the forget list: the board announces
# a unit's other radios as POLICE with it. Here the engine's hidden 5 GHz radio led the press and
# its named 2.4 GHz radio was silenced as a fleet's on another drive.
_U, _U5, _O = "00:30:44:AA:00:10", "00:30:44:AA:00:11", "00:30:44:BB:77:01"
_U6, _U12 = "00:30:44:AA:00:16", "00:30:44:AA:00:1C"
assert _st2.mac_siblings(_U, _U6) and _st2.mac_siblings(_U6, _U12) and not _st2.mac_siblings(_U, _U12)
assert _st2._one_router({_U}) and _st2._one_router({_U, _U5}) and not _st2._one_router(())
assert not _st2._one_router({_U, _U6, _U12}) and not _st2._one_router({_U, _O}) and len(_st2._devices({_U, _U6, _U12})) == 1
assert _st2._radios(_U, {_U: 1, _U5: 2, _U12: 3, _O: 4}) == {_U, _U5} and _st2._radios(_U, ()) == set()
def _unit_files(macs, more="", nothing=()):
    _m = _ws_press(1, macs[0], "Cradlepoint GW", "", "PRF_LO")
    _line = _m.split("\n")[1]
    _m += "".join(_line.replace(macs[0], m) + "\n" for m in macs[1:])
    # "nothing there" pressed on later drives, with these alerting
    _no = [("marks", _m.split("\n")[0].replace("saw=POLICE", "saw=NOTHING").replace("drive=1 ", f"drive={n} ")
            .replace("-12-01T", f"-12-{n:02d}T") + "\n" + "".join(_line.replace(macs[0], m) + "\n" for m in ms))
           for n, ms in nothing]
    return _no + [("marks", _m), ("alerts", "".join(
        _ws_alert(n, m, lat=lat, label="Cradlepoint GW", ssid="", why="PRF_LO").replace(' ssid=""', "")
        for m in macs for n, lat in ((1, 37.5), (2, 37.52))) + more)]
_engine = _ws_alert(3, _U, lat=37.6, ssid="HENRICOFIRE-E12")
for _case, _files, _forget, _want in (
        ("one radio under the lead", _unit_files([_U5]), (), [_U5]),
        ("its two radios under the lead", _unit_files([_U, _U5]), (), [_U, _U5]),
        ("two unrelated routers under it", _unit_files([_U, _O]), (), []),
        ("two radios and an unrelated router", _unit_files([_U, _U5, _O]), (), []),
        # three routers of one batch, addresses 6 apart: each is "a radio of" the next and the
        # first is none of the third, so they are three cars, and which was police can't be told
        ("three routers of one batch under it", _unit_files([_U, _U6, _U12]), (), []),
        ("the two of them that are no radios of each other", _unit_files([_U, _U12]), (), []),
        # "nothing there" weighs against the router: pressed while only its 2.4 GHz radio was
        # alerting, as often as police was confirmed, and neither radio is a unit
        ("two radios, one alerting at a nothing-there press", _unit_files([_U, _U5], nothing=[(3, [_U])]), (), []),
        ("... at three of them", _unit_files([_U, _U5], nothing=[(3, [_U]), (4, [_U]), (5, [_U])]), (), []),
        ("... both at one", _unit_files([_U, _U5], nothing=[(3, [_U, _U5])]), (), []),
        ("an unrelated router alerting at nothing-there presses", _unit_files([_U, _U5], nothing=[(3, [_O]), (4, [_O])]),
         (), [_U, _U5]),
        ("its other radio silenced mid-alert", _unit_files([_U5], _engine.replace(" at=", " ended=fleet at=")), (), []),
        ("its other radio broadcasts a fleet's name", _unit_files([_U5], _engine), (), []),
        ("an unrelated router is a fleet's", _unit_files([_U5], _engine.replace(_U, _O)), (), [_U5]),
        ("its other radio is on the forget list", _unit_files([_U5]), (_U.lower(),), []),
        ("an unrelated address is forgotten", _unit_files([_U5]), (_O,), [_U5])):
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as d:
        os.environ["AIRWATCH_DB"] = os.path.join(d, "ws8b.db")
        _st = _ws_store(d, _files)
        _ku = _st.known_units(forget=_forget)
        assert sorted(u["mac"] for u in _ku) == _want, (_case, _ku)
        assert all(u["one_press"] and u["confirmed"] == 1 for u in _ku), (_case, _ku)
        del os.environ["AIRWATCH_DB"]
print("wrongly silenced: unheard passes count, a router that came along, a confirmed patrol car, a Fire/EMS router, "
      "a patrol car's two radios, movers past the page's 300; and each of these asked of the router, not of one address "
      "(a radio that came along, is kept, led or was heard at a police press, is a fleet's or forgotten)")
# An alert line that was cut (an upload that ended mid-line) is read as far as it is whole, and
# what it lost is unknown, not "none". Read plainly it gave the router a label of '"Cradlep' or
# none, and one label that is not a plain router's kept it off the automatic quiet list (and its
# other radios, and an LE site) for good. Leaving such lines out whole was worse: they also say
# what was alerting at a police press, and that a router once alerted POLICE, and without them
# a patrol car's hotspot was silenced at its spot.
_whole = _ws_alert(4, _R)
_cut_in, _cut_before = _whole[:_whole.index('label="') + 14], _whole[:_whole.index(" label=")] + "\n"
assert _cut_in.endswith('label="Cradlep')
assert not logparse.cut_short(_whole) and not logparse.cut_short(_whole.rstrip("\n") + "\r")
assert logparse.cut_short(_whole[:-3]) and logparse.cut_short("") and logparse.cut_short(None)
assert logparse.cut_fields('tier=LOW label="State Pol') == ({"tier": "LOW"}, ("label", "State Pol"))
assert logparse.cut_fields('tier=LOW label="State Police" at=37.50000,-7') == ({"tier": "LOW", "label": "State Police"}, None)
assert logparse.cut_fields('label="" at=1,2 why=[PRF_LO|SS') == ({"label": "", "at": "1,2"}, ("why", "PRF_LO|SS"))
assert logparse.cut_fields("tier=HI") == ({}, None) and logparse.cut_fields(None) == ({}, None)
assert logparse.cut_fields('ssid="a b" x=[1] ') == ({"ssid": "a b", "x": "[1]"}, None)       # closed at the end: whole
assert logparse.cut_said(_cut_in) == {"label": None, "label_part": "Cradlep", "why_part": None}
assert logparse.cut_said(_whole[:-3]) == {"label": "Cradlepoint", "label_part": None, "why_part": "SSID_LO"}
_pa = logparse.parse_alerts(_whole + _cut_before + _cut_in)
assert [(a["label"], a["cut"], a["tier"], a["seen"]) for a in _pa] == [
    ("Cradlepoint", False, "LOW", 9), (None, True, "LOW", None), (None, True, "LOW", 9)], _pa
assert logparse.parse_alerts(_whole.replace('"Cradlepoint"', '""'))[0]["label"] == ""      # no label, but a whole line
assert logparse.parse_alerts(_whole[:_whole.index("mac=") + 12]) == []                     # cut in the address: nobody's
_pm = logparse.parse_marks(_ws_police(20, _R, "10:00:00:00:00:01").replace(' best=-60 why=[PRF_LO|]', ' be'))[0][0]["lines"]
assert [(l["kind"], l["cut"], l["tier"], l["label"]) for l in _pm] == [
    ("ALERT", True, "LOW", "Cradlepoint"), ("WIFI", False, None, None)], _pm
_pm = logparse.parse_marks(_ws_police(20, _R, "10:00:00:00:00:01").replace(f"ALERT {_R} ", f"ALERT {_R[:9]}\nALERT {_R} ti\nX "))
assert [(l["kind"], l["tier"], l["beeped"]) for l in _pm[0][0]["lines"]] == [("ALERT", None, None), ("WIFI", None, None)], _pm
_pol = _ws_alert(4, _R, label="State Police", ssid="VSP-417")
for _case, _last, _want in (
        ("whole", _whole, [_R]), ("cut inside the label", _cut_in, [_R]), ("cut before it", _cut_before, [_R]),
        ("cut inside its why=", _whole[:-3], [_R]), ("really no label", _whole.replace('"Cradlepoint"', '""'), []),
        # ... and what a cut line did say still counts against quieting
        ("POLICE, cut after at=", _whole.replace("tier=LOW", "tier=HIGH")[:_whole.index(" mph=30") + 1], []),
        ("a police label, cut after it", _pol[:_pol.index(" mph=30")], []),
        ("the start of a police label", _pol[:_pol.index('label="') + 16], [])):
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as d:
        os.environ["AIRWATCH_DB"] = os.path.join(d, "cut.db")
        _st = _ws_store(d, [("alerts", _ws_alert(n, _R)) for n in (1, 2, 3)] + [("alerts", _last)])
        assert [e["mac"] for e in _st.auto_quiet()] == _want, (_case, _st.auto_quiet())
        del os.environ["AIRWATCH_DB"]
assert _pol[:_pol.index('label="') + 16].endswith('label="State Pol')
# A cut ALERT line at a police press: the device it names was alerting there, whatever the line
# lost. A patrol car's hotspot at its usual spot is not an LE site, and a router that was the
# alert at a police press is not quieted, also when the cut came before the tier or in the label.
_vp = _ws_press(1, _V, "State Police", "VSP-417", "SSID_LO")
for _case, _cutp in (("after at=", _vp[:_vp.index(" mph=60 why=")]), ("in the label", _vp[:_vp.index('label="') + 16]),
                     ("before the label", _vp[:_vp.index(" label=")]), ("in the tier", _vp[:_vp.index("tier=") + 6])):
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as d:
        os.environ["AIRWATCH_DB"] = os.path.join(d, "cut3.db")
        _st = _ws_store(d, _site + [("marks", _cutp + "\n")])
        assert _st.le_sites() == [], (_case, _st.le_sites())
        del os.environ["AIRWATCH_DB"]
with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as d:
    os.environ["AIRWATCH_DB"] = os.path.join(d, "cut4.db")
    _vs = _ws_alert(4, _V, label="State Police", ssid="VSP-417")
    # (the site itself is not held back by a cut journal line, nor by a cut line of something else at a press)
    _st = _ws_store(d, _site + [("alerts", _vs[:_vs.index(" label=")] + "\n"), ("alerts", _vs[:_vs.index('label="') + 16] + "\n"),
                                ("marks", _ws_press(1, "00:0A:0B:99:99:99", "State Police", "VSP-9", "SSID_LO")
                                          .split(" mph=60 why=")[0] + "\n")])
    assert [e["mac"] for e in _st.le_sites()] == [_V], _st.le_sites()
    del os.environ["AIRWATCH_DB"]
with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as d:
    os.environ["AIRWATCH_DB"] = os.path.join(d, "cut5.db")
    _vs = _ws_alert(4, _V, label="State Police", ssid="VSP-417")
    _st = _ws_store(d, _site + [("alerts", _vs[:_vs.index(" why=")] + " why=[PRF_LO|SS\n")])
    assert _st.le_sites() == [], _st.le_sites()                # its cut why= began with its address: not name only
    os.environ["AIRWATCH_DB"] = os.path.join(d, "cut5b.db")
    _st = _ws_store(os.path.join(d, "b"), _site + [("alerts", _vs[:_vs.index('label="') + 7] + "Cradlep\n")])
    assert _st.le_sites() == [], _st.le_sites()                # nor one whose cut label began as no agency's
    del os.environ["AIRWATCH_DB"]
_rp = _ws_police(20, _R, "10:00:00:00:00:01")
for _case, _cutp, _want in (("it was the alert, cut after the label", _rp.replace(" best=-60 why=[PRF_LO|]", " be"), []),
                            ("it was the alert, cut right after its tier", _rp.replace(_rp[_rp.index(" src="):_rp.index("WIFI ")], "\n"), []),
                            ("a cruiser beside it was, cut the same way", _rp.replace(_R, "00:30:44:99:99:99")
                             .replace("10:00:00:00:00:01", _R).replace(" best=-60 why=[PRF_LO|]", " be"), [_R])):
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as d:
        os.environ["AIRWATCH_DB"] = os.path.join(d, "cut6.db")
        _st = _ws_store(d, [("alerts", _ws_alert(n, _R)) for n in range(1, 13)] + [("marks", _cutp)])
        assert [e["mac"] for e in _st.auto_quiet()] == _want, (_case, _st.auto_quiet())
        del os.environ["AIRWATCH_DB"]
with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as d:
    # An index that read such lines the old way (label '"Cradlep'): the rules read the line itself,
    # so it need not be rebuilt, and nothing is taken out of it
    os.environ["AIRWATCH_DB"] = os.path.join(d, "cut2.db")
    _real_cut, logparse.cut_short = logparse.cut_short, lambda line: False       # the parser as it was
    _st = _ws_store(d, [("alerts", _ws_alert(n, _R)) for n in (1, 2, 3)] + [("alerts", _cut_in)]
                    + [("alerts", _ws_alert(n, _V, lat=38.9, label="State Police", ssid="VSP-417")) for n in (1, 2, 3)]
                    + [("marks", _vp[:_vp.index('label="') + 16].replace("lat=37.50010", "lat=38.90010") + "\n")])  # far from the router
    with _st.db() as c:
        assert c.execute("SELECT label FROM alerts WHERE drive = 4").fetchone()[0] == '"Cradlep'
    assert _st.auto_quiet() == []                              # the fault: one cut line, and it alerts for good
    logparse.cut_short = _real_cut
    _st = Store(d, Vendors(d, log=lambda *a: None), log=lambda *a: None)
    _st.ingest_all()
    with _st.db() as c:
        assert c.execute("SELECT COUNT(*) FROM alerts").fetchone()[0] == 7
        assert c.execute("SELECT COUNT(*) FROM lines WHERE kind = 'ALERT'").fetchone()[0] == 1
    assert [e["mac"] for e in _st.auto_quiet()] == [_R]
    assert _st.le_sites() == [], _st.le_sites()                # and the cut press still protects the patrol car
    del os.environ["AIRWATCH_DB"]
print("cut alert lines: read as far as they are whole; what they lost neither blocks a quiet nor "
      "unprotects what alerted at a police press, also in an index that read them the old way")
# Something in range since the board started (your own phone, earbuds, the car)
# says nothing about the place: left out of the finder and the police-sighting
# rankings, tagged in the mark. Something that turned up near the press stays.
with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as d:
    os.environ["AIRWATCH_DB"] = os.path.join(d, "ss.db")
    day = os.path.join(d, "2026-12-15")
    os.makedirs(day)
    _txt = []
    for _drv in (80, 81, 82):
        _txt.append(f'#MARK drive={_drv} mark=1 saw=POLICE type=NO_ALERT uptime=900s heard=2 obs_dropped=0 '
                    f'time=2026-12-{_drv - 64}T17:00:00Z lat={40 + (_drv - 80) / 10:.5f} lon=-75.50000 mph=40 alerting=NONE\n'
                    f'BLE  EE:C2:68:00:00:01 addr=random rssi=-50 secs=880 ago=500ms first=890000ms adv=03032CFE\n'
                    f'WIFI 00:11:22:00:00:{_drv:02d} frames=BR ch=6 rssi=-60 secs=8 ago=500ms first=9000ms ssid="Unit{_drv}" vie=ABCDEF\n')
    with open(os.path.join(day, "1_drive80_marks.log"), "w") as f:
        f.write("".join(_txt))
    ss = Store(d, Vendors(d, log=lambda *a: None), log=lambda *a: None)
    ss.ingest_all()
    _keys = {(x["type"], x["value"]) for x in ss.finder()["candidates"]}
    assert ("Bluetooth service", "FE2C") not in _keys and ("Beacon vendor code", "ABCDEF") in _keys, _keys
    _cands = [x["mac"] for s in ss.police()["sightings"] for x in s["candidates"]]
    assert "EE:C2:68:00:00:01" not in _cands and "00:11:22:00:00:80" in _cands, _cands
    _m = ss.mark(ss.police()["sightings"][0]["id"])
    assert {l["mac"]: l["since_start"] for l in _m["lines"] if l["kind"] in ("WIFI", "BLE")}["EE:C2:68:00:00:01"] is True
    del os.environ["AIRWATCH_DB"]
print("finder: what came with you since the drive began is left out")
# A MAYBE whose beep was held back while stopped (newer firmware: hushed=stopped)
# is flagged in the journal; others are not.
with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as d:
    os.environ["AIRWATCH_DB"] = os.path.join(d, "hu.db")
    day = os.path.join(d, "2026-12-21")
    os.makedirs(day)
    with open(os.path.join(day, "1_drive241_alerts.log"), "w") as f:
        f.write('A drive=241 up=300 time=2026-12-21T13:05:18Z tier=LOW src=WIFI mac=4C:D5:46:00:00:60 best=-90 ch=1 '
                'dur=49 seen=5 label="VA State Hotspot" ssid="Virginia_Hotspot" why=[SSID_LO|]\n'
                'A drive=241 up=380 time=2026-12-21T13:06:39Z tier=LOW src=WIFI mac=4C:D5:46:00:00:60 best=-95 ch=1 '
                'dur=16 seen=2 label="VA State Hotspot" ssid="Virginia_Hotspot" hushed=stopped why=[SSID_LO|]\n')
    sh = Store(d, Vendors(d, log=lambda *a: None), log=lambda *a: None)
    sh.ingest_all()
    assert sorted(a["hushed"] for a in sh.journal()["alerts"]) == [False, True]
    del os.environ["AIRWATCH_DB"]
print("journal: a beep held back while stopped is flagged")
# Review server, second round. A follow-up press joins the press it follows, not the last
# one with the same answer; shown=no lines (tracked, never announced) are not alerts; an
# EARLIER line is weaker evidence for a known police unit; a detection nobody heard is
# said so; the journal and the drive list by drive; an export holds the drives asked for;
# a sighting's own devices are not the finder's "elsewhere" on that drive; which drives
# passed a spot, from the kept track.
_fm = [{"id": 1, "drive": 9, "mark": 1, "uptime": 100, "saw": "POLICE", "saw_effective": "POLICE", "followup_of": None},
       {"id": 2, "drive": 9, "mark": 2, "uptime": 3600, "saw": "NOTHING", "saw_effective": "NOTHING", "followup_of": None},
       {"id": 3, "drive": 9, "mark": 3, "uptime": 3620, "saw": "POLICE", "saw_effective": "POLICE", "followup_of": 2},
       {"id": 4, "drive": 9, "mark": 4, "uptime": 3900, "saw": "POLICE", "saw_effective": "POLICE", "followup_of": 3},
       {"id": 5, "drive": 9, "mark": 5, "uptime": 3950, "saw": "NOTHING", "saw_effective": "NOTHING", "followup_of": 4}]
_fe = encounters(_fm)
assert _fe[3] != _fe[1], _fe                 # "police" following a "nothing": not the sighting an hour before
assert _fe[4] == _fe[3] and len({_fe[2], _fe[3], _fe[5]}) == 3, _fe   # a follow-up joins what it follows, if both say the same
_pl = logparse.parse_marks('#MARK drive=1 mark=1 saw=POLICE type=DURING_ALERT uptime=9s\n'
                           'ALERT 00:30:44:70:00:01 tier=LOW src=WIFI beeped=yes label="x beeped=no y" why=[PRF_LO|]\n'
                           'ALERT 00:30:44:70:00:02 tier=LOW src=WIFI beeped=no label="b" why=[PRF_LO|]\n'
                           'EARLIER 00:30:44:70:00:03 tier=LOW src=WIFI label="old log" why=[PRF_LO|]\n'
                           'ALERT 00:30:44:70:00:04 tier=LOW src=WIFI beeped=no shown=yes label="x shown=no y" why=[PRF_LO|]\n'
                           'ALERT 00:30:44:70:00:05 tier=LOW src=WIFI beeped=no shown=no label="held" why=[PRF_LO|]\n')[0][0]["lines"]
assert [l["beeped"] for l in _pl] == [True, False, None, False, False], _pl
assert [l["shown"] for l in _pl] == [None, None, None, True, False], _pl     # shown=: newer firmware only
_pa = logparse.parse_alerts('A drive=1 up=5 tier=LOW src=WIFI mac=00:30:44:70:00:01 best=-70 hushed=stopped why=[PRF_LO|]\n'
                            'A drive=1 up=9 tier=LOW src=WIFI mac=00:30:44:70:00:02 best=-70 sound=off why=[PRF_LO|]\n')
assert [(a["hushed"], a["sound_off"]) for a in _pa] == [(True, False), (False, True)]
with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as d:
    os.environ["AIRWATCH_DB"] = os.path.join(d, "r2.db")
    day = os.path.join(d, "2026-12-10")
    os.makedirs(day)
    _U, _T, _E, _F, _H, _X = ("00:30:44:70:00:0%d" % i for i in range(1, 7))
    # as the board writes them: beeped= says a sound played, shown= that it was on the screen
    # (a device only tracked: no / no; an alert whose beep was held back: no / yes)
    def _al(kind, mac, label, beeped="yes", ago=500, shown="yes"):
        return (f'{kind} {mac} tier=LOW src=WIFI rssi=-61 ch=6 ago={ago}ms seen=9 in_range_for=40s beeped={beeped} shown={shown} '
                f'label="{label}" best=-61 why=[PRF_LO|]\n')
    def _pm(drv, typ, up, lead, body):
        return (f'#MARK drive={drv} mark=1 saw=POLICE type={typ} uptime={up}s heard=1 obs_dropped=0 '
                f'time=2026-12-10T{drv - 490:02d}:10:00Z lat=40.50000 lon=-75.50000 mph=30 '
                + (f'alerting=LOW lead="{lead}"' if lead else "alerting=NONE") + "\n" + body)
    with open(os.path.join(day, "1_drive500_marks.log"), "w") as f:
        f.write(_pm(500, "DURING_ALERT", 600, "Cradlepoint R1900",
                    'WIFI 00:11:22:70:00:01 frames=B ch=6 rssi=-60 secs=8 ago=500ms first=9000ms ssid="PatrolNet-7"\n'
                    + _al("ALERT", _U, "Cradlepoint R1900") + _al("ALERT", _T, "Cradlepoint R1900", beeped="no", shown="no")
                    + _al("EARLIER", _E, "Cradlepoint GW", ago=60000) + _al("ALERT", _F, "Sierra AirLink"))
                + _pm(501, "DURING_ALERT", 600, "Sierra AirLink",
                      _al("ALERT", _X, "Sierra AirLink") + _al("EARLIER", _E, "Cradlepoint GW", ago=60000)
                      + _al("EARLIER", _F, "Sierra AirLink", ago=50000))
                + _pm(503, "NO_ALERT", 600, None, _al("EARLIER", "00:30:44:70:00:07", "Sierra AirLink", beeped="no", shown="no", ago=5000))
                + _pm(504, "DURING_ALERT", 700, "Cradlepoint GW", _al("ALERT", _H, "Cradlepoint GW", beeped="no")))
    def _ja(drv, up, mac, label, lat, extra=""):
        return (f'A drive={drv} up={up} time=2026-12-10T{drv - 490:02d}:09:00Z tier=LOW src=WIFI mac={mac} best=-60 ch=6 '
                f'dur=40 seen=9 label="{label}" at={lat:.5f},-75.50000 mph=20{extra} why=[PRF_LO|]\n')
    with open(os.path.join(day, "2_drive500_alerts.log"), "w") as f:
        f.write(_ja(500, 590, _U, "Cradlepoint R1900", 40.5) + _ja(506, 300, _U, "Cradlepoint R1900", 40.58, " sound=off")
                + _ja(500, 500, _E, "Cradlepoint GW", 40.5) + _ja(501, 500, _E, "Cradlepoint GW", 40.58)
                + _ja(500, 595, _F, "Sierra AirLink", 40.5) + _ja(501, 520, _F, "Sierra AirLink", 40.58)
                + _ja(504, 680, _H, "Cradlepoint GW", 40.5, " hushed=stopped"))
    with open(os.path.join(day, "3_drive500_seen.log"), "w") as f:
        f.write("#SEEN drive=500 n=1 uptime=2000s lines=3 total=3 lost=0\n"
                'WIFI 00:11:22:70:00:01 frames=B ch=6 rssi=-60 secs=8 start=590s dur=12s best_at=595s ssid="PatrolNet-7" at=40.50000,-75.50000 mph=30\n'
                'WIFI 00:11:22:70:00:01 frames=B ch=6 rssi=-66 secs=5 start=1500s dur=10s best_at=1504s ssid="PatrolNet-7" at=40.50040,-75.50000 mph=30\n'
                'WIFI 00:11:22:70:00:09 frames=B ch=1 rssi=-80 secs=2 start=1300s dur=5s best_at=1302s ssid="Elsewhere" at=40.52000,-75.50000 mph=30\n'
                "#SEEN drive=501 n=1 uptime=2000s lines=1 total=1 lost=0\n"
                'WIFI 00:11:22:70:00:02 frames=B ch=6 rssi=-66 secs=5 start=1500s dur=10s best_at=1504s ssid="PatrolNet-7" at=40.58000,-75.50000 mph=30\n')
    with open(os.path.join(day, "4_drive500_homelog.log"), "w") as f:
        f.write("drive=500 joined\ndrive=501 joined\ndrive=502 waiting\ndrive=503 joined\ndrive=505 left\ndrive=1000500 joined\n")
    with open(os.path.join(day, "5_drive501_resets.log"), "w") as f:
        f.write("drive=501 time=2026-12-10T11:00:00Z panic (crash) | task=loopTask\n"
                "drive=502 time=2026-12-10T11:30:00Z brownout (power dipped)\n"
                "drive=1000501 time=2026-12-10T11:00:00Z panic (crash) | task=other car\n"
                "drive=1000000 time=2026-12-10T11:00:00Z watchdog | the next car's first boot\n")
    sx = Store(d, Vendors(d, log=lambda *a: None), log=lambda *a: None)
    sx.ingest_all()
    # known police units: U was the only ANNOUNCED alert under the lead (T was only tracked); F was
    # alerting at one press and had ended before another; E had ended before both: not a unit
    _ku = {u["mac"]: u for u in sx.known_units()}
    assert sorted(_ku) == [_U, _F], sorted(_ku)
    assert (_ku[_U]["one_press"], _ku[_U]["ended_before"]) == (True, 0) and (_ku[_F]["confirmed"], _ku[_F]["ended_before"]) == (2, 1), _ku
    # the Scorecard and the marks list: the tracked-only line is no confirmation, and is shown as what it is
    _sc = {r["label"]: r for r in sx.scorecard()}
    assert (_sc["Cradlepoint R1900"]["confirmed"], _sc["Cradlepoint R1900"]["hit_presses"]) == (1, 1), _sc["Cradlepoint R1900"]
    _m500 = next(m for m in sx.marks() if m["drive"] == 500)
    assert sorted(l["mac"] for l in _m500["alert_lines"] if l["tracked_only"]) == [_T], _m500["alert_lines"]
    assert [l["mac"] for l in sx.mark(_m500["id"])["lines"] if l["tracked_only"]] == [_T]
    # ... and the alert that was on the screen without a sound is an alert, said to be unheard
    _m504 = next(m for m in sx.marks() if m["drive"] == 504)
    assert [(l["mac"], l["tracked_only"], l["unheard"]) for l in _m504["alert_lines"]] == [(_H, False, True)], _m504
    assert not any(l["unheard"] for l in _m500["alert_lines"])
    # (H's press, and E's two EARLIER lines; with the line left out as "tracked" it was 2)
    assert (_sc["Cradlepoint GW"]["confirmed"], _sc["Cradlepoint GW"]["hit_presses"]) == (3, 3), _sc["Cradlepoint GW"]
    # how it did: a device only tracked is not "an alert that ended just before the press"; a detection
    # whose sound was held back for everything alerting there is counted, and said to be unheard
    _pf = sx.performance()
    assert (_pf["police"], _pf["hit"], _pf["miss"], _pf["hit_silent"], _pf["hit_heard"]) == (4, 3, 1, 1, 2), _pf
    assert [(e["drive"], e["mark"]) for e in _pf["silent_hits"]] == [(504, 1)], _pf["silent_hits"]
    assert _pf["misses"][0]["drive"] == 503 and not _pf["misses"][0]["why"].startswith("just missed"), _pf["misses"]
    assert _pf["misses"][0]["ended_s"] is None
    # the journal by drive, and what the drive list needs of each drive without it
    assert {a["drive"] for a in sx.journal()["alerts"]} == {500, 501, 504, 506}
    assert [(a["drive"], a["hushed"]) for a in sx.journal(504)["alerts"]] == [(504, True)]
    assert [(a["mac"], a["sound_off"]) for a in sx.journal(506)["alerts"]] == [(_U, True)] and sx.journal(999)["alerts"] == []
    assert all("summary" in a for a in sx.journal(500)["alerts"]) and len(sx.journal(500)["alerts"]) == 3
    assert "_journal" not in " ".join(k[0] for k in sx._cache if k[0] != "_journal_all")     # one drive is not kept
    import receiver as _rxj
    _was, _rxj.STORE = _rxj.STORE, sx
    assert [a["drive"] for a in _rxj.journal_filtered({"drive": ["504"]})["alerts"]] == [504]
    assert [a["drive"] for a in _rxj.journal_filtered({"mac": [_H.lower()]})["alerts"]] == [504]
    _rxj.STORE = _was
    _dv = {r["drive"]: r for r in sx.drives()}
    assert _dv[500]["tiers"] == {"LOW": 3} and _dv[500]["mark_kinds"] == ["hit"] and _dv[503]["mark_kinds"] == ["miss"], _dv
    assert _dv[506]["tiers"] == {"LOW": 1} and _dv[506]["mark_kinds"] == []
    # export: the drives asked for and the boots after each that are not drives themselves (505),
    # not the ones between (501, 503), a boot after one of those (502) or another car's
    _ex = sx.export([500, 504])
    assert "drive=500 joined" in _ex and "drive=505 left" in _ex, _ex[-300:]
    assert not any(x in _ex for x in ("drive=501 joined", "drive=502", "drive=503", "drive=1000500", "drive=1000501")), _ex[-300:]
    assert "drive=501 joined" in sx.export([501]) and "drive=502 waiting" in sx.export([501])
    # ... but how drive 500 ended is written by the boot after it (501), which drove on after the
    # crash and is a drive of its own: that one line comes along, 501's home Wi-Fi lines do not
    assert "drive=501 time=2026-12-10T11:00:00Z panic (crash)" in _ex and "drive=502 time=" not in _ex, _ex[-300:]
    assert "brownout" in sx.export([501]) and "panic" in sx.export([501])
    assert "watchdog" not in sx.export([999999]) and "panic" not in sx.export([503])  # the next car's range is not "the boot after"
    # finder: the device heard at the police press of drive 500 passed again 15 minutes later on
    # that drive is not "elsewhere"; the same name on another drive is
    _f = {(c["type"], c["value"]): c for c in sx.finder()["candidates"]}
    assert (_f[("Network name", "PatrolNet-7")]["police_marks"], _f[("Network name", "PatrolNet-7")]["base_hits"]) == (1, 1), \
        _f[("Network name", "PatrolNet-7")]
    # where the drives went, kept as the record is read; gone with a deleted drive
    _where = sx._passes()[0]
    assert _where[(40.5, -75.5)] >= {500} and _where[(40.58, -75.5)] >= {501}, sorted(_where)
    with sx.db() as c:
        assert c.execute("SELECT COUNT(*) FROM seen_track WHERE drive = 500").fetchone()[0] == 2     # 40.500 and 40.520
    sx.forget_drive(501)
    with sx.db() as c:
        assert c.execute("SELECT COUNT(*) FROM seen_track WHERE drive = 501").fetchone()[0] == 0
    del os.environ["AIRWATCH_DB"]
# The same two rules in the places the store above does not reach. A device only ever
# tracked (shown=no) at presses on two drives: not a repeat device, not a fixed one
# to quiet, not the device that "led" a police press, not the band a detection is
# counted under. And drives WITHOUT a full record: the police press's own device in
# a later 3-minute sample of that drive is not "elsewhere"; on another drive it is.
with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as d:
    os.environ["AIRWATCH_DB"] = os.path.join(d, "r3.db")
    day = os.path.join(d, "2026-12-11")
    os.makedirs(day)
    _T, _A = "00:30:44:71:00:01", "00:30:44:71:00:02"
    def _hd(tag, drv, mark, up, rest):
        return (f'{tag} drive={drv} {"n" if tag == "#SAMPLE" else "mark"}={mark} {rest} uptime={up}s heard=1 obs_dropped=0 '
                f'time=2026-12-11T{drv - 590:02d}:{up // 60:02d}:00Z lat=40.60000 lon=-75.60000 mph=30 ')
    def _tl(mac, beeped, label="Cradlepoint R1900"):
        return (f'ALERT {mac} tier=LOW src=WIFI rssi=-61 ch=6 ago=500ms seen=9 in_range_for=40s beeped={beeped} shown={beeped} '
                f'label="{label}" best=-61 at=40.60000,-75.60000 mph=30 why=[PRF_LO|]\n')
    def _wl(mac):
        return f'WIFI {mac} frames=B ch=6 rssi=-60 secs=8 ago=500ms first=9000ms ssid="PatrolNet-8"\n'
    with open(os.path.join(day, "1_drive600_marks.log"), "w") as f:
        f.write(_hd("#MARK", 600, 1, 600, "saw=POLICE type=DURING_ALERT") + 'alerting=LOW lead="Cradlepoint R1900"\n'
                + _wl("00:11:22:71:00:01") + _tl(_T, "no")
                + _hd("#MARK", 601, 1, 600, "saw=POLICE type=DURING_ALERT") + 'alerting=LOW lead="Sierra AirLink"\n'
                + _tl(_T, "no") + _tl(_A, "yes", "Sierra AirLink")
                + _hd("#MARK", 602, 1, 600, "saw=POLICE type=DURING_ALERT") + 'alerting=LOW lead="Sierra AirLink"\n'
                + _tl(_A, "yes", "Sierra AirLink"))
    with open(os.path.join(day, "2_drive600_samples.log"), "w") as f:
        f.write(_hd("#SAMPLE", 600, 1, 1800, "type=NO_ALERT") + "alerting=NONE\n" + _wl("00:11:22:71:00:01")
                + _hd("#SAMPLE", 601, 1, 1800, "type=NO_ALERT") + "alerting=NONE\n" + _wl("00:11:22:71:00:02"))
    sy = Store(d, Vendors(d, log=lambda *a: None), log=lambda *a: None)
    sy.ingest_all()
    assert [e["mac"] for e in sy.repeat()["alerting"]] == [_A], sy.repeat()["alerting"]
    assert [f["mac"] for f in sy.fixed()] == [_A], sy.fixed()
    with sy.db() as c:
        assert sy._led_police(c) == {_A}                 # at drive 600 the lead's only line was the tracked one
    _py = sy.performance()
    assert (_py["hit"], _py["hits_by_band"]) == (3, {"2.4 GHz": 2}), _py     # 600: detected by the mark's type, no device to count
    _fy = {(c["type"], c["value"]): c for c in sy.finder()["candidates"]}[("Network name", "PatrolNet-8")]
    assert (_fy["police_marks"], _fy["base_hits"]) == (1, 1), _fy
    del os.environ["AIRWATCH_DB"]
# beeped=no is not "only tracked". For a while the board wrote beeped= ("a sound really
# played") without shown=, and beeped=no then stood both for a device it was only tracking
# and for an alert on the screen that made no sound (held back while stopped, a car that
# sounds only POLICE, muted, a second MAYBE within 1.5 s of another). Read as "tracked", a
# router alerting at a police press was quieted, and a bus router became a police unit
# because the cruiser's own router beside it "was not there". Such a line counts as an
# alert when the journal has that device's alert around the press; and where a mistake
# would silence the board or promote the wrong device it counts even without.
_idirs = []                                # removed when the block is done
def _interim(tail_cop, journal_cop=True):
    d = tempfile.mkdtemp()
    _idirs.append(d)
    os.environ["AIRWATCH_DB"] = os.path.join(d, "r4.db")
    day = os.path.join(d, "2026-12-12")
    os.makedirs(day)
    # (addresses far apart: neighbouring ones are taken for radios of one router)
    R, BUS, COP, MU = "00:30:44:72:10:01", "00:30:44:73:20:02", "00:30:44:74:30:03", "00:30:44:75:40:04"
    def al(mac, tail, label="Cradlepoint GW", lat=40.5):
        return (f'ALERT {mac} tier=LOW src=WIFI rssi=-61 ch=6 ago=500ms seen=9 in_range_for=40s {tail} '
                f'label="{label}" best=-61 at={lat:.5f},-75.50000 mph=0 why=[PRF_LO|]\n')
    def mk(drv, up, lead, body, lat=40.5):
        return (f'#MARK drive={drv} mark=1 saw=POLICE type=DURING_ALERT uptime={up}s heard=1 obs_dropped=0 '
                f'time=2026-12-12T10:10:00Z lat={lat:.5f} lon=-75.50000 mph=0 alerting=LOW lead="{lead}"\n' + body)
    def ja(drv, up, mac, label="Cradlepoint GW", lat=40.5, dayn=12, extra=""):
        return (f'A drive={drv} up={up} time=2026-12-{dayn:02d}T10:09:00Z tier=LOW src=WIFI mac={mac} best=-60 ch=6 '
                f'dur=40 seen=9 label="{label}" at={lat:.5f},-75.50000 mph=0{extra} why=[PRF_LO|]\n')
    # R: a router at a spot passed on 12 days. On the last drive it is on the screen (its beep
    # held back) when the owner presses "police"; the power goes before the journal has its line.
    alerts = "".join(ja(700 + i, 600, R, dayn=1 + i) for i in range(11))
    marks = mk(711, 620, "Cradlepoint GW", al(R, tail_cop))
    # BUS and COP: two routers under one label, announced within 1.5 s. Only the first one's
    # jingle plays. The bus is met again five miles away.
    marks += mk(720, 700, "Cradlepoint GW", al(BUS, "beeped=yes", lat=40.7) + al(COP, tail_cop, lat=40.7), lat=40.7)
    alerts += ja(720, 680, BUS, lat=40.7) + ja(721, 300, BUS, lat=40.78)
    if journal_cop:
        alerts += ja(720, 681, COP, lat=40.7)
    # MU: an alert while the board was muted - no flag in the journal says so, the mark's line does
    marks += mk(730, 500, "Sierra AirLink", al(MU, "beeped=no", "Sierra AirLink", lat=40.9), lat=40.9)
    alerts += ja(730, 480, MU, "Sierra AirLink", lat=40.9, extra=" muted=yes")
    with open(os.path.join(day, "1_drive711_marks.log"), "w") as f:
        f.write(marks)
    with open(os.path.join(day, "2_drive711_alerts.log"), "w") as f:
        f.write(alerts)
    st = Store(d, Vendors(d, log=lambda *a: None), log=lambda *a: None)
    st.ingest_all()
    del os.environ["AIRWATCH_DB"]
    return st, R, BUS, COP, MU
_si, _R, _BUS, _COP, _MU = _interim("beeped=no")
assert [e["mac"] for e in _si.auto_quiet()] == [], _si.auto_quiet()         # alerting at a police press: never quieted
assert [u["mac"] for u in _si.known_units()] == [], _si.known_units()       # two under the lead: neither led
_mi = {m["drive"]: m["alert_lines"] for m in _si.marks()}
assert {l["mac"]: (l["tracked_only"], l["unheard"]) for l in _mi[720]} == {_BUS: (False, False), _COP: (False, True)}, _mi[720]
assert [(l["tracked_only"], l["unheard"]) for l in _mi[730]] == [(False, True)], _mi[730]
assert [l["tracked_only"] for l in _mi[711]] == [True], _mi[711]            # no journal line: it cannot be told
assert [(l["mac"], l["tracked_only"], l["unheard"]) for l in _si.mark(next(m["id"] for m in _si.marks() if m["drive"] == 730))
        ["lines"]] == [(_MU, False, True)]
_pi = _si.performance()
assert (_pi["hit"], _pi["hit_silent"]) == (3, 1) and [e["drive"] for e in _pi["silent_hits"]] == [730], _pi   # muted: unheard
assert {r["label"]: r["confirmed"] for r in _si.scorecard()} == {"Cradlepoint GW": 1, "Sierra AirLink": 1}, _si.scorecard()
with _si.db() as c:
    assert _si._led_police(c) >= {_R, _MU}, _si._led_police(c)             # a guard too: what may have led is kept
    assert not _si._led_police(c) & {_BUS, _COP}                           # two certainly shown under the lead: neither led
# the journal's line missing for the second router as well: still two under the lead
_sj = _interim("beeped=no", journal_cop=False)[0]
assert [u["mac"] for u in _sj.known_units()] == [] and [e["mac"] for e in _sj.auto_quiet()] == []
with _sj.db() as c:
    assert _sj._led_police(c) >= {_BUS, _COP}        # one shown for certain, one that may have been: both are kept from quieting
# the same drives where the board says the device was only tracked (shown=no): the old
# answers stand, so the two rules above are what made the difference
_sk = _interim("beeped=no shown=no")[0]
assert [e["mac"] for e in _sk.auto_quiet()] == [_R], _sk.auto_quiet()
assert [u["mac"] for u in _sk.known_units()] == [_BUS], _sk.known_units()
# ... and where it says it was shown without a sound: as with the journal's line, without needing it
_sl = _interim("beeped=no shown=yes", journal_cop=False)[0]
assert [e["mac"] for e in _sl.auto_quiet()] == [] and [u["mac"] for u in _sl.known_units()] == []
assert [l["tracked_only"] for m in _sl.marks() for l in m["alert_lines"]] == [False] * 4
# What the journal's row has to be before it turns a bare beeped=no into "shown": an alert
# (not a quiet-list router's QUIET row), around this press (not one from earlier in the
# drive), and first heard long enough before the press to be out of its fleet-check wait
# (the journal's up= is when it was first heard; a router heard 1 s before the press is
# announced just after it, and was not on the screen when the button was pressed).
# And a line that may have been shown weighs against a known unit at a "nothing there" press.
def _interim_edges(tail):
    d = tempfile.mkdtemp()
    _idirs.append(d)
    os.environ["AIRWATCH_DB"] = os.path.join(d, "r5.db")
    day = os.path.join(d, "2026-12-13")
    os.makedirs(day)
    U = "00:30:44:76:50:05"
    mac = {740: "00:30:44:77:60:06", 741: "00:30:44:78:70:07", 742: "00:30:44:79:80:08", 743: "00:30:44:7A:90:09",
           744: "00:30:44:7B:A0:0A", 745: "00:30:44:7C:B0:0B", 746: "00:30:44:7D:C0:0C"}
    def al(m, t, lat):
        return (f'ALERT {m} tier=LOW src=WIFI rssi=-61 ch=6 ago=300ms seen=2 in_range_for=0s {t} '
                f'label="Cradlepoint GW" best=-61 at={lat:.5f},-75.50000 mph=30 why=[PRF_LO|]\n')
    def mk(drv, up, saw, typ, alerting, body, lat):
        return (f'#MARK drive={drv} mark=1 saw={saw} type={typ} uptime={up}s heard=1 obs_dropped=0 '
                f'time=2026-12-13T10:10:00Z lat={lat:.5f} lon=-75.50000 mph=30 alerting={alerting}\n' + body)
    def ja(drv, up, m, lat, tier="LOW", ch=6, dur=20):
        return (f'A drive={drv} up={up} time=2026-12-13T10:09:00Z tier={tier} src=WIFI mac={m} best=-60 ch={ch} '
                f'dur={dur} seen=9 label="Cradlepoint GW" at={lat:.5f},-75.50000 mph=30 why=[PRF_LO|]\n')
    # one police press per drive, nothing alerting, one line each; the journal's row differs
    rows = {740: ja(740, 599, mac[740], 41.0),                 # first heard 1 s before: still waiting out the fleet check
            741: ja(741, 598, mac[741], 41.1),                 # 2 s before: out of it
            742: ja(742, 598, mac[742], 41.2, ch=36),          # 5 GHz, 2 s before: its wait is 1.6 s, may not be over
            743: ja(743, 597, mac[743], 41.3, ch=36),          # 5 GHz, 3 s before: over
            744: ja(744, 560, mac[744], 41.4, tier="QUIET"),   # a quiet-list router's row: never on the screen
            745: ja(745, 100, mac[745], 41.5),                 # ended 480 s before the press: another meeting
            746: ja(746, 480, mac[746], 41.6)}                 # ended 100 s before: a mark reaches back 90 s
    marks = "".join(mk(dr, 600, "POLICE", "NO_ALERT", "NONE", al(mac[dr], tail, 41.0 + (dr - 740) / 10), 41.0 + (dr - 740) / 10)
                    for dr in sorted(rows))
    alerts = "".join(rows.values())
    # U: alone under the lead at a police press, met again five miles on: a known unit.
    # Then it is in a "nothing there" mark, with no journal row on that drive.
    marks += mk(750, 700, "POLICE", "DURING_ALERT", 'LOW lead="Cradlepoint GW"', al(U, "beeped=yes", 40.7), 40.7)
    alerts += ja(750, 680, U, 40.7, dur=40) + ja(751, 300, U, 40.78, dur=40)
    marks += mk(752, 400, "NOTHING", "DURING_ALERT", 'LOW lead="Cradlepoint GW"', al(U, tail, 40.9), 40.9)
    with open(os.path.join(day, "1_drive740_marks.log"), "w") as f:
        f.write(marks)
    with open(os.path.join(day, "2_drive740_alerts.log"), "w") as f:
        f.write(alerts)
    st = Store(d, Vendors(d, log=lambda *a: None), log=lambda *a: None)
    st.ingest_all()
    del os.environ["AIRWATCH_DB"]
    return st, U
_se, _U = _interim_edges("beeped=no")
_me = {m["drive"]: [(l["tracked_only"], l["unheard"]) for l in m["alert_lines"]] for m in _se.marks()}
assert {d: _me[d] for d in range(740, 747)} == {740: [(True, False)], 741: [(False, True)], 742: [(True, False)],
                                                743: [(False, True)], 744: [(True, False)], 745: [(True, False)],
                                                746: [(True, False)]}, _me
_pe = _se.performance()["miss_why"]                  # 741 and 743 only: the others are not "an alert ended just before"
assert sum(n for w, n in _pe.items() if w.startswith("just missed")) == 2, _pe
assert [u["mac"] for u in _se.known_units()] == [], _se.known_units()       # may have been a false alarm: weighs against
_sf, _U = _interim_edges("beeped=no shown=no")
assert [l for d in range(740, 747) for l in {m["drive"]: m["alert_lines"] for m in _sf.marks()}[d] if not l["tracked_only"]] == []
assert [u["mac"] for u in _sf.known_units()] == [_U], _sf.known_units()     # only tracked at "nothing there": no weight
for _d in _idirs:
    shutil.rmtree(_d, ignore_errors=True)
print("marks: an alert shown without a sound is an alert; only shown=no is 'only tracked'")
# drives that passed a spot: the cells around it give the same answer as measuring every point
import store as _stm
_rnd.seed(3)
_wh = {}
for _d in range(40):
    for _ in range(60):
        _wh.setdefault((round(40 + _rnd.uniform(-0.02, 0.02), 3), round(-75 + _rnd.uniform(-0.02, 0.02), 3)), set()).add(_d)
_gr = _stm._Grid(300, 41)
for (_la, _lo), _ds in _wh.items():
    _gr.add(_la, _lo, _ds)
for _i in range(60):
    _fx = {"mac": "00:30:44:70:00:99", "lat": 40 + _rnd.uniform(-0.02, 0.02), "lon": -75 + _rnd.uniform(-0.02, 0.02),
           "drives": _rnd.sample(range(40), 5)}
    _br = {x for (la, lo), ds in _wh.items() if _stm.dist_m(_fx["lat"], _fx["lon"], la, lo) <= 300 for x in ds}
    assert _stm.Store._heard_of_passed(_fx, (_gr, set(), set()), 300) == (set(_fx["drives"]) & _br, _br), _i
    # a device only ever heard on 5 GHz: a drive that could not hear 5 GHz did not "pass" it
    _h5 = set(range(0, 40, 2))
    _p5 = {x for x in _br if x in _fx["drives"] or x in _h5}
    assert _stm.Store._heard_of_passed(_fx, (_gr, _h5, {_fx["mac"]}), 300) == (set(_fx["drives"]) & _p5, _p5), _i
print("review server II: follow-ups, tracked-only lines (also for repeat, fixed, lead and band), weaker EARLIER evidence, unheard detections, "
      "journal and export by drive (with how the drive ended), finder's own devices with and without a full record, passes")
# Deleting a drive or a mark from the review page. A drive that ended without
# a sync is uploaded during the next one, in a file named after that one, so
# deletion goes by the drive number in each record, not by file name: drive
# 264's mark and journal line sit in drive 265's files, next to 265's own.
with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as d:
    os.environ["AIRWATCH_DB"] = os.path.join(d, "dd.db")
    import receiver as _rx
    _rx.DATA, _rx.FIRMWARE = d, os.path.join(d, "firmware")
    day = os.path.join(d, "2026-12-22")
    os.makedirs(day)
    def _mark(drv, mk, up, mac):
        return (f'#MARK drive={drv} mark={mk} saw=POLICE type=NO_ALERT uptime={up}s heard=1 obs_dropped=0 '
                f'time=2026-12-22T19:{mk:02d}:00Z lat=40.50000 lon=-75.50000 mph=0 alerting=NONE\n'
                f'WIFI {mac} frames=BR ch=6 rssi=-60 secs=8 ago=500ms first=9000ms ssid="Bench{drv}"\n')
    _marks = _mark(264, 1, 300, "00:11:22:33:44:01") + _mark(265, 1, 120, "00:11:22:33:44:02") + _mark(265, 2, 150, "00:11:22:33:44:03")
    open(os.path.join(day, "150000_drive265_marks.log"), "w").write(_marks)
    open(os.path.join(day, "150000_drive265_alerts.log"), "w").write(
        'A drive=264 up=200 time=2026-12-22T19:00:00Z tier=LOW src=WIFI mac=00:30:44:00:00:01 best=-70 ch=6 dur=3 seen=3 label="Cradlepoint GW" why=[PRF_LO|]\n'
        'A drive=265 up=100 time=2026-12-22T19:30:00Z tier=LOW src=WIFI mac=00:30:44:00:00:02 best=-70 ch=6 dur=3 seen=3 label="Cradlepoint GW" why=[PRF_LO|]\n')
    open(os.path.join(day, "150000_drive265_homelog.log"), "w").write("drive=264 joined\ndrive=265 joined\n")
    open(os.path.join(day, "150500_drive2640_homelog.log"), "w").write("drive=2640 joined\n")        # 2640 is not 264
    os.makedirs(os.path.join(d, "notes"))
    open(os.path.join(d, "notes", "20261222-150000-000000_review_marks.log"), "w").write(
        "#NOTE drive=264 mark=1 saw=NOTHING at=2026-12-22T15:00:00\n#NOTE drive=265 mark=2 saw=NOTHING at=2026-12-22T15:00:00\n")
    os.utime(os.path.join(day, "150000_drive265_marks.log"), (1_600_000_000, 1_600_000_000))
    _rx.STORE = Store(d, Vendors(d, log=lambda *a: None), log=lambda *a: None)
    _rx.STORE.ingest_all()
    assert sorted((m["drive"], m["mark"]) for m in _rx.STORE.marks()) == [(264, 1), (265, 1), (265, 2)]
    _srv = _rx.ThreadingHTTPServer(("127.0.0.1", 0), _rx.Handler)
    threading.Thread(target=_srv.serve_forever, daemon=True).start()
    _rx.UI_OPEN = True
    def _post(path, body, hdr=True):
        req = urllib.request.Request(f"http://127.0.0.1:{_srv.server_port}{path}", data=json.dumps(body).encode(),
                                     headers={"Content-Type": "application/json", **({"X-AirWatch": "1"} if hdr else {})})
        try:
            with urllib.request.urlopen(req) as r:
                return r.status, json.loads(r.read())
        except urllib.error.HTTPError as e:
            return e.code, e.read()
    assert _post("/api/drive/delete", {"drive": 264, "confirm": 26})[0] == 400        # the typed number must match
    assert _post("/api/drive/delete", {"drive": 264, "confirm": 264}, hdr=False)[0] == 403   # not from another page
    code, r = _post("/api/drive/delete", {"drive": 264, "confirm": 264})
    # its mark, journal line, home Wi-Fi line and note: 4 records; rows: the mark, its line, the alert, the note
    assert code == 200 and r["records"] == 4 and r["rows"] == 4, (code, r)
    assert sorted((m["drive"], m["mark"]) for m in _rx.STORE.marks()) == [(265, 1), (265, 2)]
    assert [a["drive"] for a in _rx.STORE.journal()["alerts"]] == [265]
    assert open(os.path.join(day, "150000_drive265_marks.log")).read() == _mark(265, 1, 120, "00:11:22:33:44:02") + _mark(265, 2, 150, "00:11:22:33:44:03")
    assert open(os.path.join(day, "150000_drive265_homelog.log")).read() == "drive=265 joined\n"
    assert open(os.path.join(day, "150500_drive2640_homelog.log")).read() == "drive=2640 joined\n"
    _gone = os.path.join(d, r["moved_to"])
    # under a name of their own: the drive they belong to, so moving them back replaces nothing
    _out = glob.glob(os.path.join(_gone, "2026-12-22", "150000_drive264_deleted*_marks.log"))
    assert len(_out) == 1 and open(_out[0]).read() == _mark(264, 1, 300, "00:11:22:33:44:01"), os.listdir(os.path.join(_gone, "2026-12-22"))
    _nout = glob.glob(os.path.join(_gone, "notes", "20261222-150000-000000_deleted*_review_marks.log"))
    assert len(_nout) == 1 and open(_nout[0]).read().startswith("#NOTE drive=264 mark=1"), os.listdir(os.path.join(_gone, "notes"))
    # when the drive arrived is still known, for the kept file and the moved one
    assert os.path.getmtime(os.path.join(day, "150000_drive265_marks.log")) == os.path.getmtime(_out[0]) == 1_600_000_000
    # restoring: the folder's files back where they were, and a restart (a new Store reads them)
    _files = {p: os.path.join(d, os.path.relpath(p, _gone)) for p in glob.glob(os.path.join(_gone, "*", "*.log"))}
    assert len(_files) == 4 and not any(os.path.exists(t) for t in _files.values()), _files
    for _p, _t in _files.items():
        shutil.copy2(_p, _t)
    _back = Store(d, Vendors(d, log=lambda *a: None), log=lambda *a: None)
    _back.ingest_all()
    assert sorted((m["drive"], m["mark"], m["saw_effective"]) for m in _back.marks()) == [
        (264, 1, "NOTHING"), (265, 1, "POLICE"), (265, 2, "NOTHING")], _back.marks()
    assert sorted(a["drive"] for a in _back.journal()["alerts"]) == [264, 265]
    code, r = _post("/api/drive/delete", {"drive": 264, "confirm": 264})       # ... and deleted again for the rest
    assert code == 200 and r["records"] == 4, (code, r)
    assert not any(os.path.exists(t) for t in _files.values())
    # one mark: its block and its note go, the drive's other mark stays
    code, r = _post("/api/mark/delete", {"drive": 265, "mark": 2, "uptime": 150})
    assert code == 200 and r["records"] == 2, (code, r)
    assert [(m["drive"], m["mark"]) for m in _rx.STORE.marks()] == [(265, 1)]
    assert open(os.path.join(day, "150000_drive265_marks.log")).read() == _mark(265, 1, 120, "00:11:22:33:44:02")
    assert not os.path.exists(os.path.join(d, "notes", "20261222-150000-000000_review_marks.log"))   # emptied: removed
    assert _post("/api/mark/delete", {"drive": 265, "mark": 2})[0] == 404              # nothing left of it
    _again = Store(d, Vendors(d, log=lambda *a: None), log=lambda *a: None)              # a rebuild reads the logs again
    _again.ingest_all()
    assert [(m["drive"], m["mark"]) for m in _again.marks()] == [(265, 1)]
    assert _post("/api/drive/delete", {"drive": 264, "confirm": 264})[0] == 404
    # leftovers: the first delete moved whole files, taking another drive's records with them and
    # leaving its rows in the lists - a delete now clears those rows when nothing is left in the logs
    os.replace(os.path.join(day, "150000_drive265_marks.log"), os.path.join(d, "moved-away.log"))
    code, r = _post("/api/mark/delete", {"drive": 265, "mark": 1, "uptime": 120})
    assert code == 200 and r["records"] == 0 and r["rows"] == 2 and r["note"], (code, r)
    assert _rx.STORE.marks() == []
    code, r = _post("/api/drive/delete", {"drive": 265, "confirm": 265})       # its journal and home Wi-Fi lines
    assert code == 200 and r["records"] == 2, (code, r)
    # the raw copy of a damaged compressed upload goes along only when its whole log is moved out:
    # it can't be split by drive, so beside a log with other records left it stays
    _one, _two = os.path.join(day, "160000_drive270_marks.log"), os.path.join(day, "160100_drive270_marks.log")
    open(_one, "w").write(_mark(270, 1, 100, "00:11:22:33:44:04"))
    open(_two, "w").write(_mark(270, 2, 200, "00:11:22:33:44:05") + _mark(271, 1, 90, "00:11:22:33:44:06"))
    for _f, _raw in ((_one, b"AZ raw one"), (_two, b"AZ raw two")):
        open(_f + ".z", "wb").write(_raw)
    code, r = _post("/api/drive/delete", {"drive": 270, "confirm": 270})
    assert code == 200 and r["records"] == 2, (code, r)
    _zout = glob.glob(os.path.join(d, r["moved_to"], "2026-12-22", "*.z"))
    assert not os.path.exists(_one + ".z") and len(_zout) == 1 and open(_zout[0], "rb").read() == b"AZ raw one", _zout
    assert os.path.isfile(_zout[0][:-2]) and _zout[0].endswith("_marks.log.z"), _zout      # beside its moved log
    assert open(_two + ".z", "rb").read() == b"AZ raw two"
    _srv.shutdown()
    del os.environ["AIRWATCH_DB"]
print("delete a drive or a mark: by the drive number in each record, moved aside, index updated")

# The drive list's per-drive counts scan the whole full record: worked out once, then
# kept until an upload or a delete changes it.
with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as d:
    _day = os.path.join(d, "2026-12-23")
    os.makedirs(_day)
    def _stay(drive, last):
        p = os.path.join(_day, f"01000{last}_drive{drive}_seen.log")
        open(p, "w").write(
            f"#SEEN drive={drive} n={last} uptime=1900s lines=1 total=1 lost=0 time=2026-12-23T01:0{last}:00Z\n"
            f"BLE  00:0B:A5:00:00:0{last} addr=random rssi=-70 secs=5 start=700s dur=10s best_at=702s\n")
        return p
    _sc = Store(d, Vendors(d, log=lambda *a: None), log=lambda *a: None)
    assert _sc.ingest(_stay(310, 1)) == 1
    _one = {310: {"stays": 1, "devices": 1}}
    assert _sc.seen_counts() == _one
    _sc.db = None                                      # a second look must not read the database
    _got = _sc.seen_counts()
    assert _got == _one, _got
    _got[310]["stays"] = 99                            # each caller has its own copy
    assert _sc.seen_counts() == _one
    del _sc.db
    assert _sc.ingest(_stay(311, 2)) == 1
    assert _sc.seen_counts() == {**_one, 311: {"stays": 1, "devices": 1}}
    _sc.forget_drive(310)
    assert _sc.seen_counts() == {311: {"stays": 1, "devices": 1}}
print("per-drive counts of the full record: kept until an upload or delete")

# The full record (kind=seen): uploaded as stored compressed blocks, one row per
# stay (a progress line replaced by the later one), times from the block header,
# lookups by drive / address prefix / name, per-drive counts, the finder's
# baseline in 30 s windows (not near police presses, not what came with you),
# and a drive delete takes it too.
with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as d:
    os.environ["AIRWATCH_DB"] = os.path.join(d, "seen.db")
    import receiver as _rx
    import zlib as _z
    _rx.DATA, _rx.FIRMWARE = d, os.path.join(d, "firmware")
    _day = os.path.join(d, "2026-12-23")
    os.makedirs(_day)
    open(os.path.join(_day, "010000_drive300_marks.log"), "w").write(
        "#MARK drive=300 mark=1 saw=POLICE type=NO_ALERT uptime=600s heard=1 obs_dropped=0 phone_shed=0 seen=10 seen_lost=0 "
        "time=2026-12-23T00:43:20Z lat=40.50000 lon=-75.50000 mph=40 alerting=NONE\n"
        'WIFI 00:30:44:AA:BB:09 frames=B ch=6 rssi=-55 secs=9 ago=500ms first=9000ms ssid="ZZTEST-1234"\n')
    _rx.STORE = Store(d, Vendors(d, log=lambda *a: None), log=lambda *a: None)
    _rx.STORE.ingest_all()
    _srv = _rx.ThreadingHTTPServer(("127.0.0.1", 0), _rx.Handler)
    threading.Thread(target=_srv.serve_forever, daemon=True).start()
    _rx.UI_OPEN = True
    _rx.TOKEN = "t0ken"
    _base = f"http://127.0.0.1:{_srv.server_port}"
    def _blk(t):
        z = _z.compress(t.encode())
        return b"AZ\x01\x00" + len(z).to_bytes(4, "little") + z
    _b1 = ("#SEEN drive=300 n=1 uptime=1900s lines=4 total=4 lost=0 time=2026-12-23T01:05:00Z lat=40.6 lon=-75.6 mph=40\n"
           'WIFI 00:30:44:AA:BB:01 frames=B ch=6 rssi=-60 secs=20 start=1500s dur=40s best_at=1510s ssid="ZZTEST-1234" '
           "apch=6 at=40.55000,-75.55000 mph=41 from=40.54000,-75.54000\n"
           'BLE  11:22:33:44:55:66 addr=random rssi=-70 secs=5 start=700s dur=10s best_at=702s name="Gizmo" cid=004C\n'
           "BLE  AA:AA:AA:AA:AA:01 addr=random rssi=-40 secs=900 start=50s dur=1840s best_at=60s cid=004C ongoing=yes\n"
           "WIFI 00:30:44:AA:BB:02 frames=P ch=1 rssi=-80 secs=3 start=1800s dur=100s best_at=1850s probes=\"govt|HomeNet\" ongoing=yes\n")
    _b2 = ("#SEEN drive=300 n=2 uptime=2000s lines=1 total=5 lost=0 time=2026-12-23T01:06:40Z lat=40.6 lon=-75.6 mph=40\n"
           "WIFI 00:30:44:AA:BB:02 frames=P ch=1 rssi=-75 secs=6 start=1800s dur=180s best_at=1900s probes=\"govt|HomeNet\"\n")
    _body = _blk(_b1) + _blk(_b2)
    with urllib.request.urlopen(urllib.request.Request(_base + "/healthz")) as r:
        assert b"seen" in r.read().split()
    _req = urllib.request.Request(_base + "/upload?kind=seen&drive=300", data=_body, method="POST",
                                  headers={"X-AirWatch-Token": "t0ken", "X-AirWatch-Encoding": "zblocks"})
    assert urllib.request.urlopen(_req).read().decode() == f"OK {len(_body)} {_z.crc32(_body) & 0xFFFFFFFF:08x}"
    _saved = glob.glob(os.path.join(d, "*", "*_drive300_seen.log"))
    assert len(_saved) == 1 and open(_saved[0]).read() == _b1 + _b2
    import time as _time
    for _i in range(100):                    # the reply goes before the upload is indexed
        _rows = _rx.STORE.seen(drive=300)
        if len(_rows) == 4:
            break
        _time.sleep(0.05)
    assert sorted(r["mac"] for r in _rows) == ["00:30:44:AA:BB:01", "00:30:44:AA:BB:02", "11:22:33:44:55:66", "AA:AA:AA:AA:AA:01"]
    _p2 = next(r for r in _rows if r["mac"] == "00:30:44:AA:BB:02")
    assert _p2["dur"] == 180 and _p2["ongoing"] == 0 and _p2["best"] == -75 and _p2["probes"] == ["govt", "HomeNet"]
    _p1 = next(r for r in _rows if r["mac"] == "00:30:44:AA:BB:01")
    # power-on = 01:05:00 - 1900 s = 00:33:20, so start 1500 s is 00:58:20
    assert _p1["time"] == "2026-12-23T00:58:20Z" and (_p1["lat"], _p1["lon"]) == (40.55, -75.55) and _p1["from_lat"] == 40.54
    assert [r["mac"] for r in _rx.STORE.seen(mac="00:30:44")] == ["00:30:44:AA:BB:02", "00:30:44:AA:BB:01"]
    assert [r["mac"] for r in _rx.STORE.seen(q="Gizmo")] == ["11:22:33:44:55:66"]
    assert [r["mac"] for r in _rx.STORE.seen(q="govt")] == ["00:30:44:AA:BB:02"]
    _dr = next(x for x in _rx.STORE.drives() if x["drive"] == 300)
    assert (_dr["seen_stays"], _dr["seen_devices"]) == (4, 4)
    assert len(_rx.STORE.device("00:30:44:AA:BB:01")["seen"]) == 1
    def _api(path):
        req = urllib.request.Request(_base + path, headers={"X-AirWatch": "1"})
        try:
            with urllib.request.urlopen(req) as r:
                return r.status, json.loads(r.read())
        except urllib.error.HTTPError as e:
            return e.code, None
    assert _api("/api/seen")[0] == 400                       # unfiltered: it is too big
    assert len(_api("/api/seen?drive=300")[1]) == 4
    # the finder: ZZTEST at the police press, and in 2 of the 30 s windows away from it.
    # Windows counted: 1500-1540 s (2) and 1800-1980 s (7); the Gizmo stay (700 s) is within
    # 5 min of the press, and the one from 50 s came with you.
    _f = _rx.STORE.finder()
    assert _f["baseline_windows"] == 9 and _f["baseline_record_drives"] == 1, _f
    _c = next(c for c in _f["candidates"] if c["type"] == "Network name" and c["value"] == "ZZTEST-1234")
    assert (_c["police_marks"], _c["base_hits"], _c["base_of"]) == (1, 2, 9), _c
    # the MCP tool
    import importlib.util as _ilu2
    os.environ["AIRWATCH_URL"] = _base
    _ms = _ilu2.spec_from_file_location("aw_mcp_seen", os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "mcp", "airwatch_mcp.py"))
    _mm = _ilu2.module_from_spec(_ms)
    _ms.loader.exec_module(_mm)
    assert _mm.t_seen(mac="00:30:44:AA:BB:01")["count"] == 1
    assert _mm.t_device("00:30:44:AA:BB:02")["seen_total"] == 1
    # more stays than an answer lists: the counts and drives still cover every one
    _many = "00:0B:A5:00:00:77"
    with _rx.STORE.db() as c:
        c.executemany("INSERT INTO seen(drive, kind, mac, start, dur) VALUES(?, 'WIFI', ?, ?, 1)",
                      [(9000 + i // 3, _many, i) for i in range(1500)])
    _g, _sf = _mm.t_device(_many), _mm.t_seen(mac="00:0B:A5:00:00:77")
    assert (_g["seen_total"], _g["seen_drives"][0], _g["seen_drives"][-1], len(_g["seen"])) == (1500, 9000, 9499, 100), _g["seen_total"]
    assert (_sf["count"], _sf["drives"][0], len(_sf["stays"])) == (1500, 9000, 300) and "1500" in _sf["older_left_out"]
    assert "older_left_out" not in _mm.t_seen(mac=_many, limit=5000)
    assert _api("/api/seen_totals")[0] == 400                # filtered, as the rows are
    # an older receiver (no counts): the answer says that older stays may be missing
    _real = _mm.get
    def _old(path, raw=False, **query):
        if path == "api/seen_totals":
            raise RuntimeError("review server said 404: not found")
        out = _real(path, raw, **query)
        if path == "api/device":
            del out["seen_total"], out["seen_drives"]
        return out
    _mm.get = _old
    _g, _sf = _mm.t_device(_many), _mm.t_seen(mac=_many)
    assert _g["seen_total"] == 1000 and "lower bounds" in _g["seen_cut"], _g["seen_total"]
    assert _sf["count"] == 300 and "lower bounds" in _sf["older_left_out"]
    _mm.get = _real
    with _rx.STORE.db() as c:
        c.execute("DELETE FROM seen WHERE mac=?", (_many,))
    del os.environ["AIRWATCH_URL"]
    # a drive delete takes the full record too
    _dl = urllib.request.Request(_base + "/api/drive/delete", data=json.dumps({"drive": 300, "confirm": 300}).encode(),
                                 headers={"Content-Type": "application/json", "X-AirWatch": "1"})
    _r = json.loads(urllib.request.urlopen(_dl).read())
    assert _r["records"] == 3 and _r["rows"] == 6, _r          # the mark and both #SEEN blocks; 1 mark + 1 line + 4 stays
    assert _rx.STORE.seen(drive=300) == [] and not os.path.exists(_saved[0])
    _srv.shutdown()
    del os.environ["AIRWATCH_DB"]
print("full record: stored blocks, one row per stay, lookups, counts, finder windows, MCP, delete")

# Several cars, one receiver: a board's CAR_NAME (car=) puts its drives in that
# car's own range here (index x 1,000,000 + its own number), its text renumbered
# on arrival (the reply still confirms what the board sent), /drive answers in
# the car's own numbering, /firmware serves only that car's build, the page gets
# labels, names / owners are set from the page, and "5" deletes Accord drive 5.
with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as d:
    os.environ["AIRWATCH_DB"] = os.path.join(d, "cars.db")
    import receiver as _rx
    import zlib as _z
    import hashlib as _hl
    _rx.DATA, _rx.FIRMWARE = d, os.path.join(d, "firmware")
    _rx.STORE = Store(d, Vendors(d, log=lambda *a: None), log=lambda *a: None)
    _srv = _rx.ThreadingHTTPServer(("127.0.0.1", 0), _rx.Handler)
    threading.Thread(target=_srv.serve_forever, daemon=True).start()
    _rx.UI_OPEN = True
    _rx.TOKEN = "t0ken"
    _base = f"http://127.0.0.1:{_srv.server_port}"
    def _up(kind, drive, body, car=None, enc=None):
        q = f"/upload?kind={kind}&drive={drive}&mac=AA:BB:CC:00:00:0{1 if car else 2}" + (f"&car={car}" if car else "")
        h = {"X-AirWatch-Token": "t0ken", **({"X-AirWatch-Encoding": enc} if enc else {})}
        return urllib.request.urlopen(urllib.request.Request(_base + q, data=body, method="POST", headers=h)).read().decode()
    def _get(path, tok=True):
        req = urllib.request.Request(_base + path, headers={"X-AirWatch-Token": "t0ken"} if tok else {})
        try:
            with urllib.request.urlopen(req) as r:
                return r.status, r.read()
        except urllib.error.HTTPError as e:
            return e.code, e.read()
    _mk = lambda drv, mk: (f"#MARK drive={drv} mark={mk} saw=POLICE type=NO_ALERT uptime=300s heard=1 obs_dropped=0 "
                           f"time=2026-12-23T0{mk}:00:00Z lat=40.50000 lon=-75.50000 mph=30 alerting=NONE\n"
                           f'WIFI 00:11:22:33:44:5{mk} frames=B ch=6 rssi=-60 secs=5 ago=500ms first=9000ms ssid="Car{drv}"\n').encode()
    _first = _mk(272, 1)
    assert _up("marks", 272, _first) == f"OK {len(_first)} {_z.crc32(_first) & 0xFFFFFFFF:08x}"
    _acc = _mk(5, 2) + b"#NOTE drive=5 mark=2 saw=NOTHING\n"
    _zc = _z.compress(_acc)
    # zlib upload: the reply confirms the ORIGINAL text the board sent, before renumbering
    assert _up("marks", 5, _zc, car="Accord", enc="zlib") == f"OK {len(_acc)} {_z.crc32(_acc) & 0xFFFFFFFF:08x}"
    _jr = ("A drive=5 up=200 time=2026-12-23T02:00:00Z tier=LOW src=WIFI mac=00:30:44:00:00:05 best=-70 ch=6 dur=3 seen=3 "
           'label="Cradlepoint GW" why=[PRF_LO|]\n').encode()
    _up("alerts", 5, _jr, car="accord")
    _saved = sorted(glob.glob(os.path.join(d, "*", "*_drive1000005_marks.log")))
    assert len(_saved) == 1 and b"#MARK drive=1000005 mark=2" in open(_saved[0], "rb").read()
    assert b"#NOTE drive=1000005 mark=2" in open(_saved[0], "rb").read()
    assert b'ssid="Car5"' in open(_saved[0], "rb").read()                  # device lines untouched
    assert glob.glob(os.path.join(d, "*", "*_drive272_marks.log"))          # the first car: as before
    _cars = json.load(open(os.path.join(d, "cars.json")))["cars"]
    assert [(c["key"], c["index"]) for c in _cars] == [("", 0), ("accord", 1)] and _cars[1]["board"] == "AA:BB:CC:00:00:01"
    import time as _time
    for _i in range(100):
        if {m["drive"] for m in _rx.STORE.marks()} == {272, 1000005} and _rx.STORE.journal()["alerts"]:
            break
        _time.sleep(0.05)
    assert {m["drive"] for m in _rx.STORE.marks()} == {272, 1000005}
    assert [a["drive"] for a in _rx.STORE.journal()["alerts"]] == [1000005]
    # /drive: each car in its own numbering; a car not seen yet has none
    assert _get("/drive")[1].startswith(b"last=272 ")
    assert _get("/drive?car=accord")[1].startswith(b"last=5 ")
    assert _get("/drive?car=civic")[1] == b"last=0 at=0\n"
    # arrivals home: the newest 15, and each other car's newest however many came after it
    # (its stack margin is checked from there; no mark holds it)
    for _day, _n, _drv in [("2020-01-01", 2, 1000003)] + [("2020-01-02", 18, 200)]:
        os.makedirs(os.path.join(d, _day))
        for _i in range(_n):
            with open(os.path.join(d, _day, f"10{_i:02d}00_drive{_drv + _i}_arrival.log"), "w") as f:
                f.write(f"drive={_drv + _i} heard_to_join_start=3100 join=2400 loop_stack={900 + _i}\n")
    _ar = _rx.arrivals_read()
    assert [a["drive"] for a in _ar] == list(range(217, 202, -1)) + [1000004] and _ar[-1]["loop_stack"] == 901, _ar
    shutil.rmtree(os.path.join(d, "2020-01-01"))
    assert len(_rx.arrivals_read()) == 15                                  # a car that never came home: just the 15
    shutil.rmtree(os.path.join(d, "2020-01-02"))
    # /firmware: the board's own car's build, never another's
    os.makedirs(_rx.FIRMWARE, exist_ok=True)
    for _t, _b in (("current", b"FIRST" * 100), ("current-accord", b"ACCORD" * 100)):
        open(os.path.join(_rx.FIRMWARE, _t + ".bin"), "wb").write(_b)
        json.dump({"build": _t + ".1", "md5": _hl.md5(_b).hexdigest(), "size": len(_b), "chip": "s3"},
                  open(os.path.join(_rx.FIRMWARE, _t + ".json"), "w"))
    assert _get("/firmware?have=x")[1] == b"FIRST" * 100
    assert _get("/firmware?have=x&car=accord")[1] == b"ACCORD" * 100
    assert _get("/firmware?have=current-accord.1&car=accord")[0] == 204
    assert _get("/firmware?have=x&car=civic")[0] == 404                       # no build for that car: nothing
    assert not os.path.exists(os.path.join(_rx.FIRMWARE, "board-civic.json"))   # and no file for a car it doesn't know
    assert not glob.glob(os.path.join(_rx.FIRMWARE, "*.tmp"))
    assert json.load(open(os.path.join(_rx.FIRMWARE, "board-accord.json")))["have"] == "current-accord.1"
    assert os.stat(os.path.join(_rx.FIRMWARE, "board-accord.json")).st_mode & 0o777 == 0o644   # not owner-only
    # the page: labels, names and owners
    def _papi(path, body=None):
        req = urllib.request.Request(_base + path, data=None if body is None else json.dumps(body).encode(),
                                     headers={"Content-Type": "application/json", "X-AirWatch": "1"})
        with urllib.request.urlopen(req) as r:
            return json.loads(r.read())
    _papi("/api/cars", {"key": "", "name": "Element", "owner": "Alex"})
    _cl = _papi("/api/cars", {"key": "accord", "name": "Accord", "owner": "Brittney"})
    assert [(c["label"], c["owner"], c["first_drive"]) for c in _cl] == [("Element", "Alex", 1), ("Accord", "Brittney", 1000001)]
    assert _cl[1]["build"]["build"] == "current-accord.1" and _cl[1]["runs"]["have"] == "current-accord.1"
    # a car's own build by hand (first install), only for a car that exists
    def _dl_fw(path):
        try:
            with urllib.request.urlopen(urllib.request.Request(      # the token: the page is open, the image never is
                    _base + path, headers={"X-AirWatch": "1", "X-AirWatch-Token": "t0ken"})) as r:
                return r.status, r.read()
        except urllib.error.HTTPError as e:
            return e.code, b""
    assert _dl_fw("/firmware/current-accord.bin") == (200, b"ACCORD" * 100)
    assert _dl_fw("/firmware/current.bin") == (200, b"FIRST" * 100)
    assert _dl_fw("/firmware/current-civic.bin")[0] == 404 and _dl_fw("/firmware/current-..%2fx.bin")[0] == 404
    _dl = {r["drive"]: r for r in _papi("/api/drives")}
    assert (_dl[1000005]["label"], _dl[1000005]["owner"], _dl[272]["label"]) == ("Accord 5", "Brittney", "Element 272")
    assert [r["drive"] for r in _papi("/api/drives")] == [1000005, 272]       # newest first by time
    # deleting Accord drive 5 by its own number
    _r = _papi("/api/drive/delete", {"drive": 1000005, "confirm": 5})
    assert _r["records"] == 6, _r            # its mark, note and journal line: in the day's files and the all-*.log copies
    assert {m["drive"] for m in _rx.STORE.marks()} == {272}
    # the builder: a car's file on top of secrets.h
    _bs = _ilu.spec_from_file_location("aw_builder", os.path.join(os.path.dirname(os.path.abspath(__file__)), "builder", "builder.py"))
    _bm = _ilu.module_from_spec(_bs)
    _bs.loader.exec_module(_bm)
    _cs = _bm.car_secrets(b'#define OLED_TALL 1\n', "accord", b'#define OLED_TALL 0\n#define CAR_NAME "x"\nint junk;\n#undef HOME_GATEWAY\n')
    assert _cs.endswith(b'#undef OLED_TALL\n#define OLED_TALL 0\n#undef HOME_GATEWAY\n#undef CAR_NAME\n#define CAR_NAME "accord"\n')
    assert b"junk" not in _cs
    _cs = _bm.car_secrets(b"", "accord", b'#define HOME_STATIC_IP \\\n  "192.0.2.10"\n')   # a continued #define
    assert re.search(rb'#define HOME_STATIC_IP\s+"192\.0\.2\.10"\n', _cs), _cs
    # comments are not settings: a #define inside /* */ was applied, an #undef with a comment dropped
    _cs = _bm.car_secrets(b"", "accord",
                          b"/* not yet:\n#define ALERT_SOUND 2\n*/\n"
                          b"#undef HOME_STATIC_IP   // DHCP for this one\n"
                          b"#undef HOME_GATEWAY /* the same */\n"
                          b"  /* 0.91\" screen */ #define OLED_TALL 0 // don't flip\n"
                          b"// #define ENABLE_LINK 1 /*\n"
                          b"#define ENABLE_LINK 0 /* why: no\n   helper boards */\n"
                          b'#define UPLOAD_URL "http://192.0.2.7/x/*a*/" // "old" one\n'
                          b"#define SEP '\"' // quote\r\n"
                          b"// continued \\\n#define OLED_FLIP 1\n")
    assert _cs.split(b"(cars/accord.h) ----\n")[1] == (
        b"#undef HOME_STATIC_IP\n#undef HOME_GATEWAY\n#undef OLED_TALL\n#define OLED_TALL 0\n"
        b"#undef ENABLE_LINK\n#define ENABLE_LINK 0\n"
        b'#undef UPLOAD_URL\n#define UPLOAD_URL "http://192.0.2.7/x/*a*/"\n'
        b"#undef SEP\n#define SEP '\"'\n"
        b'#undef CAR_NAME\n#define CAR_NAME "accord"\n'), _cs
    # a comment that is never closed stops the build, as it would in secrets.h
    _cs = _bm.car_secrets(b"", "accord", b"#define OLED_TALL 0\n/* not yet:\n#define ALERT_SOUND 2\n")
    assert b"ALERT_SOUND" not in _cs and b'#error "cars/accord.h: a /* comment is never closed"' in _cs, _cs
    # ... and says so after the scrubbing of compiler output: an #error holds no setting to hide
    _out = _bm.scrub('secrets.h:4:2: error: #error "cars/accord.h: a /* comment is never closed"', _cs)
    assert "a /* comment is never closed" in _out and "<secrets.h>" not in _out, _out
    # a file saved "UTF-8 with BOM": the mark is no part of the first line. A #define there was
    # dropped, and the car was built with secrets.h's value while the builder said "built"
    _bom = b"\xef\xbb\xbf"
    _cs = _bm.car_secrets(b"#define ENABLE_LINK 1\n", "accord", _bom + b"#define ENABLE_LINK 0\n#define OLED_TALL 0\n")
    assert b"#undef ENABLE_LINK\n#define ENABLE_LINK 0\n" in _cs, _cs
    # ... and in secrets.h a first line is scrubbed as what it is: a define keeps its value hidden
    # without quotes, and a comment that names a setting hides none of the compiler's words
    _out = _bm.scrub("error: 'abcdwxyz' was not declared", _bom + b"#define MY_KEY abcdwxyz\n")
    assert _out == "error: '<MY_KEY>' was not declared", _out
    _out = _bm.scrub("error: your network is down", _bom + b"// HOME_WIFI_SSID is your network\n")
    assert _out == "error: your network is down", _out
    # a secrets.h that is a folder (Docker made it: the file was missing at the first start) is
    # reported as that, with what to do; a missing file still says "no secrets.h". Neither builds anything.
    _bkeep = (_bm.SECRETS, _bm.OUT)
    _bm.OUT = os.path.join(d, "bfw")
    _bm.SECRETS = os.path.join(d, "bstack", "secrets.h")
    os.makedirs(_bm.SECRETS)
    open(os.path.join(_bm.SECRETS, "secrets.h"), "w").close()   # the file copied "next to the compose file" lands inside
    assert _bm.check_once() is None
    _bst = json.load(open(os.path.join(_bm.OUT, "status.json")))
    assert _bst["result"] == "waiting" and "is a folder" in _bst["error"] and "--force-recreate" in _bst["error"], _bst
    assert "no secrets.h" not in _bst["error"]
    _bm.SECRETS = os.path.join(d, "bstack", "missing.h")
    assert _bm.check_once() is None
    _bst = json.load(open(os.path.join(_bm.OUT, "status.json")))
    assert _bst["result"] == "waiting" and _bst["error"].startswith("no secrets.h at "), _bst
    _bm.SECRETS, _bm.OUT = _bkeep
    # ... and a failed build's compiler output never carries what secrets.h holds
    _sec = b'#define HOME_WIFI_PASSWORD "hunter2-wifi"\n  #define UPLOAD_TOKEN "tok\\"en9"\n#define OLED_TALL 1\n#define QUIET_ROUTERS "00:30:44:12:34:56@37.12345,-77.12345"\n'
    _out = _bm.scrub('secrets.h:3: error: expected ; in WiFi.begin("home", "hunter2-wifi") / "tok\\"en9" tok"en9 at 37.12345,-77.12345 size 1', _sec)
    assert "hunter2" not in _out and "en9" not in _out and "37.12345" not in _out, _out
    assert "<HOME_WIFI_PASSWORD>" in _out and "<UPLOAD_TOKEN>" in _out and "size 1" in _out, _out
    assert _bm.scrub("plain error", b"") == "plain error"
    # The builder's result for each extra car (status_current-<car>.json) reaches the page and
    # the MCP overview: a failed build of a second car was written and never read.
    _bm.OUT = _rx.FIRMWARE
    _bm.status("failed", "current-accord", build="aaa1111.0001", chip="s3", error="cars/accord.h:2: error: missing quote")
    _bm.status("failed", "current-civic", build="aaa1111.0002", chip="s3", error="cars/civic.h:1: error: bad define")
    _bm.status("built", "bt", build="b.1")                       # a helper's result is not a car's
    _fw = _papi("/api/firmware")
    assert sorted(_fw["builder_cars"]) == ["accord", "civic"], _fw["builder_cars"]
    _acc_car = next(c for c in _fw["cars"] if c["key"] == "accord")
    assert _acc_car["builder"]["result"] == "failed" and "missing quote" in _acc_car["builder"]["error"]
    assert "builder" not in _fw["cars"][0]                       # the first car: status.json, as before
    assert _fw["builder_cars"]["civic"]["build"] == "aaa1111.0002"   # a car whose board has never come home
    _mm.URL = _base                                              # the MCP module loaded above, at this server
    _bad = _mm.t_overview()["builds_failed"]
    assert [(b["what"], b["build"]) for b in _bad] == [("car accord", "aaa1111.0001"), ("car civic", "aaa1111.0002")], _bad
    # ... and that new car's first build can be fetched by hand (it was "no such car" until its first upload)
    open(os.path.join(_rx.FIRMWARE, "current-civic.bin"), "wb").write(b"CIVIC" * 100)
    json.dump({"build": "civic.1", "md5": _hl.md5(b"CIVIC" * 100).hexdigest(), "size": 500, "chip": "s3"},
              open(os.path.join(_rx.FIRMWARE, "current-civic.json"), "w"))
    assert _dl_fw("/firmware/current-civic.bin") == (200, b"CIVIC" * 100)
    assert _dl_fw("/firmware/current-nocar.bin")[0] == 404
    _bm.forget_cars({"accord"})                                  # civic.h was removed from cars/: its result goes
    assert sorted(_papi("/api/firmware")["builder_cars"]) == ["accord"]
    assert os.path.exists(os.path.join(_rx.FIRMWARE, "status_bt.json"))
    # a value written wrongly is the one the compiler quotes: no closing quote, no opening
    # one, single quotes, none at all, an address the compiler reads as a comment
    for _def, _shown, _secret in (
            (b'#define HOME_WIFI_PASSWORD  "correct-horse-battery\n', '2 | #define HOME_WIFI_PASSWORD  "correct-horse-battery', "horse"),
            (b'#define P correct-horse-battery"\r\n', 'error: correct-horse-battery" here', "horse"),
            (b"#define P 'web-pass-9911'\n", "warning: character constant too long: 'web-pass-9911'", "9911"),
            (b'#define P hunter2wifi   // the wifi\n', "error: 'hunter2wifi' was not declared in this scope", "hunter2"),
            (b'#define P "pw12 // short\n', 'missing terminating " character: "pw12 // short', "pw12"),
            (b'#define P "http://192.0.2.7:8077/upload\n', '#define P "http://192.0.2.7:8077/upload', "192.0.2.7"),
            (b'#define P "tok\\"\n', 'missing terminating " character: "tok\\"', "tok\\"),
            (b'#define P 00:0B:A5:00:00:01@37.12345,-77.12345; 00:0B:A5:00:00:02@37.2,-77.3\n', "error at 00:0B:A5:00:00:02", "A5:00")):
        _out = _bm.scrub("secrets.h:2:29: " + _shown, _def)
        assert _secret not in _out and "<" in _out and "secrets.h:2:29: " in _out, (_def, _out)
    # ... while a setting that is a number, a switch or another setting's name leaves the text alone
    _txt = "sketch.ino:1500: error: 'true' default 115200 37.12345f LED_BUILTIN OTHER and the car's own name"
    assert _bm.scrub(_txt, b'#define A true\n#define AUTO_UPDATE 115200\n#define HOME_LAT 37.12345f\n#define OLED_TALL LED_BUILTIN\n'
                     b'#define OLED_FLIP OTHER\n#define OTHER default\n#define F "good-value" // the car\'s own name\n') == _txt
    # which setting it is decides that, not what the value looks like: a password of digits, a
    # token in capitals or in hex with the quotes forgotten is the commonest mistake of all
    for _def, _shown, _secrets in (
            (b'#define HOME_WIFI_PASSWORD  48151623\n', "2 | #define HOME_WIFI_PASSWORD  48151623\nerror: invalid conversion from 'int' (48151623)", ["48151623"]),
            (b'#define HOME_WIFI_PASSWORD 0048151623   // home\n', "error: invalid digit \"8\" in octal constant 0048151623", ["48151623"]),
            (b'#define UPLOAD_TOKEN A1B2C3D4E5F6A7B8\n', "error: 'A1B2C3D4E5F6A7B8' was not declared in this scope", ["A1B2C3"]),
            (b'#define UPLOAD_TOKEN 0x9f8e7d6c5b4a\n', "error: invalid conversion from 'long int' 0x9f8e7d6c5b4a", ["9f8e7d"]),
            (b'#define HOME_WIFI_PASSWORD SUNFLOWER\n', "error: 'SUNFLOWER' was not declared in this scope", ["SUNFLOWER"]),
            (b'#define ROAD_AP_PASSWORD default\n', "2 | #define ROAD_AP_PASSWORD default", ["default"]),
            (b'#define MY_OWN_SETTING 48151623\n', "note: in expansion of 48151623", ["48151623"]),      # a name not known here
            # without quotes the compiler reads code, and names it piece by piece
            (b'#define HOME_WIFI_PASSWORD correct-horse-battery\n',
             "error: 'correct' was not declared\nerror: 'horse' was not declared\nerror: 'battery' was not declared", ["correct", "horse", "battery"]),
            (b'#define HOME_WIFI_PASSWORD \xe2\x80\x9ccorrect-horse-battery\xe2\x80\x9d\n',
             "error: extended character \u201c is not valid\nerror: 'correct' was not declared\nerror: 'battery' was not declared", ["correct", "battery"]),
            (b'#define UPLOAD_URL http://192.0.2.7:8077/upload\n', "2 | #define UPLOAD_URL http://192.0.2.7:8077/upload", ["192.0.2.7", "8077"]),
            # lines that are no well-formed #define: no space after the name, the value on the next
            # line, the directive mistyped, the value declared, a line that names no setting at all
            (b'#define HOME_WIFI_PASSWORD"correct-horse-battery\n', '2 | #define HOME_WIFI_PASSWORD"correct-horse-battery', ["horse"]),
            (b'#define HOME_WIFI_PASSWORD  \\\n   "correct-horse-battery\n', '3 |    "correct-horse-battery', ["horse"]),
            (b'#define HOME_WIFI_PASSWORD  \\\r\n   48151623\r\n', "3 |    48151623", ["48151623"]),
            (b'#defin HOME_WIFI_PASSWORD "correct-horse-battery"\n', '2 | #defin HOME_WIFI_PASSWORD "correct-horse-battery"', ["horse"]),
            (b'#defin HOME_WIFI_PASSWORD 48151623\n', "2 | #defin HOME_WIFI_PASSWORD 48151623", ["48151623"]),
            (b'const char* HOME_WIFI_PASSWORD = "correct-horse-battery;\n', '2 | const char* HOME_WIFI_PASSWORD = "correct-horse-battery;', ["horse"]),
            (b'const char* pw = "correct-horse-battery;\n', 'missing terminating " character: "correct-horse-battery;', ["horse"])):
        _out = _bm.scrub("secrets.h:2:29: " + _shown, b'#define HOME_WIFI_SSID "a-network"\n' + _def)
        assert not [x for x in _secrets if x in _out] and "<" in _out and "secrets.h:2:29: " in _out, (_def, _out)
    # ... and the two lists of settings are secrets.example.h's: a text setting added there
    # and not here would have its number or capitals let through again
    with open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "airwatch_v2", "secrets.example.h"), encoding="utf-8") as _f:
        for _n, _v in re.findall(r"^\s*(?://\s*)?#define\s+(\w+)\s+(\S)", _f.read(), re.M):
            assert (_n in _bm._TEXT) if _v == '"' else (_bm._NUMERIC.fullmatch(_n) and _n not in _bm._TEXT), _n
    # cut to its last 1,500 characters only after that: a token lying across the cut kept its end
    _tok = "0123456789abcdef" * 3
    with open(os.path.join(d, "fails.sh"), "w") as _f:
        _f.write(f"printf '%400s#define UPLOAD_TOKEN \"{_tok}\"\\n%1470s' x y; exit 1\n")
    try:
        _bm.run("sh", os.path.join(d, "fails.sh"))
        raise AssertionError("the command should have failed")
    except RuntimeError as _e:
        assert _tok not in str(_e) and _tok[-20:] in str(_e) and len(str(_e)) < 1600      # without the secrets: its end, as before
    try:
        _bm.run("sh", os.path.join(d, "fails.sh"), secrets=f'#define UPLOAD_TOKEN "{_tok}"\n'.encode())
        raise AssertionError("the command should have failed")
    except RuntimeError as _e:
        assert _tok[-20:] not in str(_e) and "abcdef" not in str(_e) and len(str(_e)) < 1600, str(_e)[:80]
    assert 'secrets=secrets if t["secrets"] else b"")' in open(_bs.origin, encoding="utf-8").read()   # the compile is run that way
    _srv.shutdown()
    del os.environ["AIRWATCH_DB"]
# the review page, drawn with two cars: no internal drive number anywhere on it
import shutil as _sh
if _sh.which("node"):
    import subprocess as _sp
    _pt = _sp.run(["node", os.path.join(os.path.dirname(os.path.abspath(__file__)), "page_test.js")],
                  capture_output=True, text=True, timeout=60)
    assert _pt.returncode == 0, _pt.stdout + _pt.stderr
    print(_pt.stdout.strip())
else:
    print("node not installed: review page check skipped")
print("cars: own drive ranges, renumbered on arrival, per-car drive sync and builds, labels, delete, builder")
# A board that had counted two drives before it first reached the receiver (drive 1 out, a join that
# failed and restarted it, drive 2): both are renumbered, in order, after the last drive here (240).
# Only "was" used to be, and drive 1 was filed with a long-gone drive 1. tools/drive_test.cpp holds
# the board to the same numbers.
import receiver as _rcr
_two = (b'#MARK drive=1 mark=1 saw=POLICE\nWIFI 00:0B:A5:00:00:01 ssid="drive=1"\nA drive=1 up=600 mac=00:0B:A5:00:00:01\n'
        b'#MARK drive=2 mark=1 saw=NOTHING\n#SEEN drive=3 n=1\n#MARK drive=242 mark=2\n')
_moved = _rcr.remap_drives(_two, 0, 2, 242, 1)
assert _moved.count(b"drive=241") == 2 and _moved.count(b"drive=242") == 2 and b"#SEEN drive=3 " in _moved, _moved
assert b'ssid="drive=1"' in _moved and b"#MARK drive=1 " not in _moved and b"#MARK drive=2 " not in _moved, _moved
assert _rcr.remap_drives(_two, 0, 2, 242) == _rcr.remap_drives(_two, 0, 2, 242, 0) == _rcr.remap_drives(_two, 0, 2, 242, 2)
assert b"#MARK drive=1 " in _rcr.remap_drives(_two, 0, 2, 242)            # an older board sends no range: as before
assert _rcr.remap_drives(_two, 0, 2, 242, 9) == _rcr.remap_drives(_two, 0, 2, 242)   # a range that does not fit is ignored
assert _rcr.remap_drives(_two, 0, 2, 1, 1) == _rcr.remap_drives(_two, 0, 2, 1)       # ... as is one that would reach drive 0
_moved = _rcr.remap_drives(_two, 2, 2, 242, 1)                 # a second car: the range, then into its own
assert _moved.count(b"drive=%d" % (2 * _rcr.CAR_SPAN + 241)) == 2 and _moved.count(b"drive=%d" % (2 * _rcr.CAR_SPAN + 242)) == 2
print("renumbered drives: every drive a new board counted before it reached the receiver, not only the last")

# Review fixes: deleting a drive takes its records out of the all-*.log running
# copies too, and an upload that unpacks past its limit stops there (kept raw).
with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as d:
    os.environ["AIRWATCH_DB"] = os.path.join(d, "rf.db")
    import receiver as _rx
    import zlib as _z
    _rx.DATA, _rx.FIRMWARE = d, os.path.join(d, "firmware")
    _rx.STORE = Store(d, Vendors(d, log=lambda *a: None), log=lambda *a: None)
    _srv = _rx.ThreadingHTTPServer(("127.0.0.1", 0), _rx.Handler)
    threading.Thread(target=_srv.serve_forever, daemon=True).start()
    _rx.UI_OPEN, _rx.TOKEN = True, "t0ken"
    _base = f"http://127.0.0.1:{_srv.server_port}"
    for _drv in (400, 401):
        _b = (f"#MARK drive={_drv} mark=1 saw=POLICE type=NO_ALERT uptime=300s heard=1 obs_dropped=0 "
              f"time=2026-12-23T03:00:00Z alerting=NONE\nWIFI 00:11:22:33:44:55 frames=B ch=6 rssi=-60 secs=5 ago=1ms first=9000ms\n").encode()
        urllib.request.urlopen(urllib.request.Request(_base + f"/upload?kind=marks&drive={_drv}", data=_b, method="POST",
                                                      headers={"X-AirWatch-Token": "t0ken"})).read()
    assert open(os.path.join(d, "all-marks.log")).read().count("#MARK") == 2
    import time as _time
    for _i in range(100):
        if len(_rx.STORE.marks()) == 2:
            break
        _time.sleep(0.05)
    _req = urllib.request.Request(_base + "/api/drive/delete", data=json.dumps({"drive": 400, "confirm": 400}).encode(),
                                  headers={"Content-Type": "application/json", "X-AirWatch": "1"})
    _r = json.loads(urllib.request.urlopen(_req).read())
    assert _r["records"] == 2, _r                         # the day's file and the running copy
    _all = open(os.path.join(d, "all-marks.log")).read()
    assert "drive=400" not in _all and "drive=401" in _all
    assert "drive=400" in open(os.path.join(d, _r["moved_to"], "all-marks.log")).read()
    _srv.shutdown()
    del os.environ["AIRWATCH_DB"]
    _blk = lambda t: b"AZ\x01\x00" + len(_z.compress(t)).to_bytes(4, "little") + _z.compress(t)
    _t, _i2 = _rx.zlog_unpack(_blk(b"x" * 1000) + _blk(b"y" * 1000), 1500)
    assert _i2.get("over") and _t.startswith(b"x" * 1000) and len(_t) <= 1500, (_i2, len(_t))
# Receiver fixes: an upload is under its name only when it is whole; the second
# log of one second (_2.log) is shown and exported; nothing heard at a police
# press, and no spot near one, is quieted without the second question, also
# after one drive; an export is every drive asked for or a refusal; an open
# page never hands out the firmware image without the token.
with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as d:
    os.environ["AIRWATCH_DB"] = os.path.join(d, "rv.db")
    import receiver as _rx
    _rx.DATA, _rx.FIRMWARE = d, os.path.join(d, "firmware")
    _rx.QUIET, _rx.KEEP, _rx.FORGET = (os.path.join(d, "quiet.txt"), os.path.join(d, "keep.txt"),
                                       os.path.join(d, "forget.txt"))
    _rx.STORE = Store(d, Vendors(d, log=lambda *a: None), log=lambda *a: None)
    _srv = _rx.ThreadingHTTPServer(("127.0.0.1", 0), _rx.Handler)
    threading.Thread(target=_srv.serve_forever, daemon=True).start()
    _rx.UI_OPEN, _rx.TOKEN = True, "t0ken"
    _base = f"http://127.0.0.1:{_srv.server_port}"

    def _ask(path, data=None, headers=None):
        try:
            with urllib.request.urlopen(urllib.request.Request(_base + path, data=data, headers=headers or {})) as r:
                return r.status, r.read(), r.headers
        except urllib.error.HTTPError as e:
            return e.code, e.read(), e.headers

    # a write that fails part-way leaves nothing behind: no upload name, no running copy
    _days = lambda: sorted(fn for dd in glob.glob(os.path.join(d, "20*")) for fn in os.listdir(dd))
    try:
        _rx.Handler.save_upload(None, "marks", "600", "not bytes: the write fails after the file is open")
        raise AssertionError("the write should have failed")
    except TypeError:
        pass
    assert _days() == [] and not os.path.exists(os.path.join(d, "all-marks.log")), _days()
    # one a power cut left is removed at start, and the board's whole copy then goes in
    _day = glob.glob(os.path.join(d, "20*"))[0]
    with open(os.path.join(_day, "101010_drive600_marks.log.tmp"), "w") as _f:
        _f.write("#MARK drive=600 mark=1 saw=POL")
    assert _rx.upload_leftovers_remove() == 1 and _days() == []
    _b = (b"#MARK drive=600 mark=1 saw=POLICE type=DURING_ALERT uptime=300s heard=1 obs_dropped=0 "
          b"time=2026-12-23T03:00:00Z lat=37.50010 lon=-77.50010 mph=0 alerting=LOW lead=\"Cradlepoint GW\"\n"
          b"ALERT 00:30:44:AA:BB:01 tier=LOW src=WIFI rssi=-61 ch=6 ago=500ms seen=9 in_range_for=40s beeped=yes "
          b"label=\"Cradlepoint GW\" best=-61 why=[PRF_LO|]\n")
    assert _ask("/upload?kind=marks&drive=600", _b, {"X-AirWatch-Token": "t0ken"})[1].startswith(b"OK ")
    assert len(_days()) == 1 and _days()[0].endswith("_drive600_marks.log"), _days()
    assert open(os.path.join(d, "all-marks.log"), "rb").read() == _b
    for _i in range(100):
        if len(_rx.STORE.marks()) == 1:
            break
        time.sleep(0.05)

    # quieting: the device alerted on this one drive only, at the police press
    _page = {"Content-Type": "application/json", "X-AirWatch": "1"}
    _add = lambda mac, lat, lon, **kw: _ask("/api/quiet", json.dumps(
        dict({"add": {"mac": mac, "lat": lat, "lon": lon}}, **kw)).encode(), _page)
    assert not _rx.STORE.fixed()                                   # one drive: fixed() knows nothing of it
    assert _add("00:30:44:AA:BB:01", 38.5, -77.5)[0] == 409        # heard at the press, wherever it is quieted
    assert _add("00:11:22:33:44:77", 37.5002, -77.5002)[0] == 409  # another device, at the spot of the press
    assert _add("00:30:44:AA:BB:02", 38.5, -77.5)[0] == 409        # its other radio (a sibling address)
    assert _add("00:11:22:33:44:77", 38.5, -77.5)[0] == 200        # and away from it: no question
    assert _add("00:30:44:AA:BB:01", 37.5002, -77.5002, force=True)[0] == 200    # confirmed twice on the page
    assert [e["mac"] for e in _rx.quiet_read()] == ["00:11:22:33:44:77", "00:30:44:AA:BB:01"], _rx.quiet_read()

    # the second homelog / resets / arrival file of one second is read like the first
    for _kind, _one, _two in (("homelog", "drive=600 up=900s PENDING-COPY", "drive=600 up=950s LIVE-FILE"),
                              ("resets", "drive=600 PENDING reset: brownout", "drive=600 LIVE reset: panic"),
                              ("arrival", "drive=599 join=900 upload=100", "drive=600 join=800 upload=200")):
        for _n, _t in ((f"101500_drive600_{_kind}.log", _one), (f"101500_drive600_{_kind}_2.log", _two)):
            with open(os.path.join(_day, _n), "w") as _f:
                _f.write(_t + "\n")
    assert [l["line"] for l in _rx._log_lines("homelog", 50)] == ["drive=600 up=950s LIVE-FILE", "drive=600 up=900s PENDING-COPY"]
    assert [l["line"] for l in _rx._log_lines("resets", 50)] == ["drive=600 LIVE reset: panic", "drive=600 PENDING reset: brownout"]
    assert [(a["drive"], a["join_ms"]) for a in _rx.arrivals_read()] == [(600, 800), (599, 900)], _rx.arrivals_read()
    _x = _rx.STORE.export([600])
    assert "LIVE-FILE" in _x and "PENDING-COPY" in _x and "LIVE reset: panic" in _x and "join=800" in _x, _x

    # export: all 260 drives asked for are in it (it kept the first 200), named by lowest and highest
    with open(os.path.join(_day, "101600_drive1000_alerts.log"), "w") as _f:
        _f.write("".join(f"A drive={_n} up=5 time=2026-12-23T04:00:00Z tier=LOW src=WIFI mac=00:30:44:43:00:09 best=-80 "
                         f'ch=6 dur=10 seen=3 label="Cradlepoint GW" why=[PRF_LO|]\n' for _n in range(1000, 1260)))
    _rx.STORE.ingest_all()
    _c, _x, _h = _ask("/export?drives=" + ",".join(map(str, range(1259, 999, -1))))      # newest first, as the page sends
    assert _c == 200 and _x.count(b"\nA drive=") == 260 and b"A drive=1000 " in _x, (_c, _x.count(b"\nA drive="))
    assert 'filename="airwatch-drives-1000-1259.txt"' in _h["Content-Disposition"], _h["Content-Disposition"]
    _was_max, _rx.EXPORT_MAX_DRIVES = _rx.EXPORT_MAX_DRIVES, 100
    _c, _x, _h = _ask("/export?drives=" + ",".join(map(str, range(1000, 1260))))
    assert _c == 400 and b"too many drives" in _x and b"100" in _x, (_c, _x)                # said, not cut short
    _rx.EXPORT_MAX_DRIVES = _was_max

    # the firmware image holds the passwords: an open page asks for the upload token
    os.makedirs(_rx.FIRMWARE, exist_ok=True)
    _img = b"\xe9 image with the passwords in it"
    with open(os.path.join(_rx.FIRMWARE, "current.bin"), "wb") as _f:
        _f.write(_img)
    with open(os.path.join(_rx.FIRMWARE, "current.json"), "w") as _f:
        json.dump({"build": "b1", "md5": hashlib.md5(_img).hexdigest(), "size": len(_img)}, _f)
    _basic = lambda pw: {"Authorization": "Basic " + base64.b64encode(b"me:" + pw.encode()).decode()}
    _c, _x, _h = _ask("/firmware/current.bin")
    assert _c == 401 and _x == b"" and "upload token" in _h["WWW-Authenticate"], (_c, _x)
    assert _ask("/firmware/current.bin", headers=_basic("wrong"))[0] == 401
    assert _ask("/firmware/current.bin", headers={"X-AirWatch-Token": "wrong"})[0] == 401
    assert _ask("/firmware/current.bin", headers=_basic("t0ken"))[:2] == (200, _img)       # the page's link, asked once
    assert _ask("/firmware/current.bin", headers={"X-AirWatch-Token": "t0ken"})[:2] == (200, _img)
    assert _ask("/api/summary")[0] == 200                          # the open page itself: as before
    # a token with an accented letter: the board sends its UTF-8 bytes, and those are compared
    _rx.TOKEN = "cl\u00e9-t0ken-\u00fc"
    try:
        _wire = {"X-AirWatch-Token": _rx.TOKEN.encode("utf-8").decode("latin-1")}    # urllib writes one byte per character
        assert _ask("/drive?mac=AA:BB:CC:00:00:09", headers=_wire)[0] == 200
        assert _ask("/firmware/current.bin", headers=_wire)[:2] == (200, _img)
        assert _ask("/firmware/current.bin", headers=_basic(_rx.TOKEN))[:2] == (200, _img)
        for _bad in ({"X-AirWatch-Token": "cle-t0ken-u"}, {"X-AirWatch-Token": _rx.TOKEN.encode("latin-1").decode("latin-1")}, {}):
            assert _ask("/drive?mac=AA:BB:CC:00:00:09", headers=_bad)[0] == 403
            assert _ask("/firmware/current.bin", headers=_bad)[0] == 401
    finally:
        _rx.TOKEN = "t0ken"
    _rx.UI_PASSWORD = "pw"                                         # with a page password: that one, as before
    try:
        assert _ask("/firmware/current.bin")[0] == 401 and _ask("/firmware/current.bin", headers=_basic("t0ken"))[0] == 401
        assert _ask("/firmware/current.bin", headers=_basic("pw"))[:2] == (200, _img)
    finally:
        _rx.UI_PASSWORD = ""
    _srv.shutdown()
    del os.environ["AIRWATCH_DB"]
print("receiver fixes: whole uploads only, _2.log files, police guard after one drive, full export, image needs the token")
# net=: a network's settings, with its maker, are one more detail the finder counts,
# in marks and in the full record alike
with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as _d:
    _files = {
        "120000_drive500_marks.log":
            "#MARK drive=500 mark=1 saw=POLICE type=NO_ALERT uptime=900s heard=3 obs_dropped=0 time=2026-12-01T12:15:00Z lat=40.6 lon=-75.4 mph=5 alerting=NONE\n"
            'WIFI 00:30:44:AA:00:01 frames=B ch=149 rssi=-60 secs=9 ago=500ms first=9000ms net=20/psk apch=149 hidden=yes\n'
            'WIFI 02:30:44:AA:00:02 frames=B ch=149 rssi=-60 secs=9 ago=500ms first=9000ms net=20/psk apch=149 hidden=yes\n'
            'WIFI 00:30:44:AA:00:03 frames=B ch=6 rssi=-60 secs=9 ago=500ms first=9000ms ssid="Bus" net=40/open apch=6\n'
            'WIFI 00:30:44:AA:00:04 frames=D ch=6 rssi=-60 secs=9 ago=500ms first=9000ms\n',
        "120000_drive501_seen.log":
            "#SEEN drive=501 uptime=2000s time=2026-12-02T12:00:00Z\n"
            'WIFI 00:30:44:BB:00:01 frames=B ch=6 rssi=-70 secs=9 start=600s dur=20s best_at=605s ssid="Truck" net=40/open apch=6\n',
    }
    os.makedirs(os.path.join(_d, "2026-12-01"))
    for _n, _t in _files.items():
        with open(os.path.join(_d, "2026-12-01", _n), "w") as _f:
            _f.write(_t)
    _v = Vendors(_d, log=lambda *a: None)
    _v.mac["003044"] = "Cradlepoint"
    _s = Store(_d, _v, log=lambda *a: None)
    _s.ingest_all()
    _r = {c["value"]: c for c in _s.finder()["candidates"] if c["type"] == "Router settings"}
    assert set(_r) == {"Cradlepoint: 5 GHz 20/psk, hidden", "Cradlepoint: 2.4 GHz 40/open"}, _r
    _ax = _r["Cradlepoint: 5 GHz 20/psk, hidden"]     # its extra network (local address bit set) too
    assert (_ax["devices"], _ax["random_addresses"], _ax["base_hits"]) == (1, 1, 0), _ax
    assert _r["Cradlepoint: 2.4 GHz 40/open"]["base_hits"] >= 1, _r        # the truck in the full record
    # drives from before net= was logged, with the same routers and police presses of
    # their own: they say nothing about the settings, so its numbers do not move
    _was = {k: (c["lift"], c["score"], c["base_of"], c["nothing_of"]) for k, c in _r.items()}
    for _dr in range(510, 516):
        for _n, _t in ((f"120000_drive{_dr}_marks.log",
                        f"#MARK drive={_dr} mark=1 saw=POLICE type=NO_ALERT uptime=900s heard=1 obs_dropped=0 time=2026-11-{_dr - 500}T12:15:00Z lat=40.6 lon=-75.4 mph=5 alerting=NONE\n"
                        "WIFI 00:30:44:CC:00:01 frames=B ch=149 rssi=-60 secs=9 ago=500ms first=9000ms apch=149 hidden=yes\n"
                        f"#MARK drive={_dr} mark=2 saw=NOTHING type=NO_ALERT uptime=3000s heard=0 obs_dropped=0 time=2026-11-{_dr - 500}T12:50:00Z lat=40.7 lon=-75.4 mph=5 alerting=NONE\n"),
                       (f"120000_drive{_dr}_seen.log",
                        f"#SEEN drive={_dr} uptime=4000s time=2026-11-{_dr - 500}T13:00:00Z\n"
                        'WIFI 00:30:44:BB:00:02 frames=B ch=6 rssi=-70 secs=9 start=1500s dur=900s best_at=1505s ssid="Truck" apch=6\n')):
            with open(os.path.join(_d, "2026-12-01", _n), "w") as _f:
                _f.write(_t)
    _s.ingest_all()
    _all = _s.finder()["candidates"]
    assert {c["value"]: (c["lift"], c["score"], c["base_of"], c["nothing_of"])
            for c in _all if c["type"] == "Router settings"} == _was
    assert any(c["type"] == "Vendor" and c["base_of"] > 100 for c in _all)
    print("router settings: counted with their maker, in marks and the full record, among drives that logged them")

print("review fixes: deletes reach the running copies; unpacking stops at its limit")

# The full record in the analyses, and several cars / a missing 5 GHz board.
def _logs(files):
    """A Store over these files ({relative path: text}), its index next to them."""
    d = tempfile.mkdtemp(dir=_tmp)
    for p, t in files.items():
        os.makedirs(os.path.dirname(os.path.join(d, p)), exist_ok=True)
        with open(os.path.join(d, p), "w") as f:
            f.write(t)
    os.environ["AIRWATCH_DB"] = os.path.join(d, "x.db")
    st = Store(d, Vendors(d, log=lambda *a: None), log=lambda *a: None)
    st.ingest_all()
    return st

with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as _tmp:
    # Capture health: "it did on the drives before" is about the same car's drives,
    # and 30 newer drives of one car do not push the other off the page.
    _hl = "saw=NOTHING type=NO_ALERT uptime=500s heard=1 ble=on"
    _f = {f"2026-12-01/10{n}_drive{n}_marks.log": f"#MARK drive={n} mark=1 {_hl} bt_sent=100 c5_sent=50\n" for n in (270, 271, 272)}
    _f["2026-12-01/10273_drive273_marks.log"] = f"#MARK drive=273 mark=1 {_hl} c5_sent=50\n"
    _f.update({f"2026-12-02/10{n}_drive{n}_marks.log": f"#MARK drive={n} mark=1 {_hl}\n" for n in range(1000001, 1000036)})
    _dr = _logs(_f).drops()
    assert [e["drive"] for e in _dr] == list(range(1000035, 1000005, -1)) + [273, 272, 271, 270]
    assert [e["drive"] for e in _dr if e["incomplete"]] == [273], [e for e in _dr if e["incomplete"]]

    # Automatic quiet and LE sites: a pass without a working 5 GHz board (another car,
    # an older drive, the board down) says nothing about a 5 GHz router; one with it does.
    def _five(passes, ch=149, label="Cradlepoint GW", why="[PRF_LO|]"):
        f = {}
        for n in range(1, 5):
            f[f"2026-12-0{n}/10_drive{n}_alerts.log"] = (
                f"A drive={n} up=990 time=2026-12-0{n}T17:00:00Z tier=LOW src=WIFI mac=00:30:44:00:01:01 best=-60 ch={ch} "
                f'dur=20 seen=5 label="{label}" ssid="Net" at=37.50000,-77.40000 mph=30 why={why}\n')
        for n, extra in enumerate(passes, 20):
            f[f"2026-12-10/10_drive{n}_samples.log"] = (f"#SAMPLE drive={n} n=1 type=NO_ALERT uptime=2000s heard=0 "
                                                        f"time=2026-12-10T17:00:00Z lat=37.50000 lon=-77.40000 {extra}\n")
        return [(e["passed"], e["ratio"]) for e in _logs(f).auto_quiet()]
    assert _five([""] * 6) == [(4, 1.0)], _five([""] * 6)                             # no 5 GHz board
    assert _five(["c5_sent=900 c5_down_s=900"] * 6) == [(4, 1.0)]                      # down half the drive
    assert _five(["c5_sent=900 c5_down_s=20"]) == [(5, 0.8)]                           # there, and it was not heard
    assert _five(["c5_sent=900 c5_down_s=20"] * 2) == []
    assert _five([""] * 6, ch=6) == []                                                 # 2.4 GHz: every drive could

    # Police sightings: the full record of other drives. "house" was always at this
    # spot, "mover" in other places, "phone" comes with you; "cruiser" is police-type.
    _ln = lambda mac, nm, x="": f'WIFI {mac} frames=B ch=6 rssi=-60 secs=9 first=9000ms ago=100ms ssid="{nm}" {x}\n'
    _pm = lambda n, lat, body: (f"#MARK drive={n} mark=1 saw=POLICE type=NO_ALERT uptime=1000s heard=2 obs_dropped=0 "
                                f"time=2026-12-01T17:00:00Z lat={lat} lon=-77.40000 mph=30 alerting=NONE\n" + body)
    _st = lambda mac, nm, lat, start=990, dur=20: (f"WIFI {mac} frames=B ch=6 rssi=-60 secs=9 start={start}s dur={dur}s best_at={start}s "
                                           f'ssid="{nm}" at={lat},-77.40000 mph=30\n')
    _macs = {"new": "10:00:00:00:00:01", "house": "10:00:00:00:00:02", "mover": "10:00:00:00:00:03",
             "phone": "10:00:00:00:00:04", "cruiser": "10:00:00:00:00:05"}
    _f = {"2026-12-01/10_drive1_marks.log": _pm(1, "37.50000", "".join(
        _ln(m, k, "alerted=LOW" if k == "cruiser" else "") for k, m in _macs.items()))}
    for n in range(2, 6):
        _f[f"2026-12-03/10_drive{n}_seen.log"] = (
            f"#SEEN drive={n} n=1 uptime=2000s lines=4 total=4 lost=0\n" + _st(_macs["house"], "house", "37.50100")
            + _st(_macs["mover"], "mover", f"37.{5 + n}0000") + _st(_macs["phone"], "phone", "37.50000", 5, 900)
            + _st(_macs["cruiser"], "cruiser", "37.50000"))
    _s = _logs(_f)
    _c = {c["ssid"]: c for c in _s.police()["sightings"][0]["candidates"]}
    assert _c["new"]["score"] == _c["mover"]["score"] == _c["house"]["score"] + 4 == _c["phone"]["score"] + 4, _c
    assert _c["cruiser"]["score"] == _c["new"]["score"] + 3, _c                       # officers park in the same spots
    assert (_c["house"]["record_drives"], _c["house"]["same_spot_drives"], _c["house"]["other_places"]) == (4, 4, 0)
    assert _c["mover"]["other_places"] == 4 and _c["phone"]["with_you"] and _c["new"]["record_drives"] == 0
    assert [k for k in _c if _c[k]["lead"]] == ["mover"], _c
    # In range only as you left (a cruiser kept at a house near yours) is not "comes
    # with you", and a house passed 25 s before the press (670 m back) is not one that moves.
    _far = {"takehome": "10:00:00:00:00:06", "passed": "10:00:00:00:00:07", "gone": "10:00:00:00:00:08"}
    _g = {"2026-12-01/10_drive1_marks.log": (_pm(1, "37.50000", _ln(_far["takehome"], "takehome")
                                                 + _ln(_far["passed"], "passed").replace("ago=100ms", "ago=25000ms")
                                                 + _ln(_macs["new"], "new"))
                                             + _pm(9, "0", _ln(_far["gone"], "gone")).replace(" lat=0 lon=-77.40000", "")
                                             ).replace("mph=30", "mph=60")}
    for n in range(2, 7):
        _g[f"2026-12-03/10_drive{n}_seen.log"] = (
            f"#SEEN drive={n} n=1 uptime=2000s lines=4 total=4 lost=0\n" + _st(_far["passed"], "passed", "37.49400")
            + (_st(_far["takehome"], "takehome", "37.30000", 5, 60) if n < 5 else "")
            + _st(_far["takehome"], "takehome", f"37.{5 + n}0000", 1200) + _st(_far["gone"], "gone", f"37.{5 + n}0000"))
    _sg = {x["drive"]: {c["ssid"]: c for c in x["candidates"]} for x in _logs(_g).police()["sightings"]}
    _c = _sg[1]
    assert _c["takehome"]["score"] == _c["new"]["score"] and _c["takehome"]["lead"] and not _c["takehome"]["with_you"], _c
    assert _c["takehome"]["other_places"] == 6, _c                       # near home, and the five others
    assert (_c["passed"]["same_spot_drives"], _c["passed"]["other_places"], _c["passed"]["lead"]) == (5, 0, False), _c
    assert _sg[9]["gone"]["other_places"] == 4 and _sg[9]["gone"]["lead"], _sg[9]      # no GPS at the press
    # ... and what was at a press counts as moving by where the record had it
    assert [m["mac"] for m in _s.moves()] == [_macs["mover"]], _s.moves()

    # Signature finder: "nothing there" presses made at an alert, on drives with a
    # full record, still count against a signature.
    _f = {"2026-12-01/10_drive1_marks.log": _pm(1, "37.50000", _ln("00:30:44:00:00:01", "A", 'wps="Cradle/IBR" alerted=LOW'))}
    for n in range(1, 12):
        _f[f"2026-12-03/10_drive{n}_seen.log"] = f"#SEEN drive={n} n=1 uptime=3000s lines=9 total=9 lost=0\n" + "".join(
            f'WIFI 10:00:00:00:{n:02X}:{k:02X} frames=B ch=6 rssi=-80 secs=5 start={150 + k * 90}s dur=60s best_at=160s ssid="h{n}{k}"\n'
            for k in range(20))
        if n > 1:
            _f[f"2026-12-02/10_drive{n}_marks.log"] = _pm(n, "37.60000", _ln(
                f"00:30:44:00:01:{n:02X}", f"B{n}", 'wps="Cradle/IBR" alerted=LOW')).replace(
                "saw=POLICE type=NO_ALERT", "saw=NOTHING type=DURING_ALERT")
            _f[f"2026-12-02/10_drive{n}_alerts.log"] = (
                f"A drive={n} up=990 time=2026-12-02T17:00:00Z tier=LOW src=WIFI mac=00:30:44:00:01:{n:02X} best=-60 ch=6 "
                'dur=20 seen=5 label="Cradlepoint GW" at=37.60000,-77.40000 mph=30 why=[PRF_LO|]\n')
    _r = _logs(_f).finder()
    _c = next(c for c in _r["candidates"] if c["type"] == "WPS device")
    assert (_c["police_marks"], _c["base_hits"], _c["nothing_marks"], _c["nothing_of"]) == (1, 10, 10, 10), _c
    assert _c["score"] < 0.3 and _r["baseline_windows"] > 500, (_c, _r["baseline_windows"])
    del os.environ["AIRWATCH_DB"]
print("full record: police rankings, movers, finder; capture health per car; 5 GHz passes")
# The performance report: a miss says why; time to alert comes from the full record
# (after the first frame recorded, not after coming into range).
with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as d:
    os.environ["AIRWATCH_DB"] = os.path.join(d, "perf.db")
    day = os.path.join(d, "2026-12-20")
    os.makedirs(day)
    with open(os.path.join(day, "1_drive400_marks.log"), "w") as f:
        f.write('#MARK drive=400 mark=1 saw=POLICE type=NO_ALERT uptime=900s heard=1 obs_dropped=0 ble=on '
                'time=2026-12-20T17:30:00Z lat=40.5 lon=-75.5 mph=30\n'
                'WIFI 00:0B:A5:00:00:01 frames=B ch=6 rssi=-70 secs=3 ago=200ms first=3000ms\n'
                '#MARK drive=400 mark=3 saw=POLICE type=NO_ALERT uptime=1300s heard=1 obs_dropped=0 ble=on '
                'time=2026-12-20T17:36:40Z lat=40.55 lon=-75.55 mph=70\n'
                'ALERT 00:30:44:43:00:07 tier=LOW src=WIFI rssi=-75 ch=11 ago=12000ms seen=5 in_range_for=6s '
                'beeped=yes label="Sierra AirLink" best=-75 why=[PRF_LO|]\n'
                '#MARK drive=400 mark=2 saw=NOTHING type=DURING_ALERT uptime=1500s heard=1 obs_dropped=0 ble=on '
                'time=2026-12-20T17:40:00Z lat=40.6 lon=-75.6 mph=30 alerting=LOW lead="Cradlepoint GW"\n'
                'ALERT 00:30:44:43:00:09 tier=LOW src=WIFI rssi=-80 ch=149 ago=900ms seen=3 in_range_for=5s beeped=yes '
                'label="Cradlepoint GW" best=-80 why=[PRF_LO|]\n')
    with open(os.path.join(day, "1_drive400_alerts.log"), "w") as f:
        f.write('A drive=400 up=1490 time=2026-12-20T17:39:50Z tier=LOW src=WIFI mac=00:30:44:43:00:09 best=-80 ch=149 '
                'dur=10 seen=3 label="Cradlepoint GW" why=[PRF_LO|]\n')
    with open(os.path.join(day, "1_drive400_seen.log"), "w") as f:
        f.write("#SEEN drive=400 n=1 uptime=1600s lines=1 total=1 lost=0\n"
                "WIFI 00:30:44:43:00:09 frames=B ch=149 rssi=-80 secs=4 start=1486s dur=20s best_at=1495s\n")
    _s = Store(d, Vendors(d, log=lambda *a: None), log=lambda *a: None)
    _s.ingest_all()
    _pf = _s.performance()
    assert (_pf["police"], _pf["hit"], _pf["miss"], _pf["nothing"], _pf["false"]) == (2, 0, 2, 1, 1), _pf
    assert _pf["by_setup"][0]["setup"] == "no helper data", _pf["by_setup"]
    assert len(_pf["misses"]) == 2 and all(m["why"] in _pf["miss_why"] for m in _pf["misses"]), _pf["misses"]
    _jm = next(m for m in _pf["misses"] if m["mark"] == 3)                 # an alert ended 12 s before the press
    assert _jm["why"].startswith("just missed") and (_jm["ended_s"], _jm["ended_label"]) == (12, "Sierra AirLink"), _jm
    assert not next(m for m in _pf["misses"] if m["mark"] == 1)["why"].startswith("just missed")
    assert _pf["delay"]["by_band"] == {"5 GHz": {"alerts": 1, "median_s": 4, "p90_s": 4, "over_5s": 0}}, _pf["delay"]
    assert _pf["false_alarms"][0]["lead"] == "Cradlepoint GW"
    # the backtester: a proposed signature replayed against presses, samples and the full record
    _bt = _s.backtest("Address", "00:0B:A5", "prefix")                     # heard at the missed police press
    assert (_bt["police"]["matched"], _bt["police"]["new_catches"], _bt["police"]["already_detected"]) == (1, 1, 0), _bt
    assert _bt["nothing"]["matched"] == 0 and _bt["record"]["stays"] == 0, _bt
    _bt = _s.backtest("Address", "00-30-44", "prefix")                     # only in the full record here
    assert _bt["police"]["matched"] == 0 and (_bt["record"]["stays"], _bt["record"]["devices"]) == (1, 1), _bt
    assert _s.backtest("Address", "00:30", "prefix").get("error") and _s.backtest("Network name", "", "exact").get("error")
    assert _s.backtest("Vendor", "x", "sideways").get("error")
    del os.environ["AIRWATCH_DB"]
print("performance: hits, misses and why, false alarms, time to alert; equipment family and known-unit evidence")
# "Newest" across cars. A later car's drive numbers start at 1,000,001, so they say
# nothing about which car's drive was later; and a drive the board had no clock on
# has no time at all. Such a drive counts as when the one before it in its own car
# did (or the one after it; a car never given a time: when it was uploaded).
with tempfile.TemporaryDirectory() as d:
    os.environ["AIRWATCH_DB"] = os.path.join(d, "newest.db")
    import receiver as _rxn
    import importlib.util as _ilu3
    _day = os.path.join(d, "2026-12-10")
    os.makedirs(_day)
    from store import CAR_SPAN as _C2
    _mac = "00:0B:A5:00:00:55"
    def _tm(day, clock="12:00:00"):
        return "" if day is None else f" time=2026-{day}T{clock}Z"
    def _press(drive, mark, day, saw="POLICE", typ="NO_ALERT"):
        return (f"#MARK drive={drive} mark={mark} saw={saw} type={typ} uptime={mark * 600}s heard=0"
                f"{_tm(day)} lat=40.5 lon=-75.5 mph=30\n")
    def _jline(drive, day):
        return f'A drive={drive} up=100{_tm(day)} tier=LOW src=WIFI mac={_mac} best=-70 ch=6 dur=5 seen=2 label="X"\n'
    def _stays(drive, day, n):
        return (f"#SEEN drive={drive} n=1 uptime=900s lines={n} total={n} lost=0{_tm(day)}\n" + "".join(
            f"WIFI {_mac} frames=B ch=6 rssi=-70 secs=1 start={i}s dur=1s best_at={i}s\n" for i in range(n)))
    def _file(at, drive, kind, text):
        with open(os.path.join(_day, f"{at}_drive{drive}_{kind}.log"), "w") as f:
            f.write(text)
    # the second car: 40 misses and 40 false alarms, 120 stays and alerts, all in November
    _file("000001", _C2 + 1, "marks", "".join(_press(_C2 + 1, i, "11-01") for i in range(1, 41))
          + "".join(_press(_C2 + 2, i, "11-02", "NOTHING", "DURING_ALERT") for i in range(1, 41)))
    _file("000002", _C2 + 1, "seen", _stays(_C2 + 1, "11-01", 120))
    _file("000003", _C2 + 1, "alerts", _jline(_C2 + 1, "11-01") * 1
          + "".join(_jline(_C2 + 1, "11-01").replace("up=100", f"up={200 + i}") for i in range(119)))
    # the first car: drive 57 in December, then drive 58 with no GPS time at all
    _file("000004", 57, "marks", _press(57, 1, "12-09") + _press(57, 2, "12-09", "NOTHING", "DURING_ALERT"))
    _file("000005", 57, "seen", _stays(57, "12-09", 3))
    _file("000006", 57, "alerts", _jline(57, "12-09"))
    _file("000007", 58, "marks", _press(58, 1, None) + _press(58, 2, None, "NOTHING", "DURING_ALERT"))
    _file("000008", 58, "seen", _stays(58, None, 2))
    _file("000009", 58, "alerts", _jline(58, None))
    # a third car that never had the time: its upload (10 December) places it
    _file("000010", 2 * _C2 + 1, "marks", _press(2 * _C2 + 1, 1, None))
    with open(os.path.join(d, "cars.json"), "w") as f:
        json.dump({"cars": [{"key": "", "index": 0, "name": ""}, {"key": "two", "index": 1, "name": "Two"},
                            {"key": "three", "index": 2, "name": "Three"}]}, f)
    _was = _rxn.DATA, _rxn.STORE
    _s = Store(d, Vendors(d, log=lambda *a: None), log=lambda *a: None)
    _s.ingest_all()
    _rxn.DATA, _rxn.STORE = d, _s
    # How it did: each car's 40 newest, listed newest first
    _pf = _s.performance()
    for _k in ("misses", "false_alarms"):
        _got = [e["drive"] for e in _pf[_k]]
        assert 57 in _got and 58 in _got and _got.index(58) < _got.index(57) < _got.index(_got[-1]), (_k, _got[:5])
        assert sum(n // _C2 == 1 for n in _got) == 40, (_k, len(_got))
    # the full record: the newest stays of all cars, not the highest car's
    _got = [r["drive"] for r in _s.seen(mac=_mac, limit=10)]
    assert _got == [58] * 2 + [57] * 3 + [_C2 + 1] * 5, _got
    assert [r["start"] for r in _s.seen(drive=58)] == [1, 0]
    # ... the journal (the MCP server reads the first 100), the police view (its first 10)
    # and the backtester's examples (the page shows 8)
    _got = [a["drive"] for a in _s.journal()["alerts"][:3]]
    assert _got == [58, 57, _C2 + 1], _got
    _got = [s["drive"] for s in _s.police()["sightings"]]
    assert _got[:3] == [2 * _C2 + 1, 58, 57], _got[:5]
    # the drive list, here and in the MCP server, which keeps this order when it cuts it
    _rows = _rxn.drives_with_cars()
    assert [r["drive"] for r in _rows] == [2 * _C2 + 1, 58, 57, _C2 + 2, _C2 + 1], [r["drive"] for r in _rows]
    _spec = _ilu3.spec_from_file_location("aw_mcp_newest", os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "mcp", "airwatch_mcp.py"))
    _mn = _ilu3.module_from_spec(_spec)
    _spec.loader.exec_module(_mn)
    _mn.get = lambda path, raw=False, **q: _rows
    assert [r["drive"] for r in _mn.t_drives(3)] == [2 * _C2 + 1, 58, 57]
    _rxn.DATA, _rxn.STORE = _was
    del os.environ["AIRWATCH_DB"]
print("newest across cars: How it did, full record, journal, police view and drive list go by time, not drive number")
# ... a car never given a time: one upload carries every drive not yet sent and is
# named after the drive the board is on by then, so the earlier ones have no file
# name of their own and counted as newer than everything. And the lists the page
# cuts to the last few drives, or to the newest units, go by time too.
with tempfile.TemporaryDirectory() as d:
    os.environ["AIRWATCH_DB"] = os.path.join(d, "newest2.db")
    from store import CAR_SPAN as _C3
    def _file(day, at, drive, kind, text):
        os.makedirs(os.path.join(d, f"2026-{day}"), exist_ok=True)
        with open(os.path.join(d, f"2026-{day}", f"{at}_drive{drive}_{kind}.log"), "w") as f:
            f.write(text)
    def _al(drive, day, mac="00:0B:A5:00:00:55", lat=40.5):
        tm = "" if day is None else f" time=2026-{day}T12:00:00Z"
        return (f'A drive={drive} up=100{tm} tier=LOW src=WIFI mac={mac} best=-70 ch=6 dur=5 seen=2 label="X" '
                f"at={lat},-75.5 mph=30\n")
    # the second car: drives 1 and 2 arrive on 1 December in files named after drive 3 ...
    _file("12-01", "000001", _C3 + 3, "seen", "".join(
        f"#SEEN drive={_C3 + n} n=1 uptime=900s lines=1 total=1 lost=0\n"
        f"WIFI 00:0B:A5:00:00:55 frames=B ch=6 rssi=-70 secs=1 start=1s dur=1s best_at=1s\n" for n in (1, 2)))
    # ... and drive 4, after the last file name of the car, is still of that car
    _file("12-01", "000002", _C3 + 3, "alerts", _al(_C3 + 4, None))
    # the first car: 25 December
    _file("12-25", "120000", 57, "alerts", _al(57, "12-25"))
    with open(os.path.join(d, "cars.json"), "w") as f:
        json.dump({"cars": [{"key": "", "index": 0, "name": ""}, {"key": "two", "index": 1, "name": "Two"}]}, f)
    _s = Store(d, Vendors(d, log=lambda *a: None), log=lambda *a: None)
    _s.ingest_all()
    _w = _s.drive_when()
    assert all(_w(_C3 + n)[1] < _w(57)[0] for n in (1, 2, 3, 4)), [_w(_C3 + n) for n in (1, 2, 3, 4)]
    assert [r["drive"] for r in _s.seen(limit=2)] == [_C3 + 2, _C3 + 1]
    assert [a["drive"] for a in _s.journal()["alerts"]] == [57, _C3 + 4]
    # "Alerted on more than one drive" and the Moves tab list the latest drive last
    _file("12-26", "120000", 58, "alerts", _al(58, "12-26", lat=40.6))
    _s.ingest_all()
    assert [x["drive"] for x in _s.repeat()["alerting"][0]["drives"]] == [_C3 + 4, 57, 58]
    assert _s.moves(min_places=2)[0]["drives"] == [_C3 + 4, 57, 58]
    del os.environ["AIRWATCH_DB"]
# The Marks tab says "newest first" and shows the list as it comes: by time, so
# the second car's old marks don't sit above today's for their higher numbers. A
# mark with no GPS time stands just above its car's drive before it.
with tempfile.TemporaryDirectory() as d:
    os.environ["AIRWATCH_DB"] = os.path.join(d, "newest4.db")
    os.makedirs(os.path.join(d, "2026-12-24"))
    for _n, (_drive, _mark, _day) in enumerate(((_C3 + 1, 1, "10-01"), (50, 1, "12-24"), (50, 2, "12-24"), (51, 1, None))):
        tm = "" if _day is None else f" time=2026-{_day}T12:00:00Z"
        with open(os.path.join(d, "2026-12-24", f"00000{_n}_drive{_drive}_marks.log"), "w") as f:
            f.write(f"#MARK drive={_drive} mark={_mark} saw=POLICE type=NO_ALERT uptime=600s heard=0{tm}\n")
    _s = Store(d, Vendors(d, log=lambda *a: None), log=lambda *a: None)
    _s.ingest_all()
    assert [(m["drive"], m["mark"]) for m in _s.marks()] == [(51, 1), (50, 2), (50, 1), (_C3 + 1, 1)], \
        [(m["drive"], m["mark"]) for m in _s.marks()]
    del os.environ["AIRWATCH_DB"]
# Known units are cut to the newest: one last alerting on a drive with no GPS time
# is not thereby the oldest.
with tempfile.TemporaryDirectory() as d:
    os.environ["AIRWATCH_DB"] = os.path.join(d, "newest3.db")
    os.makedirs(os.path.join(d, "2026-12-10"))
    for _n, (_drive, _day, _mac) in enumerate(((57, "12-09", "00:0B:A5:00:00:56"), (58, None, "00:0B:A5:00:00:57"))):
        tm = "" if _day is None else f" time=2026-{_day}T12:00:00Z"
        with open(os.path.join(d, "2026-12-10", f"00000{_n}_drive{_drive}_marks.log"), "w") as f:
            f.write(f"#MARK drive={_drive} mark=1 saw=POLICE type=DURING_ALERT uptime=600s heard=1{tm} "
                    f'lat=40.5 lon=-75.5 mph=30 lead="Cradlepoint GW"\n'
                    f'ALERT {_mac} tier=LOW src=WIFI ch=6 rssi=-60 ago=500ms seen=9 in_range_for=40s beeped=yes '
                    f'label="Cradlepoint GW" best=-55 why=[PRF_LO|]\n')
        with open(os.path.join(d, "2026-12-10", f"00001{_n}_drive{_drive}_alerts.log"), "w") as f:
            f.write(f'A drive={_drive} up=100{tm} tier=LOW src=WIFI mac={_mac} best=-70 ch=6 dur=5 seen=2 label="Cradlepoint GW" '
                    f"at=40.6,-75.5 mph=30 from=40.5,-75.5 to=40.6,-75.5\n")
    _s = Store(d, Vendors(d, log=lambda *a: None), log=lambda *a: None)
    _s.ingest_all()
    assert [u["mac"][-2:] for u in _s.known_units()] == ["57", "56"], _s.known_units()
    assert [u["mac"][-2:] for u in _s.known_units(max_units=1)] == ["57"]
    del os.environ["AIRWATCH_DB"]

# A time cut off by full storage, or damaged, is no time. A #MARK header cut inside
# its time= kept "2026-12-25T15:3" as the mark's time: it sorted after the drive's
# whole times, and every page that asks when a drive was, and the board's quiet
# list, stopped on it. The line itself is kept as the board wrote it.
with tempfile.TemporaryDirectory() as d:
    os.environ["AIRWATCH_DB"] = os.path.join(d, "cuttime.db")
    day = os.path.join(d, "2026-12-25")
    os.makedirs(day)
    from store import _epoch
    _mac = "00:0B:A5:00:00:58"
    _cuts = ("2026-12-25T15:3", "2", "2026-19-25T15:00:00Z", "2026-12-25")   # cut late, cut early, a damaged digit, cut at the date
    def _hdr(mark, tm):
        return f"#MARK drive=5 mark={mark} saw=POLICE type=DURING_ALERT uptime={mark * 600}s heard=1 time={tm}"   # the position comes after the time
    _line = f'ALERT {_mac} tier=LOW src=WIFI ch=6 rssi=-60 ago=500ms seen=9 in_range_for=40s beeped=yes label="Cradlepoint GW" ssid="CPD-Car7" best=-55 why=[PRF_LO|]\n'
    with open(os.path.join(day, "120000_drive5_marks.log"), "w") as f:
        f.write(_hdr(1, "2026-12-25T15:01:00Z") + " lat=37.5 lon=-77.4\n" + _line)
    for _n, _t in enumerate(_cuts):
        with open(os.path.join(day, f"12000{_n + 1}_drive5_marks.log"), "w") as f:
            f.write(_hdr(_n + 2, _t))
    with open(os.path.join(day, "120006_drive5_alerts.log"), "w") as f:
        f.write("".join(f"A drive=5 up={100 + _n} time={_t} tier=LOW src=WIFI mac={_mac} best=-70 ch=6 dur=5 at=37.5,-77.4\n"
                        for _n, _t in enumerate(("2026-12-25T15:00:30Z",) + _cuts)))
    with open(os.path.join(day, "120007_drive5_seen.log"), "w") as f:
        f.write("#SEEN drive=5 uptime=100s time=2026-12-25\n"
                "WIFI 00:0B:A5:00:00:59 frames=B ch=6 rssi=-60 start=10 dur=20\n")
    _s = Store(d, Vendors(d, log=lambda *a: None), log=lambda *a: None)
    _s.ingest_all()
    assert not _s.unread, _s.unread
    _whole = ("2026-12-25T15:00:30Z", "2026-12-25T15:01:00Z")
    def _check():
        assert _s.drive_when()(5) == (_epoch(_whole[0]), _epoch(_whole[1])), _s.drive_when()(5)
        for _f in (_s.marks, _s.journal, _s.seen, _s.police, _s.repeat, _s.moves, _s.performance,
                   _s.known_units, _s.police_spots, _s.drives, _s.fixed):
            _f()
        _s.device(_mac)
        _s.track(5)
    _check()
    assert sorted(m["time"] or "" for m in _s.marks()) == ["", "", "", "", _whole[1]], [m["time"] for m in _s.marks()]
    assert sorted(a["time"] or "" for a in _s.journal()["alerts"]) == ["", "", "", "", _whole[0]]
    assert [r["time"] for r in _s.seen()] == [None]                     # not midnight of the cut date
    assert _s.police_spots(min_days=1)[0]["days"] == ["2026-12-25"], _s.police_spots(min_days=1)   # no day "2" or "2026-19-25"
    with _s.db() as _c:                             # the header is kept as it came
        assert _c.execute("SELECT COUNT(*) FROM marks WHERE header LIKE '%time=2026-12-25T15:3'").fetchone()[0] == 1
    # a value already in an index (or one of the right shape that is no date) stops nothing either
    for _t in _cuts:
        with _s.db() as _c:
            _c.execute("UPDATE marks SET time = ? WHERE drive=5 AND mark=2", (_t,))
        _s._gen += 1
        _span = _s.drive_when()(5)
        assert _span[0] == _epoch(_whole[0]), (_t, _span)
        assert _span[1] == _epoch(_whole[1]) or _t == _cuts[2], (_t, _span)    # no date, but the right shape
        _s.marks(), _s.repeat(), _s.known_units()
    del os.environ["AIRWATCH_DB"]
print("a cut or damaged time= is no time: the drive keeps its real span, and every page and the quiet list still work")

# The same for a count of seconds with digits run together: start=999999999999s
# is a year no date holds, and the Full record, a device, the journal, the drive
# map and the finder stopped on such a line for good.
with tempfile.TemporaryDirectory() as d:
    os.environ["AIRWATCH_DB"] = os.path.join(d, "bignum.db")
    day = os.path.join(d, "2026-12-25")
    os.makedirs(day)
    _mac, _big = "00:0B:A5:00:00:58", "9" * 12
    def _al(up=100, dur=5):
        return (f"A drive=5 up={up} time=2026-12-25T15:00:00Z tier=LOW src=WIFI mac={_mac} best=-70 ch=6 dur={dur} "
                "at=37.5,-77.4 why=[PRF_LO|]\n")
    def _sn(start=10, dur=20, up=100):
        return (f"#SEEN drive=5 uptime={up}s time=2026-12-25T15:00:00Z\n"
                f"WIFI {_mac} frames=B ch=6 rssi=-60 start={start} dur={dur} best_at={start}\n")
    for _n, (_k, _text) in enumerate((
            ("seen", _sn()), ("seen", _sn(start=_big)), ("seen", _sn(start=30, dur=_big)), ("seen", _sn(start=50, up=_big)),
            ("alerts", _al()), ("alerts", _al(up=200, dur=_big)), ("alerts", _al(up=_big)),
            ("marks", f"#MARK drive=5 mark=1 saw=POLICE type=DURING_ALERT uptime={_big}s heard=1 time=2026-12-25T15:01:00Z "
                      f"lat=37.5 lon=-77.4\nALERT {_mac} tier=LOW src=WIFI ch=6 rssi=-60 ago={'9' * 18}ms "
                      "seen=9 in_range_for=40s beeped=yes why=[PRF_LO|]\n"))):
        with open(os.path.join(day, f"12000{_n}_drive5_{_k}.log"), "w") as f:
            f.write(_text)
    _s = Store(d, Vendors(d, log=lambda *a: None), log=lambda *a: None)
    _s.ingest_all()
    assert not _s.unread, _s.unread
    for _f in (_s.marks, _s.journal, _s.seen, _s.police, _s.repeat, _s.moves, _s.performance,
               _s.known_units, _s.police_spots, _s.drives, _s.fixed, _s.finder):
        _f()
    _s.device(_mac)
    _s.track(5)
    for _m in _s.marks():
        _s.mark(_m["id"])
    # the line with an impossible start is left out; a bad length or power-on time costs only that
    assert sorted((r["start"], r["dur"], r["time"]) for r in _s.seen()) == [
        (10, 20, "2026-12-25T14:58:30Z"), (30, 0, "2026-12-25T14:58:50Z"), (50, 20, None)], _s.seen()
    assert len(_s.journal()["alerts"]) == 3         # the alerts themselves still count
    del os.environ["AIRWATCH_DB"]
print("an impossible count of seconds is no count: the full record, the journal, the map and the finder still work")

# Review fixes in the index: "How it did" knows every drive's capture health,
# not the Board tab's newest 30; a correction to mark N leaves background
# sample N of that drive alone; a Bluetooth random address is never a known
# unit, whatever its second digit; a damaged index is rebuilt, not fatal.
with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as d:
    os.environ["AIRWATCH_DB"] = os.path.join(d, "ix.db")
    day = os.path.join(d, "2026-12-21")
    os.makedirs(day)
    with open(os.path.join(day, "1_drive7_marks.log"), "w") as f:
        # a police press with nothing alerting while the 5 GHz board was gone for 400 s
        f.write('#SAMPLE drive=7 n=2 uptime=300s heard=1 obs_dropped=0 time=2026-12-21T12:00:00Z lat=40.1 lon=-75.1 mph=40\n'
                'WIFI 00:11:22:33:44:99 frames=B ch=6 rssi=-70 secs=3 ago=200ms first=3000ms\n'
                '#MARK drive=7 mark=2 saw=NOTHING type=NO_ALERT uptime=900s heard=1 obs_dropped=0 '
                'bt_setup=ok bt_heard=10 bt_sent=10 bt_lost=0 bt_cut=0 bt_down_s=0 bt_gone=0 bt_bad=0 '
                'c5_setup=ok c5_heard=10 c5_sent=10 c5_lost=0 c5_cut=0 c5_down_s=400 c5_gone=1 c5_bad=0 '
                'time=2026-12-21T12:09:00Z lat=40.5 lon=-75.5 mph=30 alerting=NONE\n'
                'WIFI 00:0B:A5:00:00:01 frames=B ch=6 rssi=-70 secs=3 ago=200ms first=3000ms\n'
                '#NOTE drive=7 mark=2 saw=POLICE text="it was a patrol car"\n')
    for _n in range(8, 43):                                        # 35 later drives, healthy
        with open(os.path.join(day, f"2_drive{_n}_marks.log"), "w") as f:
            f.write(f'#SAMPLE drive={_n} n=1 uptime=300s heard=0 obs_dropped=0 '
                    'bt_setup=ok bt_heard=10 bt_sent=10 bt_lost=0 bt_cut=0 bt_down_s=0 bt_gone=0 bt_bad=0 '
                    'c5_setup=ok c5_heard=10 c5_sent=10 c5_lost=0 c5_cut=0 c5_down_s=0 c5_gone=0 c5_bad=0 '
                    'time=2026-12-22T12:00:00Z lat=40.1 lon=-75.1 mph=40\n')
    _s = Store(d, Vendors(d, log=lambda *a: None), log=lambda *a: None)
    _s.ingest_all()
    assert len(_s.drops()) == 30 and 7 not in {e["drive"] for e in _s.drops()}       # the Board tab: the newest 30
    _pf = _s.performance()
    assert [(m["drive"], m["mark"]) for m in _pf["misses"]] == [(7, 2)], _pf["misses"]
    assert "incomplete" in _pf["misses"][0]["setup"] and "unknown" not in _pf["misses"][0]["setup"], _pf["misses"]
    assert _pf["misses"][0]["why"].startswith("capture incomplete"), _pf["misses"]
    # mark 2 was corrected to POLICE; sample 2 of the same drive is still a sample
    with _s.db() as _c:
        _ids = {(r["saw"], r["mark"]): r["id"] for r in _c.execute("SELECT id, mark, saw FROM marks WHERE drive=7")}
    _mk, _sm = _s.mark(_ids[("NOTHING", 2)]), _s.mark(_ids[("AUTO", 2)])
    assert (_mk["saw_effective"], _mk["kind"], len(_mk["notes"])) == ("POLICE", "miss", 1), _mk
    assert (_sm["saw_effective"], _sm["notes"]) == ("AUTO", []) and _sm["kind"] != "miss", (_sm["saw_effective"], _sm["kind"])
    assert [(h["m_mark"], h["m_saw"]) for h in _s.device("00:11:22:33:44:99")["heard_in"]] == [(2, "AUTO")]
    assert [(h["m_mark"], h["m_saw"]) for h in _s.device("00:0B:A5:00:00:01")["heard_in"]] == [(2, "POLICE")]
    # a damaged index: rebuilt from the uploads at the next start, and said
    with open(os.environ["AIRWATCH_DB"], "r+b") as f:
        f.write(b"not a database any more " * 8)
    for _x in ("-wal", "-shm"):
        if os.path.exists(os.environ["AIRWATCH_DB"] + _x):
            os.remove(os.environ["AIRWATCH_DB"] + _x)
    _said = []
    _s = Store(d, Vendors(d, log=lambda *a: None), log=_said.append)
    _s.ingest_all()
    assert any("damaged" in x for x in _said) and len(_s.marks()) == 1, _said
    # ... also when its first page still reads and the damage is further in: that passed
    # the look at the start, and the receiver stopped a moment later, at every start
    def _spoil(table):
        """One page overwritten, the first of that table (the write-ahead file folded in first)."""
        import sqlite3 as _sq
        _c = _sq.connect(os.environ["AIRWATCH_DB"])
        _c.execute("PRAGMA wal_checkpoint(TRUNCATE)")
        _ps = _c.execute("PRAGMA page_size").fetchone()[0]
        _pg = _c.execute("SELECT rootpage FROM sqlite_master WHERE name = ?", (table,)).fetchone()[0]
        _c.close()
        assert _pg > 1
        with open(os.environ["AIRWATCH_DB"], "r+b") as f:
            f.seek(_ps * (_pg - 1))
            f.write(b"\xff" * _ps)
    _spoil("alerts")
    _said = []
    _s = Store(d, Vendors(d, log=lambda *a: None), log=_said.append)
    _s.ingest_all()
    assert sum("damaged" in x for x in _said) == 1 and len(_s.marks()) == 1 and len(_s.drops()) == 30, _said
    # ... and when it is damaged while the receiver runs: the next upload is not acknowledged
    # and left out, the index is built again with that upload in it, and the analyses run
    _spoil("files")
    _said.clear()
    with open(os.path.join(day, "3_drive50_marks.log"), "w") as f:
        f.write('#MARK drive=50 mark=1 saw=NOTHING type=NO_ALERT uptime=900s heard=0 time=2026-12-22T13:00:00Z\n')
    _g = _s.generation
    assert _s.ingest(os.path.join(day, "3_drive50_marks.log")) in (0, 1)
    assert not _s.unread and _s.generation != _g and sum("damaged" in x for x in _said) == 1, (_s.unread, _said)
    assert {m["drive"] for m in _s.marks()} == {7, 50} and len(_s.drops()) == 30 and _s.summary()["marks"] == 2
    # once per run: a disk that damages the new one too is said, the upload is named, nothing loops,
    # and a start on it (the labels' repair reads a damaged page) no longer ends the receiver
    _spoil("files")
    _said.clear()
    with open(os.path.join(day, "4_drive51_marks.log"), "w") as f:
        f.write('#MARK drive=51 mark=1 saw=NOTHING type=NO_ALERT uptime=900s heard=0 time=2026-12-22T14:00:00Z\n')
    assert _s.ingest(os.path.join(day, "4_drive51_marks.log")) == 0 and len(_s.unread) == 1
    _spoil("alerts")
    _s.ingest_all()
    assert not any("rebuilding from" in x for x in _said) and any("still damaged" in x for x in _said), _said
    # a rule broken or a locked file is not damage: the index is kept
    import sqlite3 as _sq
    assert _s._is_damage(_sq.DatabaseError("database disk image is malformed"))
    assert not _s._is_damage(_sq.OperationalError("database is locked")) and not _s._is_damage(_sq.IntegrityError("x"))
    _s = Store(d, Vendors(d, log=lambda *a: None), log=_said.append)     # the next start mends it
    _s.ingest_all()
    assert {m["drive"] for m in _s.marks()} == {7, 50, 51} and not _s.unread
    _spoil("alerts")                          # found by the labels' repair with nothing new to read: rebuilt there
    _said.clear()
    _s.ingest_all()
    assert sum("rebuilding from" in x for x in _said) == 1 and any("rebuilt from 38 upload" in x for x in _said), _said
    assert {m["drive"] for m in _s.marks()} == {7, 50, 51} and not _s.unread and len(_s.journal()["alerts"]) == 0
    # the Journal being worked out when an upload meets the damage: it holds one connection and
    # asks fixed() for a second. Held back for the rebuild, it kept the first open, the rebuild
    # waited for that, and for 30 s nothing answered; then the file went from under it
    import threading as _th, time as _tm
    _s = Store(d, Vendors(d, log=lambda *a: None), log=_said.append)
    _s.ingest_all()
    _spoil("files")
    _said.clear()
    _in, _fixed, _got = _th.Event(), _s.fixed, {}
    def _held(*a, **k):                       # timing only: the second connection is asked for once the rebuild has begun
        _in.set()
        _t = _tm.monotonic()
        while not _s._rebuilding and _tm.monotonic() - _t < 5:
            _tm.sleep(0.01)
        return _fixed(*a, **k)
    def _read():
        try:
            _got["alerts"] = len(_s.journal()["alerts"])
        except Exception as e:
            _got["alerts"] = repr(e)
    _s.fixed = _held
    _r = _th.Thread(target=_read)
    _r.start()
    assert _in.wait(10)
    with open(os.path.join(day, "5_drive52_marks.log"), "w") as f:
        f.write('#MARK drive=52 mark=1 saw=NOTHING type=NO_ALERT uptime=900s heard=0 time=2026-12-22T15:00:00Z\n')
    _t0 = _tm.monotonic()
    assert _s.ingest(os.path.join(day, "5_drive52_marks.log")) in (0, 1)
    _r.join(20)
    _s.fixed = _fixed
    assert _tm.monotonic() - _t0 < 10 and not _r.is_alive() and _got == {"alerts": 0}, (_tm.monotonic() - _t0, _got)
    assert sum("rebuilding from" in x for x in _said) == 1 and not _s.unread, _said
    assert {m["drive"] for m in _s.marks()} == {7, 50, 51, 52} and _s._open == 0
    # ... and a reader that does not finish in time keeps its file: the index is left as it is,
    # said, the upload is named, and the next upload (the reader gone by then) rebuilds it
    _s = Store(d, Vendors(d, log=lambda *a: None), log=_said.append)
    _s.ingest_all()
    _s.REBUILD_WAIT_S = 0.3
    _spoil("files")
    _said.clear()
    _in, _go = _th.Event(), _th.Event()
    def _slow():
        with _s.db():
            _in.set()
            _go.wait(20)
    _r = _th.Thread(target=_slow)
    _r.start()
    assert _in.wait(10)
    _ino = os.stat(os.environ["AIRWATCH_DB"]).st_ino
    with open(os.path.join(day, "6_drive53_marks.log"), "w") as f:
        f.write('#MARK drive=53 mark=1 saw=NOTHING type=NO_ALERT uptime=900s heard=0 time=2026-12-22T16:00:00Z\n')
    assert _s.ingest(os.path.join(day, "6_drive53_marks.log")) == 0 and len(_s.unread) == 1
    assert os.stat(os.environ["AIRWATCH_DB"]).st_ino == _ino and not _s._rebuilding and not _s._rebuilt
    assert any("still being read" in x for x in _said) and not any("rebuilding from" in x for x in _said), _said
    _go.set()
    _r.join(10)
    with open(os.path.join(day, "7_drive54_marks.log"), "w") as f:
        f.write('#MARK drive=54 mark=1 saw=NOTHING type=NO_ALERT uptime=900s heard=0 time=2026-12-22T17:00:00Z\n')
    assert _s.ingest(os.path.join(day, "7_drive54_marks.log")) in (0, 1)
    assert sum("rebuilding from" in x for x in _said) == 1 and not _s.unread, (_said, _s.unread)
    assert {m["drive"] for m in _s.marks()} == {7, 50, 51, 52, 53, 54}
    # ... and the Journal waiting for an analysis ANOTHER request is working out: that request
    # has no connection yet, so it is held back for the rebuild; the Journal, waiting for its
    # answer with a connection of its own still open, held the rebuild up, and the three waited
    # on each other until the rebuild gave up and left the upload out. The Journal now asks
    # for the analyses only once its connection is closed
    _s = Store(d, Vendors(d, log=lambda *a: None), log=_said.append)
    _s.ingest_all()
    _s.REBUILD_WAIT_S = 3                     # 30 in the receiver: the stall, if it comes back, fails here in 3 s
    _spoil("files")
    _said.clear()
    _in, _other, _fixed, _got = _th.Event(), _th.Event(), _s.fixed, {}
    def _late(*a, **k):                       # timing only: the Journal asks once the other request is working it out
        _got["open"] = getattr(_s._mine, "n", 0)
        _in.set()
        _t = _tm.monotonic()
        while (not any(k2[0] == "fixed" for k2 in list(_s._inflight)) and not _other.is_set()
               and _tm.monotonic() - _t < 5):
            _tm.sleep(0.01)
        return _fixed(*a, **k)
    def _page():                              # the same page load's /api/fixed, arriving once the rebuild has begun
        _t = _tm.monotonic()
        while not _s._rebuilding and not _s._rebuilt and _tm.monotonic() - _t < 5:
            _tm.sleep(0.002)
        try:
            _got["fixed"] = len(_fixed())
        except Exception as e:
            _got["fixed"] = repr(e)
        _other.set()
    _s.fixed = _late
    _r, _r2 = _th.Thread(target=_read), _th.Thread(target=_page)
    _r.start()
    assert _in.wait(10)
    _r2.start()
    with open(os.path.join(day, "8_drive55_marks.log"), "w") as f:
        f.write('#MARK drive=55 mark=1 saw=NOTHING type=NO_ALERT uptime=900s heard=0 time=2026-12-22T18:00:00Z\n')
    _t0 = _tm.monotonic()
    assert _s.ingest(os.path.join(day, "8_drive55_marks.log")) in (0, 1)
    _took = _tm.monotonic() - _t0
    _r.join(20)
    _r2.join(20)
    _s.fixed = _fixed
    assert _took < 2 and not _r.is_alive() and not _r2.is_alive(), (_took, _got)
    assert _got == {"open": 0, "alerts": 0, "fixed": 0}, _got      # open: no connection held while it asks
    assert sum("rebuilding from" in x for x in _said) == 1 and not _s.unread, (_said, _s.unread)
    assert {m["drive"] for m in _s.marks()} == {7, 50, 51, 52, 53, 54, 55} and _s._open == 0
    del os.environ["AIRWATCH_DB"]
# _where: the mark's own device line says addr=, or only the full record does (the
# press came after the device line was gone, or it was lost), or nothing does
for _mac, _addr, _where, _units in (("58:11:22:33:44:55", "random", "mark", 0),   # second digit 8: looked like a fixed address
                                    ("5A:11:22:33:44:55", "random", "mark", 0),
                                    ("58:11:22:33:44:55", "public", "mark", 1),
                                    ("58:11:22:33:44:55", "random", "seen", 0),
                                    ("5A:11:22:33:44:55", "public", "seen", 1),
                                    ("00:25:DF:11:22:33", "public", "seen", 1),
                                    ("00:25:DF:11:22:33", None, None, 1),         # a maker's address, no addr= anywhere: still a unit
                                    ("5A:11:22:33:44:55", None, None, 0)):
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as d:
        os.environ["AIRWATCH_DB"] = os.path.join(d, "ku.db")
        day = os.path.join(d, "2026-12-21")
        os.makedirs(day)
        with open(os.path.join(day, "1_drive7_marks.log"), "w") as f:
            f.write('#MARK drive=7 mark=1 saw=POLICE type=DURING_ALERT uptime=600s heard=1 obs_dropped=0 '
                    'time=2026-12-21T12:00:00Z lat=40.50000 lon=-75.50000 mph=30 alerting=LOW lead="Motorola Sol BLE"\n'
                    + (f'BLE  {_mac} addr={_addr} rssi=-60 secs=30 ago=100ms first=30000ms cid=0008\n' if _where == "mark" else "") +
                    f'ALERT {_mac} tier=LOW src=BLE rssi=-60 ago=500ms seen=9 in_range_for=40s beeped=yes '
                    'label="Motorola Sol BLE" best=-60 why=[CID_LO|]\n')
        with open(os.path.join(day, "1_drive7_alerts.log"), "w") as f:
            f.write(f'A drive=7 up=600 time=2026-12-21T12:00:00Z tier=LOW src=BLE mac={_mac} best=-60 dur=120 seen=9 '
                    'label="Motorola Sol BLE" at=40.50000,-75.50000 from=40.50000,-75.50000 to=40.52000,-75.50000 '
                    'mph=30 why=[CID_LO|]\n')
        if _where == "seen":
            with open(os.path.join(day, "1_drive7_seen.log"), "w") as f:
                f.write('#SEEN drive=7 n=1 uptime=700s time=2026-12-21T12:01:00Z lat=40.50000 lon=-75.50000\n'
                        f'BLE  {_mac} addr={_addr} best=-60 start=560 dur=120 best_at=590\n')
        _s = Store(d, Vendors(d, log=lambda *a: None), log=lambda *a: None)
        _s.ingest_all()
        if _where == "seen":
            with _s.db() as _c:
                assert _c.execute("SELECT COUNT(*) FROM seen WHERE mac=? AND addr=?", (_mac, _addr)).fetchone()[0] == 1
        assert [u["mac"] for u in _s.known_units()] == [_mac] * _units, (_mac, _addr, _where, _s.known_units())
        del os.environ["AIRWATCH_DB"]
print("index fixes: capture health of every drive, samples keep their own answer, changing Bluetooth addresses, a damaged index at the start or while running")

# Data that must not be lost. A damaged line (a number far too long, a header cut
# off when the board's storage filled) costs that line, never the file or the
# server's start; a file that still cannot be read is named in the summary; a
# correction made twice on the board keeps the last answer; and what a board
# wrote before its drive number changed on arrival is filed under the new one.
with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as d:
    os.environ["AIRWATCH_DB"] = os.path.join(d, "loss.db")
    day = os.path.join(d, "2026-12-24")
    os.makedirs(day)
    with open(os.path.join(day, "100000_drive9_marks.log"), "w") as f:
        f.write('#MARK drive=9 mark=99999999999999999999999 saw=POLICE type=NO_ALERT uptime=10s heard=0\n'
                'WIFI 00:0B:A5:00:00:09 frames=B ch=6 rssi=-70 secs=3 ago=200ms first=3000ms\n'
                '#MARK drive=9 mark=1 saw=POLICE type=DURING_ALERT uptime=100s heard=99999999999999999999999 '
                'time=2026-12-24T12:00:00Z lat=40.5 lon=-75.5 mph=30\n'
                'WIFI 00:0B:A5:00:00:01 frames=B ch=6 rssi=-70 secs=3 ago=200ms first=3000ms\n'
                '#NOTE drive=9 mark=1 saw=POLICE\n#NOTE drive=9 mark=1 saw=NOTHING\n#NOTE drive=9 mark=1 saw=POLICE\n'
                '#NOTE mark=1 saw=NOTHING\n'
                '#MARK dri')
    with open(os.path.join(day, "100001_drive9_alerts.log"), "w") as f:
        f.write('A drive=9 up=99999999999999999999999 time=2026-12-24T12:00:00Z tier=LOW src=WIFI mac=00:30:44:43:00:09 '
                'best=-80 ch=6 dur=10 seen=3 label="Cradlepoint GW" why=[PRF_LO|]\n'
                'A up=5 tier=LOW src=WIFI mac=00:30:44:43:00:0A best=-80\nA drive=9 up=6 tier=LOW src=WIFI best=-80\n')
    with open(os.path.join(day, "100002_drive9_seen.log"), "w") as f:
        f.write("#SEEN n=1 uptime=1600s lines=1 total=1 lost=0\n"
                "WIFI 00:30:44:43:00:09 frames=B ch=6 rssi=-80 secs=4 start=1486s dur=20s best_at=1495s\n")
    _said = []
    _s = Store(d, Vendors(d, log=lambda *a: None), log=_said.append)
    _s.ingest_all()
    _ms = _s.marks()
    assert [(m["drive"], m["mark"], m["uptime"], m["saw_effective"]) for m in _ms] == [(9, 1, 100, "POLICE")], _ms
    assert len(_s.journal()["alerts"]) == 1 and not _s.summary()["unread"]
    for _f in ("drops", "performance", "police", "finder", "scorecard", "known_units", "auto_quiet", "le_sites", "drives"):
        getattr(_s, _f)()                                   # none of them trips over what was left out
    _s.mark(_ms[0]["id"])
    # the same file again (the board never got the answer and sent it twice): still the last answer
    shutil.copy(os.path.join(day, "100000_drive9_marks.log"), os.path.join(day, "100005_drive9_marks.log"))
    _s.ingest_all()
    assert [m["saw_effective"] for m in _s.marks()] == ["POLICE"]
    # a file that cannot be read at all: logged once, named in the summary, and the rest still goes in
    _real = _s._ingest
    _s._ingest = lambda p: (_ for _ in ()).throw(OverflowError("too large")) if "drive10" in p else _real(p)
    with open(os.path.join(day, "100010_drive10_marks.log"), "w") as f:
        f.write('#MARK drive=10 mark=1 saw=POLICE type=NO_ALERT uptime=10s heard=0\n')
    with open(os.path.join(day, "100011_drive11_marks.log"), "w") as f:
        f.write('#MARK drive=11 mark=1 saw=POLICE type=NO_ALERT uptime=10s heard=0\n')
    _s.ingest_all()
    _s.ingest_all()
    assert _s.summary()["unread"] == ["100010_drive10_marks.log"] and sum("could not read" in x for x in _said) == 1, _said
    assert {m["drive"] for m in _s.marks()} == {9, 11}
    _s._ingest = _real
    _s.ingest_all()                                         # readable now (a fixed server): in, and no longer listed
    assert not _s.summary()["unread"] and {m["drive"] for m in _s.marks()} == {9, 10, 11}
    del os.environ["AIRWATCH_DB"]
assert logparse._int("9223372036854775807") == 2 ** 63 - 1 and logparse._int("9223372036854775808") is None
# A line cut inside its position: half a position is none. Stored as a latitude without a
# longitude, one such row stopped the journal, the map, the fixed routers and the quiet list
# for good. Every record of the samples above, cut at every byte: no half is ever read ...
assert logparse._latlon("40.64222,") == logparse._latlon("40.64222,-") == logparse._latlon(",-75.4") == (None, None)
assert logparse._latlon("nan,-75.4") == logparse._latlon("40.1,inf") == logparse._latlon("91,-75.4") == (None, None)
assert logparse._latlon("40.1,-181") == (None, None) and logparse._latlon("40.64222,-7") == (40.64222, -7.0)
assert logparse._float("nan") is None and logparse._float("-inf") is None and logparse._float("21") == 21.0
_SEEN = ('#SEEN drive=7 n=1 uptime=845s lines=1 total=1 lost=0 time=2026-11-25T18:29:18Z lat=40.6 lon=-75.4\n'
         'WIFI 10:74:6F:00:00:01 frames=BP ch=6 rssi=-60 secs=4 start=100s dur=20s best_at=110s ssid="x y" '
         'at=40.1,-75.2 mph=20 from=40.1,-75.3\n')
_whole = lambda a, b: (a is None) == (b is None) and (a is None or (abs(a) <= 90 and abs(b) <= 180))
_halves = {"marks": [], "samples": [], "alerts": [], "seen": []}      # the cuts that leave half a position in the text
for _kind, _text in (("marks", MARKS), ("samples", SAMPLES), ("alerts", ALERTS), ("seen", _SEEN)):
    _ls = _text.splitlines(keepends=True)
    for _li, _line in enumerate(_ls):
        for _cut in range(1, len(_line)):
            _t = "".join(_ls[:_li]) + _line[:_cut] + "\n" + "".join(_ls[_li + 1:])
            if _kind in ("marks", "samples"):
                _got = logparse.parse_marks(_t)[0]
                _pairs = [(m["lat"], m["lon"]) for m in _got] + [p for m in _got for l in m["lines"]
                                                                 for p in ((l["at_lat"], l["at_lon"]), l["from"], l["to"])]
            elif _kind == "alerts":
                _pairs = [p for a in logparse.parse_alerts(_t) for p in ((a["lat"], a["lon"]), a["from"], a["to"])]
            else:
                _pairs = [p for r in logparse.parse_seen(_t) for p in ((r["lat"], r["lon"]), (r["from_lat"], r["from_lon"]))]
            assert all(_whole(*p) for p in _pairs), (_kind, _line[:_cut])
            if re.search(r"(lat=[-\d.]+( lon=-?)?|(at|from|to)=[-\d.]+,-?)$", _line[:_cut]):
                _halves[_kind].append(_t)
assert all(len(v) >= 4 for v in _halves.values()), {k: len(v) for k, v in _halves.items()}
# ... and with all of those in the index (each under a drive of its own), every analysis runs
with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as d:
    os.environ["AIRWATCH_DB"] = os.path.join(d, "half.db")
    day = os.path.join(d, "2026-12-24")
    os.makedirs(day)
    _n = 0
    for _kind, _text in (("marks", MARKS), ("samples", SAMPLES), ("alerts", ALERTS), ("seen", _SEEN)):
        for _t in [_text] + _halves[_kind]:
            _n += 1
            with open(os.path.join(day, f"{_n:06d}_drive7_{_kind}.log"), "w") as f:
                f.write(re.sub(r"drive=\d+", f"drive={100 + _n}", _t) if _t is not _text else _t)
    _s = Store(d, Vendors(d, log=lambda *a: None), log=lambda *a: None)
    _s.ingest_all()
    assert not _s.unread and len(_s.drives()) > 20, (_s.unread, len(_s.drives()))
    with _s.db() as _c:
        for _tab, _a, _b in (("marks", "lat", "lon"), ("alerts", "lat", "lon"), ("alerts", "from_lat", "from_lon"),
                             ("alerts", "to_lat", "to_lon"), ("lines", "at_lat", "at_lon"), ("lines", "from_lat", "from_lon"),
                             ("lines", "to_lat", "to_lon"), ("seen", "lat", "lon"), ("seen", "from_lat", "from_lon")):
            assert not _c.execute(f"SELECT COUNT(*) FROM {_tab} WHERE ({_a} IS NULL) != ({_b} IS NULL)").fetchone()[0], _tab
        assert _c.execute("SELECT COUNT(*) FROM marks WHERE lat IS NULL").fetchone()[0] >= 4
    for _f in ("summary", "marks", "journal", "repeat", "fixed", "police", "map", "drives", "finder", "drops", "scorecard",
               "performance", "moves", "channels", "fleet_names", "auto_quiet", "le_sites", "known_units", "police_spots"):
        getattr(_s, _f)()
    for _m in _s.marks():
        _s.mark(_m["id"])
    _s.device("00:30:44:12:34:56"), _s.track(101), _s.seen(drive=_n + 100), _s.export([101, 102])
    del os.environ["AIRWATCH_DB"]
import receiver as _rc
_old = (b'#MARK drive=1 mark=2 saw=POLICE\nWIFI 00:0B:A5:00:00:01 ssid="drive=1"\n#NOTE drive=1 mark=2 saw=NOTHING\n'
        b'A drive=1 up=5 mac=00:0B:A5:00:00:01\n#SEEN drive=1 n=1\n#MARK drive=17 mark=1\ndrive=1 home\n')
_new = _rc.remap_drives(_old, 0, 1, 241)
assert _new.count(b"drive=241") == 5 and b'ssid="drive=1"' in _new and b"#MARK drive=17 " in _new, _new
assert _rc.remap_drives(_old, 0) == _old == _rc.remap_drives(_old, 0, 1, 0)
_new = _rc.remap_drives(_old, 2, 1, 241)                    # a second car: renumbered, then into its own range
assert _new.count(b"drive=%d" % (2 * _rc.CAR_SPAN + 241)) == 5 and b"#MARK drive=%d " % (2 * _rc.CAR_SPAN + 17) in _new
print("data loss: damaged lines cost one line, half a position is none, unread files are named, the last correction counts, renumbered drives")
