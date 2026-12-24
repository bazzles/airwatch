"""Vendor names for MAC addresses (IEEE registry), Bluetooth company IDs and
Bluetooth members' 16-bit service IDs (the Bluetooth SIG's lists).

The lists are downloaded into <data>/vendors/ and refreshed every 30 days.
Everything keeps working without them (names just show as unknown).
"""
import csv
import os
import re
import threading
import time
import urllib.request

SOURCES = {
    "oui.csv": "https://standards-oui.ieee.org/oui/oui.csv",          # MA-L, 24 bit
    "mam.csv": "https://standards-oui.ieee.org/oui28/mam.csv",        # MA-M, 28 bit
    "oui36.csv": "https://standards-oui.ieee.org/oui36/oui36.csv",    # MA-S, 36 bit
    "company_identifiers.yaml": "https://bitbucket.org/bluetooth-SIG/public/raw/main/"
                                "assigned_numbers/company_identifiers/company_identifiers.yaml",
    "member_uuids.yaml": "https://bitbucket.org/bluetooth-SIG/public/raw/main/"
                         "assigned_numbers/uuids/member_uuids.yaml",
}
MAX_AGE = 30 * 86400
# What a real download must contain (and its smallest believable size): a
# maintenance or bot-check page served with "200 OK" must never replace a
# working list.
EXPECT = {
    "oui.csv": (b"MA-L,", 1_000_000),
    "mam.csv": (b"MA-M,", 100_000),
    "oui36.csv": (b"MA-S,", 100_000),
    "company_identifiers.yaml": (b"value: 0x004C", 50_000),
    "member_uuids.yaml": (b"uuid: 0xFE", 20_000),
}


class Vendors:
    def __init__(self, data_dir, log=print):
        self.dir = os.path.join(data_dir, "vendors")
        self.log = log
        self.mac = {}     # hex prefix (6, 7 or 9 chars) -> organisation
        self.cid = {}     # 0x004C -> name
        self.svc = {}     # 0xFDF7 -> the member it is assigned to
        self.lock = threading.Lock()

    def refresh(self, force=False):
        os.makedirs(self.dir, exist_ok=True)
        for name, url in SOURCES.items():
            path = os.path.join(self.dir, name)
            fresh = os.path.exists(path) and time.time() - os.path.getmtime(path) < MAX_AGE
            if fresh and not force:
                continue
            try:
                req = urllib.request.Request(url, headers={"User-Agent": "airwatch-receiver"})
                with urllib.request.urlopen(req, timeout=60) as r:
                    data = r.read()
                marker, least = EXPECT[name]
                if len(data) < least or marker not in data:
                    raise ValueError(f"not the list ({len(data):,} bytes, no {marker.decode()!r}) - kept the old copy")
                with open(path + ".tmp", "wb") as f:
                    f.write(data)
                os.replace(path + ".tmp", path)
                self.log(f"vendors: downloaded {name} ({len(data):,} bytes)")
            except Exception as e:  # keep the old copy, if any
                self.log(f"vendors: could not download {name}: {e}")
        self.load()

    @staticmethod
    def _yaml_names(path, key):
        """{number: name} from one of the Bluetooth SIG's lists ("- <key>: 0x.. / name: .."),
        the name in any YAML form: 'single quoted' (with '' for '), "double", or plain."""
        out = {}
        if os.path.exists(path):
            with open(path, encoding="utf-8", errors="replace") as f:
                text = f.read()
            for m in re.finditer(key + r":\s*0x([0-9A-Fa-f]+)\s*\n\s*name:\s*"
                                 r"(?:'((?:[^']|'')*)'|\"([^\"]*)\"|(.+?))\s*$", text, re.M):
                name = m.group(2).replace("''", "'") if m.group(2) is not None else (m.group(3) if m.group(3) is not None else m.group(4))
                out[int(m.group(1), 16)] = name
        return out

    def load(self):
        mac, cid = {}, {}
        for name, width in (("oui.csv", 6), ("mam.csv", 7), ("oui36.csv", 9)):
            path = os.path.join(self.dir, name)
            if not os.path.exists(path):
                continue
            with open(path, encoding="utf-8", errors="replace", newline="") as f:
                for row in csv.reader(f):
                    if len(row) > 2 and row[0] in ("MA-L", "MA-M", "MA-S"):
                        mac[row[1].upper()[:width]] = row[2].strip()
        cid = self._yaml_names(os.path.join(self.dir, "company_identifiers.yaml"), "value")
        svc = self._yaml_names(os.path.join(self.dir, "member_uuids.yaml"), "uuid")
        with self.lock:
            self.mac, self.cid, self.svc = mac, cid, svc
            self.version = getattr(self, "version", 0) + 1   # the store's cached results name vendors
        self.log(f"vendors: {len(mac):,} address blocks, {len(cid):,} Bluetooth company IDs, "
                 f"{len(svc):,} Bluetooth member service IDs")

    def refresh_forever(self, every_s=86400):
        """Check once a day; each list is re-downloaded when it is 30 days old."""
        while True:
            self.refresh()
            time.sleep(every_s)

    def for_mac(self, mac):
        """Registered organisation, '(random)' for a randomised address, or ''."""
        h = (mac or "").replace(":", "").replace("-", "").upper()
        if len(h) < 6:
            return ""
        if h[1] in "2367ABEF":            # locally administered (randomised) address
            return "(random)"
        with self.lock:
            for n in (9, 7, 6):
                v = self.mac.get(h[:n])
                if v:
                    return v
        return ""

    def for_cid(self, cid):
        try:
            n = int(str(cid), 16)
        except (TypeError, ValueError):
            return ""
        with self.lock:
            return self.cid.get(n, "")

    def for_svc(self, uuid):
        """The member a 16-bit service ID is assigned to ("FDF7" -> "HP Inc."), or ''."""
        try:
            n = int(str(uuid), 16)
        except (TypeError, ValueError):
            return ""
        with self.lock:
            return self.svc.get(n, "")
