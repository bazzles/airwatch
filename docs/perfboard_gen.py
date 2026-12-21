"""Perfboard layout and build pictures for the three-XIAO AirWatch build.

Grid: the whole 7 x 9 cm board as measured (90.1 x 70.1 x 1.35 mm): 31 columns x 26 rows,
2.54 mm pitch. Holes are (col, row), 1-based, numbered as you count them on the board: seen
from the top (parts side), long side left to right, row 1 at the back edge. Columns 1 and 31
and rows 1 and 26 stay empty (the layout was first drawn on a 30 x 24 board and moved one hole in:
that centres the middle XIAO and keeps the case's measurements). The XIAOs' first pins are
on row 2, so their USB-C ports reach the back edge (the case's lid).

Run:  python3 docs/perfboard_gen.py docs
Makes docs/perfboard.svg (overview), docs/steps/step-1.svg .. step-7.svg (build steps), and
rewrites the wire table in docs/perfboard.md between its <!-- wires --> markers.

Every wire is routed here along the grid (straight runs and right-angle bends, never over a
solder joint, never along a rail), so the pictures show the exact path and the cut length."""
import heapq, math, os, random, re, sys

OUT = sys.argv[1] if len(sys.argv) > 1 else "."
COLS, ROWS = 31, 26
SPARE = {"cols": {1, COLS}, "rows": {1, ROWS}}   # left empty: nothing is placed or routed there
                                                  # (cols 1 and 31: the case's bottom screw bosses)
PITCH = 2.54

# ---------------- what goes where ----------------
LEFT_PINS  = ["D0", "D1", "D2", "D3", "D4", "D5", "D6"]
RIGHT_PINS = ["5V", "GND", "3V3", "D10", "D9", "D8", "D7"]
BOARDS = {  # key: (left col, right col, chip, role)
    "BT":   (4, 10,  "XIAO ESP32-S3, C3 or C6", "Bluetooth board"),
    "MAIN": (13, 19, "XIAO ESP32-S3", "Main board (yours)"),
    "C5":   (22, 28, "XIAO ESP32-C5", "5 GHz board"),
}
NAMES = {"BT": "Bluetooth", "MAIN": "Main", "C5": "5 GHz"}
PIN_ROW0 = 2

# GPS module: plugs into its own 5-pin female header, G1, like the XIAOs. It goes in upside
# down (its pins point down into G1, the RF shield faces up) and its board reaches back over
# rows 11-16, under the middle antenna, close to the GPS antenna pocket at the back of the roof. Set GPS_PINS to the order printed on YOUR module, read left to right while you
# hold it the way it plugs in (pins down, body toward the back). Wires follow the labels.
GPS_PINS = ["VCC", "GND", "TX", "RX", "PPS"]
GPS_ROW, GPS_COL0 = 17, 20
GPS_MODULE = (19.5, 24.5, 11.2, 17.5)   # module outline over the board: cols, rows (drawn only)

RAILS = {"5V": (10, 3, 29), "GND": (11, 3, 29)}     # row, from col, to col (underside, bare wire)
# Screw terminals (the kit's 5.08 mm "301" blocks: 5.08 mm per way, 7 deep, 10 tall): pins
# every second hole, wire entries facing the front edge (the screen side). LED, button and
# buzzer on row 24, as far forward as the parts in the case's front allow; the LED's and the
# button's touch, so they are slid together by their dovetails before soldering. The
# screen's on row 15: its jumper sockets take up the front rows in the middle, and the
# wires need room to bend between them and the terminal.
TERM_W, TERM_D = 5.08, 7.0     # mm per way (the pitch: side by side they touch), depth
CONNS = {   # key: (first col, row, pin labels, title, what, kind, hole step)
    "J3": (2,  24, ["DIN", "5V", "GND"], "LED", "WS2812B LED", "3-way screw terminal", 2),
    "J5": (8,  24, ["SW", "GND"], "Button", "mark button", "2-way screw terminal", 2),
    # same order as the 0.96" screen's pins (GND VCC SCL SDA): two 2-way blocks side by side
    "J2": (12, 15, ["GND", "3V3", "SCL", "SDA"], "Screen", "screen", "2 x 2-way screw terminals", 2),
    "J4": (23, 24, ["+", "-"], "Buzzer", "buzzer", "2-way screw terminal", 2),
    "G1": (GPS_COL0, GPS_ROW, GPS_PINS, "GPS", "ATGM336H GPS module", "5-pin female header", 1),
}

# C1: 470 uF electrolytic across the rails (the brownout capacitor). Its legs go through the
# two rail holes in its column and are soldered to the rails underneath; the body is bent
# over to lie flat on the top side along the rails, to the right (under the Bluetooth board,
# well below it). Stripe (-) on the GND-rail side.
CAP_COL = 6
CAPHOLES = {(CAP_COL, RAILS["5V"][0]): "+", (CAP_COL, RAILS["GND"][0]): "-"}

def pin(b, n):
    l, r, *_ = BOARDS[b]
    return (l, PIN_ROW0 + LEFT_PINS.index(n)) if n in LEFT_PINS else (r, PIN_ROW0 + RIGHT_PINS.index(n))
def cpin(c, lab):
    col, row, labs, *_, step = CONNS[c]
    return (col + step * labs.index(lab), row)
def rail(net, col): return (col, RAILS[net][0])

C = {"5V": "#d62728", "GND": "#1a1a1a", "3V3": "#ff7f0e", "c5": "#1f77b4", "bt": "#9467bd", "sig": "#2ca02c"}

# (n, end A, end B, colour key, group, note)
W = [
    (1,  pin("BT", "5V"),    "5V",  "5V",  "Power", ""),
    (2,  pin("BT", "GND"),   "GND", "GND", "Power", ""),
    (3,  pin("MAIN", "5V"),  "5V",  "5V",  "Power", ""),
    (4,  pin("MAIN", "GND"), "GND", "GND", "Power", ""),
    (5,  pin("C5", "5V"),    "5V",  "5V",  "Power", ""),
    (6,  pin("C5", "GND"),   "GND", "GND", "Power", ""),
    (7,  pin("MAIN", "D8"),  pin("C5", "D7"), "c5",  "Board links", "main talks to the 5 GHz board"),
    (8,  pin("C5", "D6"),    pin("MAIN", "D9"), "c5", "Board links", "the 5 GHz board talks to main"),
    (9,  pin("MAIN", "D0"),  pin("BT", "D7"), "bt",  "Board links", "main talks to the Bluetooth board"),
    (10, pin("BT", "D6"),    pin("MAIN", "D10"), "bt", "Board links", "the Bluetooth board talks to main"),
    (11, pin("MAIN", "D1"),  cpin("J5", "SW"),  "sig", "Parts", "button"),
    (12, pin("MAIN", "D2"),  cpin("J4", "+"),   "sig", "Parts", "buzzer"),
    (13, pin("MAIN", "D3"),  cpin("J3", "DIN"), "sig", "Parts", "LED data"),
    (14, pin("MAIN", "D4"),  cpin("J2", "SDA"), "sig", "Parts", "screen"),
    (15, pin("MAIN", "D5"),  cpin("J2", "SCL"), "sig", "Parts", "screen"),
    (16, pin("MAIN", "D7"),  cpin("G1", "TX"),  "sig", "Parts", "GPS data into the main board"),
    (17, pin("MAIN", "3V3"), cpin("J2", "3V3"), "3V3", "Parts", "screen power"),
    (18, cpin("J2", "3V3"),  cpin("G1", "VCC"), "3V3", "Parts", "GPS power (second wire on J2 3V3)"),
    (19, cpin("J3", "5V"),   "5V",     "5V",  "Parts", "LED power (crosses the GND rail)"),
    (20, cpin("J5", "GND"),  "GND",    "GND", "Ground hops", ""),
    (21, cpin("J4", "-"),    "GND",    "GND", "Ground hops", ""),
    (22, cpin("J3", "GND"),  "GND",   "GND", "Ground hops", ""),
    (23, cpin("J2", "GND"),  "GND",   "GND", "Ground hops", ""),
    (24, cpin("G1", "GND"),  "GND",             "GND", "Ground hops", ""),
]
# An end given as "5V" or "GND" means: any free hole on that rail. The router picks it.

STEPS = [  # (title, kind, wire numbers or None)
    ("Step 1 - Headers and connectors (top side)", "place", None),
    ("Step 2 - Solder them (underside)", "joints", None),
    ("Step 3 - The two rails (underside)", "rails", None),
    ("Step 4 - Power wires 1 to 6 (underside)", "wires", [1, 2, 3, 4, 5, 6]),
    ("Step 5 - Board links, wires 7 to 10 (underside)", "wires", [7, 8, 9, 10]),
    ("Step 6 - Part wires 11 to 19 (underside)", "wires", list(range(11, 20))),
    ("Step 7 - Ground hops, wires 20 to 24 (underside)", "wires", list(range(20, 25))),
]

# ---------------- checks ----------------
PINHOLES = {pin(b, p) for b in BOARDS for p in LEFT_PINS + RIGHT_PINS}
CONNHOLES = {(c[0] + c[6] * i, c[1]) for c in CONNS.values() for i in range(len(c[2]))}
JOINTS = PINHOLES | CONNHOLES
RAILHOLES = {(c, row) for row, a, b in RAILS.values() for c in range(a, b + 1)}
ends = {}
for n, a, b, *_ in W:
    assert a in JOINTS, (n, a)
    assert b in JOINTS or b in RAILS, (n, b, "end must be a pin or a rail")
    for e in (a, b):
        if e in JOINTS: ends.setdefault(e, []).append(n)
for e, ns in ends.items():
    if e in PINHOLES: assert len(ns) == 1, (e, ns)   # one wire per XIAO pin

# ---------------- routing ----------------
# Each wire is a shortest path on the hole grid that never passes over a solder joint, never
# runs along a rail (it may cross one), never shares a stretch with another wire, and only
# bends where no other wire is. Crossings and bends cost extra. Wires are routed one at a
# time; many random orders are tried and the cheapest complete layout is kept (fixed seed,
# so the result is the same on every run).
# The main board has 13 wires leaving its pins, but only 9 free lanes between the header rows,
# so a wire may pass over a header pin that has no wire of its own (trimmed flush, step 2):
# straight over it only, never bending or ending there, and at a cost so it is a last resort.
BEND, CROSS, RAILX, PINHOP = 4, 3, 1, 6
WIRED = {e for e in ends}
HOPPABLE = PINHOLES - WIRED

def route(a, b, occ):
    def goal(h, d):
        if isinstance(b, str):
            return (h[1] == RAILS[b][0] and h in RAILHOLES and d == "v" and not occ.get(h)
                    and h not in CAPHOLES)
        return h == b
    def ok_enter(h, d):
        if goal(h, d): return True
        if h in CAPHOLES: return False
        if h[0] in (1, 2, COLS): return False   # keep the edge columns clear: the case's bottom
                                                # lid-screw bosses pass under them (1: spare)
        if h[1] in SPARE["rows"]: return False   # the spare back / front rows
        if h in JOINTS and h not in HOPPABLE: return False
        if h in RAILHOLES and d != "v": return False          # never run along a rail
        o = occ.get(h, {})
        if "fixed" in o or d in o: return False
        return True
    best = {(a, None): 0}
    prev = {}
    q = [(0, a, None)]
    while q:
        cost, h, d = heapq.heappop(q)
        if h != a and goal(h, d):
            path = [h]; key = (h, d)
            while key in prev:
                key = prev[key]; path.append(key[0])
            return cost, path[::-1]
        if best.get((h, d), 1e9) < cost: continue
        for dc, dr, nd in ((1, 0, "h"), (-1, 0, "h"), (0, 1, "v"), (0, -1, "v")):
            nh = (h[0] + dc, h[1] + dr)
            if not (1 <= nh[0] <= COLS and 1 <= nh[1] <= ROWS): continue
            if not ok_enter(nh, nd): continue
            c = cost + 1
            if d and nd != d:
                if occ.get(h) or h in HOPPABLE: continue   # no bend on a crossing or over a pin
                c += BEND
            if nh in HOPPABLE and not goal(nh, nd): c += PINHOP
            if occ.get(nh) and not goal(nh, nd): c += CROSS
            if nh in RAILHOLES and not goal(nh, nd): c += RAILX
            if c < best.get((nh, nd), 1e9):
                best[(nh, nd)] = c; prev[(nh, nd)] = (h, d)
                heapq.heappush(q, (c, nh, nd))
    return None

def route_order(order):
    occ, paths, total = {}, {}, 0
    for n, a, b, *_ in order:
        r = route(a, b, occ)
        if not r: return None, None
        cost, p = r
        total += cost
        paths[n] = p
        for i, h in enumerate(p):
            o = occ.setdefault(h, {})
            if i == 0 or i == len(p) - 1:
                o["fixed"] = n; continue
            pa, pb = p[i - 1], p[i + 1]
            if pa[0] == pb[0]: o["v"] = n
            elif pa[1] == pb[1]: o["h"] = n
            else: o["fixed"] = n
    return total, paths

def route_all(tries=400):
    rnd = random.Random(7)
    best = (1e9, None)
    for t in range(tries):
        order = list(W)
        if t: rnd.shuffle(order)
        total, paths = route_order(order)
        if paths and total < best[0]: best = (total, paths)
    assert best[1], "no complete routing found"
    return best[1]

PATHS = route_all()
END = {n: p[-1] for n, p in PATHS.items()}        # where each wire really ends (rail holes chosen)
LANDINGS = {e for n, e in END.items() if e in RAILHOLES}
HOPS = {n: [h for h in p[1:-1] if h in HOPPABLE] for n, p in PATHS.items()}
def corners(p):
    out = [p[0]]
    for i in range(1, len(p) - 1):
        a, b, c = p[i - 1], p[i], p[i + 1]
        if (a[0] == b[0]) != (b[0] == c[0]): out.append(b)
    out.append(p[-1])
    return out
def cut_mm(n):
    run = (len(PATHS[n]) - 1) * PITCH
    return int(math.ceil((run + 12) / 5.0) * 5)       # + 2 x 3 mm stripped ends + a little slack

# Rail tacks: both ends, every hole a wire lands on, and enough in between that no stretch
# is longer than 5 holes; never on a hole another wire crosses.
CROSSED = {h for n, p in PATHS.items() for h in p[1:-1] if h in RAILHOLES}
def tacks(net):
    row, a, b = RAILS[net]
    t = {a, b, CAP_COL} | {c for (c, r) in LANDINGS if r == row}
    while True:
        s = sorted(t); add = None
        for x, y in zip(s, s[1:]):
            if y - x > 5:
                for c in sorted(range(x + 1, y), key=lambda c: abs(c - (x + y) / 2)):
                    if (c, row) not in CROSSED: add = c; break
                if add: break
        if not add: return sorted(t)
        t.add(add)
TACKS = {net: tacks(net) for net in RAILS}

def where(e):
    for b in BOARDS:
        for p in LEFT_PINS + RIGHT_PINS:
            if pin(b, p) == e: return f"{NAMES[b]} {p}"
    for k, (col, row, labs, *_, step) in CONNS.items():
        for i, lab in enumerate(labs):
            if (col + step * i, row) == e: return f"{k} {lab}"
    for net, (row, a, b) in RAILS.items():
        if e[1] == row and a <= e[0] <= b: return f"{net} rail"
    return "?"
WIRE = {w[0]: w for w in W}

# ---------------- drawing ----------------
P, M, TOP = 30, 74, 146
BW, BH = COLS * P, ROWS * P
PW = BW + 2 * M
def xy(c, r, mir):
    cc = COLS + 1 - c if mir else c
    return M + (cc - 0.5) * P, TOP + (r - 0.5) * P
def esc(s): return s.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;")

STYLE = ('<style>.t{font-size:22px;font-weight:700;fill:#111}.st{font-size:14px;fill:#444}'
         '.pcb{fill:#e8d8a4;stroke:#b39b55;stroke-width:2}.hole{fill:#fff8e1;stroke:#c9b06a;stroke-width:1}'
         '.n{font-size:10px;fill:#666;text-anchor:middle}.nb{font-size:10px;fill:#222;font-weight:700;text-anchor:middle}'
         '.rl{font-size:13px;font-weight:700}'
         '.xiao{fill:#2f6f4f;stroke:#174030;stroke-width:2}.usb{fill:#9aa0a6;stroke:#555}'
         '.bl{font-size:13px;font-weight:700;fill:#fff;text-anchor:middle}.bs{font-size:12px;fill:#d7f5e5;text-anchor:middle}'
         '.bs2{font-size:12px;font-weight:700;fill:#174030;text-anchor:middle}.pad{fill:#c0c0c0;stroke:#555;stroke-width:1}'
         '.pl{font-size:10px;font-weight:700;fill:#174030}.pli{font-size:10px;font-weight:700;fill:#fff}'
         '.term{fill:#4caf50;stroke:#2d6a2d;stroke-width:1.5}.fem{fill:#555;stroke:#111;stroke-width:1}'
         '.cl{font-size:10px;fill:#222;text-anchor:middle;font-weight:700}.ct{font-size:12px;font-weight:700;fill:#222;text-anchor:middle}'
         '.wn{font-size:11px;font-weight:700;fill:#111;text-anchor:middle}.lg{font-size:13px;fill:#222}'
         '.tx{font-size:14px;fill:#222}.txb{font-size:14px;fill:#111;font-weight:700}.mono{font-family:Menlo,Consolas,monospace;font-size:13px}'
         '</style>')

def board_panel(mir, *, title, sub, parts=1.0, rails=None, rail_tacks=False, wires_on=(), wires_done=(),
                joints_new=(), joints_done=(), highlight=(), gps_note=True, tag_ends=True):
    """One board picture. mir=True draws the underside (mirrored left-right, as you see it while
    soldering). parts = opacity of the things on the top side."""
    s = [f'<text x="{M - 50}" y="30" class="t">{esc(title)}</text>']
    for i, line in enumerate(sub):
        s.append(f'<text x="{M - 50}" y="{52 + i * 18}" class="st">{esc(line)}</text>')
    s.append(f'<rect x="{M - 10}" y="{TOP - 10}" width="{BW + 20}" height="{BH + 20}" rx="10" class="pcb"/>')
    for r in range(1, ROWS + 1):
        for c in range(1, COLS + 1):
            x, y = xy(c, r, mir)
            spare = c in SPARE["cols"] or r in SPARE["rows"]
            s.append(f'<circle cx="{x:.1f}" cy="{y:.1f}" r="3.4" class="hole"{" opacity=\"0.35\"" if spare else ""}/>')
    # every column and row numbered, on both sides of the board
    for c in range(1, COLS + 1):
        x, _ = xy(c, 1, mir)
        cls = "nb" if c % 5 == 0 else "n"
        s.append(f'<text x="{x:.1f}" y="{TOP - 30}" class="{cls}">{c}</text>'
                 f'<text x="{x:.1f}" y="{TOP + BH + 24}" class="{cls}">{c}</text>')
    for r in range(1, ROWS + 1):
        _, y = xy(1, r, mir)
        cls = "nb" if r % 5 == 0 else "n"
        s.append(f'<text x="{M - 24}" y="{y + 4:.1f}" class="{cls}">{r}</text>'
                 f'<text x="{M + BW + 24}" y="{y + 4:.1f}" class="{cls}">{r}</text>')
    s.append(f'<text x="{M + BW / 2}" y="{TOP - 62}" class="n">BACK EDGE (USB-C side, the case lid)</text>'
             f'<text x="{M + BW / 2}" y="{TOP + BH + 42}" class="n">FRONT EDGE (screen side)</text>')
    # GPS module outline (it sits above the board, over these rows)
    c0, c1, r0, r1 = GPS_MODULE
    (gx0, gy0), (gx1, gy1) = xy(c0 + 0.5, r0 + 0.5, mir), xy(c1 - 0.5, r1 - 0.5, mir)
    s.append(f'<rect x="{min(gx0, gx1) - P / 2:.1f}" y="{gy0 - P / 2:.1f}" width="{abs(gx1 - gx0) + P:.1f}" '
             f'height="{gy1 - gy0 + P:.1f}" rx="6" fill="#d9ead3" stroke="#6a9a5b" stroke-dasharray="6 4" '
             f'opacity="{0.9 * parts:.2f}"/>')
    if gps_note and parts > 0.5:
        cx = (gx0 + gx1) / 2
        s.append(f'<text x="{cx:.1f}" y="{gy0 + 6:.1f}" class="ct">GPS module</text>'
                 f'<text x="{cx:.1f}" y="{gy0 + 22:.1f}" class="n">plugs into G1 upside down,</text>'
                 f'<text x="{cx:.1f}" y="{gy0 + 35:.1f}" class="n">shield up, body over these rows</text>')
    # rails
    if rails:
        for net, (row, a, b) in RAILS.items():
            x1, y = xy(a, row, mir); x2, _ = xy(b, row, mir)
            s.append(f'<line x1="{x1:.1f}" y1="{y:.1f}" x2="{x2:.1f}" y2="{y:.1f}" stroke="{C[net]}" stroke-width="6" '
                     f'stroke-linecap="round" opacity="{rails}"/>')
            lx = (max(x1, x2) + 16) if not mir else (min(x1, x2) - 16)
            s.append(f'<text x="{lx:.1f}" y="{y + 4:.1f}" class="rl" text-anchor="{"start" if not mir else "end"}" '
                     f'fill="{C[net]}" opacity="{max(rails, 0.6)}">{net}</text>')
    # XIAOs
    for key, (l, r, chip, role) in BOARDS.items():
        x1, y1 = xy(l, PIN_ROW0, mir); x2, y2 = xy(r, PIN_ROW0 + 6, mir)
        lx, rx = min(x1, x2) - P * 0.6, max(x1, x2) + P * 0.6
        ty, by = y1 - P * 1.0, y2 + P * 1.2
        hl = key in highlight
        if parts > 0:
            s.append(f'<rect x="{lx:.1f}" y="{ty:.1f}" width="{rx - lx:.1f}" height="{by - ty:.1f}" rx="6" class="xiao" '
                     f'opacity="{0.92 * parts if not mir else 0.15 * parts:.2f}"/>')
        ux = (lx + rx) / 2
        if not mir and parts > 0.5:
            s.append(f'<rect x="{ux - 15:.1f}" y="{ty - 8:.1f}" width="30" height="14" rx="4" class="usb"/>'
                     f'<text x="{ux:.1f}" y="{(ty + by) / 2 + 2:.1f}" class="bl">{chip}</text>'
                     f'<text x="{ux:.1f}" y="{(ty + by) / 2 + 20:.1f}" class="bs">{role}</text>')
        for names, col, other in ((LEFT_PINS, l, r), (RIGHT_PINS, r, l)):
            ox, _ = xy(other, PIN_ROW0, mir)
            if hl:   # the female header strip itself
                xa, ya = xy(col, PIN_ROW0, mir); _, yb = xy(col, PIN_ROW0 + 6, mir)
                s.append(f'<rect x="{xa - 11:.1f}" y="{ya - 13:.1f}" width="22" height="{yb - ya + 26:.1f}" rx="3" '
                         f'fill="none" stroke="#e8590c" stroke-width="3"/>')
            for i, n in enumerate(names):
                x, y = xy(col, PIN_ROW0 + i, mir)
                s.append(f'<rect x="{x - 6:.1f}" y="{y - 6:.1f}" width="12" height="12" class="pad"/>')
                inward = 1 if ox > x else -1
                cls = "pli" if (not mir and parts > 0.5) else "pl"
                s.append(f'<text x="{x + inward * 14:.1f}" y="{y + 4:.1f}" class="{cls}" '
                         f'text-anchor="{"start" if inward > 0 else "end"}">{n}</text>')
        if mir:
            s.append(f'<text x="{ux:.1f}" y="{TOP - 46}" class="bs2">{NAMES[key]} board pins</text>')
    # connectors and G1
    for key, (col, row, labs, title, what, kind, step) in CONNS.items():
        xs = [xy(col + step * i, row, mir)[0] for i in range(len(labs))]
        _, y = xy(col, row, mir)
        hl = key in highlight
        term = step == 2
        cls = "term" if term else "fem"
        mmP = P / PITCH                   # drawing pixels per mm
        if term:   # real block size, centred on its pins
            cx, half = (min(xs) + max(xs)) / 2, len(labs) * TERM_W / 2 * mmP
            bx0, bx1, by0, by1 = cx - half, cx + half, y - TERM_D / 2 * mmP, y + TERM_D / 2 * mmP
        else:
            bx0, bx1, by0, by1 = min(xs) - 13, max(xs) + 13, y - 12, y + 12
        if parts > 0 or hl:
            s.append(f'<rect x="{bx0:.1f}" y="{by0:.1f}" width="{bx1 - bx0:.1f}" height="{by1 - by0:.1f}" rx="3" '
                     f'class="{cls}" opacity="{1 if hl else (parts if not mir else 0.3 * parts):.2f}"/>')
            if term and not mir:      # wire entries, on the front side
                for x in xs:
                    s.append(f'<rect x="{x - 7:.1f}" y="{by1 - 9:.1f}" width="14" height="7" rx="1" fill="#2d6a2d" opacity="{max(parts, 0.5):.2f}"/>')
            if hl:
                s.append(f'<rect x="{bx0 - 4:.1f}" y="{by0 - 4:.1f}" width="{bx1 - bx0 + 8:.1f}" height="{by1 - by0 + 8:.1f}" '
                         f'rx="5" fill="none" stroke="#e8590c" stroke-width="3"/>')
        for i, lab in enumerate(labs):
            s.append(f'<rect x="{xs[i] - 5:.1f}" y="{y - 5:.1f}" width="10" height="10" class="pad"/>'
                     f'<text x="{xs[i]:.1f}" y="{(y - 9) if term else (y + 26):.1f}" class="cl">{esc(lab)}</text>')
        ty = (by0 - 6) if term else (y + 42)
        s.append(f'<text x="{(min(xs) + max(xs)) / 2:.1f}" y="{ty:.1f}" class="ct">{key} {title}</text>')
    # C1, lying on the top side
    (cx0, cy0), (cx1, cy1) = xy(CAP_COL + 0.4, 7.9, mir), xy(CAP_COL + 5.1, 11.1, mir)
    hlc = "C1" in highlight
    if parts > 0 or hlc:
        op = 1 if (not mir or hlc) else 0.3 * parts
        s.append(f'<rect x="{min(cx0, cx1):.1f}" y="{cy0:.1f}" width="{abs(cx1 - cx0):.1f}" height="{cy1 - cy0:.1f}" rx="10" '
                 f'fill="#3b6fb6" stroke="#1d3f73" stroke-width="1.5" opacity="{op:.2f}"/>'
                 f'<rect x="{min(cx0, cx1):.1f}" y="{cy1 - (cy1 - cy0) * 0.28:.1f}" width="{abs(cx1 - cx0):.1f}" '
                 f'height="{(cy1 - cy0) * 0.28:.1f}" fill="#dfe7f3" opacity="{op:.2f}"/>')
        if not mir:
            mx = (cx0 + cx1) / 2
            s.append(f'<text x="{mx:.1f}" y="{cy0 + 22:.1f}" class="bl">C1 470uF</text>'
                     f'<text x="{mx:.1f}" y="{cy1 - 6:.1f}" class="cl">- stripe -</text>')
        if hlc:
            s.append(f'<rect x="{min(cx0, cx1) - 4:.1f}" y="{cy0 - 4:.1f}" width="{abs(cx1 - cx0) + 8:.1f}" height="{cy1 - cy0 + 8:.1f}" '
                     f'rx="12" fill="none" stroke="#e8590c" stroke-width="3"/>')
    for h, lab in CAPHOLES.items():
        x, y = xy(*h, mir)
        s.append(f'<text x="{x + 12:.1f}" y="{y - 6:.1f}" class="cl">{"C1" + lab}</text>')
    # solder joints: done (grey dot), new (red ring)
    for h in joints_done:
        x, y = xy(*h, mir); s.append(f'<circle cx="{x:.1f}" cy="{y:.1f}" r="5" fill="#8a8a8a" stroke="#555"/>')
    if rail_tacks:
        for net, cols in TACKS.items():
            for c in cols:
                x, y = xy(c, RAILS[net][0], mir)
                s.append(f'<circle cx="{x:.1f}" cy="{y:.1f}" r="9" fill="none" stroke="#e03131" stroke-width="2.5"/>')
    # wires: done ones thin grey, current ones in colour with numbered ends
    for n in wires_done:
        pts = " ".join(f"{xy(*h, mir)[0]:.1f},{xy(*h, mir)[1]:.1f}" for h in corners(PATHS[n]))
        s.append(f'<polyline points="{pts}" fill="none" stroke="#9a9a9a" stroke-width="3" stroke-linejoin="round" opacity=".7"/>')
    for n in wires_on:
        key = WIRE[n][3]
        pts = " ".join(f"{xy(*h, mir)[0]:.1f},{xy(*h, mir)[1]:.1f}" for h in corners(PATHS[n]))
        s.append(f'<polyline points="{pts}" fill="none" stroke="#fff" stroke-width="7" stroke-linejoin="round"/>'
                 f'<polyline points="{pts}" fill="none" stroke="{C[key]}" stroke-width="4" stroke-linejoin="round"/>')
    for h in joints_new:
        x, y = xy(*h, mir); s.append(f'<circle cx="{x:.1f}" cy="{y:.1f}" r="13" fill="none" stroke="#e03131" stroke-width="2.5"/>')
    if tag_ends:
        for n in wires_on:
            key = WIRE[n][3]
            for e in (PATHS[n][0], PATHS[n][-1]):
                x, y = xy(*e, mir)
                s.append(f'<circle cx="{x:.1f}" cy="{y:.1f}" r="9" fill="#fff" stroke="{C[key]}" stroke-width="3"/>'
                         f'<text x="{x:.1f}" y="{y + 4:.1f}" class="wn">{n}</text>')
    return s

def svg(parts, height):
    return (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {PW} {height}" width="{PW}" height="{height}" '
            f'font-family="Helvetica, Arial, sans-serif">' + STYLE + f'<rect width="{PW}" height="{height}" fill="#fff"/>'
            + "\n".join(parts) + "</svg>")

PANEL_H = TOP + BH + 60
def notes_block(y0, lines):
    out = []
    y = y0
    for ln in lines:
        cls = "txb" if ln.startswith("!") else "tx"
        mono = " mono" if ln.startswith("|") else ""
        t = ln.lstrip("!|")
        out.append(f'<text x="{M - 50}" y="{y}" class="{cls}{mono}" xml:space="preserve">{esc(t)}</text>')
        y += 20
    return out, y

def wire_line(n):
    _, a, _, key, g, note = WIRE[n]; b = END[n]
    return (f"|W{n:<3} {where(a):<14} hole {a[0]:>2},{a[1]:<2}  ->  {where(b):<14} hole {b[0]:>2},{b[1]:<2}"
            f"  cut {cut_mm(n):>3} mm" + "".join(f"  (over unused pin {where(h)})" for h in HOPS[n]))

ALL_JOINTS = sorted(JOINTS)
def write(name, body, h):
    open(name, "w").write(svg(body, h))

os.makedirs(os.path.join(OUT, "steps"), exist_ok=True)
done = []
for i, (title, kind, wires) in enumerate(STEPS, 1):
    path = os.path.join(OUT, "steps", f"step-{i}.svg")
    if kind == "place":
        body = board_panel(False, title=title,
                           sub=["Top view (the parts side). Orange outlines: what goes on in this step."],
                           parts=1.0, rails=0.25, highlight=set(BOARDS) | set(CONNS) | {"C1"})
        notes = [f"!Female headers for the XIAOs: six 7-pin pieces (two per board) on rows {PIN_ROW0} to {PIN_ROW0 + 6}.",
                 "   ".join(f"{NAMES[b]} board: columns {BOARDS[b][0]} and {BOARDS[b][1]}." for b in BOARDS),
                 "Push the headers onto each XIAO's pins first, then set the XIAO on the board USB-C toward the back",
                 "edge, so the spacing is exact. Solder (step 2), then pull the XIAOs out again until the end.",
                 f"!G1, the GPS socket: one 5-pin female header, row {GPS_ROW}, columns {GPS_COL0} to {GPS_COL0 + 4}.",
                 "!Screw terminals (5.08 mm, pins in every second hole), wire entries toward the FRONT edge:",
                 "  ".join(f"{k} {CONNS[k][3]}: row {CONNS[k][1]}, cols "
                           + "/".join(str(CONNS[k][0] + 2 * i) for i in range(len(CONNS[k][2]))) + "." for k in ("J3", "J5", "J4")),
                 f"J2 screen: two 2-way blocks slid together, row {CONNS['J2'][1]}, cols "
                 + "/".join(str(CONNS['J2'][0] + 2 * i) for i in range(4)) + ". J3 + J5: slid together too.",
                 f"!C1, 470 uF: legs through {CAP_COL},{RAILS['5V'][0]} (+) and {CAP_COL},{RAILS['GND'][0]} (-, striped side), body bent over flat to the right.",
                 "Tip: hold everything down with masking tape before you turn the board over."]
        nb, h = notes_block(PANEL_H + 10, notes)
    elif kind == "joints":
        body = board_panel(True, title=title,
                           sub=["Underside view, mirrored: this is how the board looks when you turn it over.",
                                f"Red rings: solder every one of these {len(ALL_JOINTS)} pins."],
                           parts=0.6, rails=0.0, joints_new=ALL_JOINTS)
        notes = ["!Solder one pin at each end of a header first, check it sits flat, then do the rest.",
                 "Each joint: iron on the pin and the pad together for 1-2 s, feed solder in, a small shiny cone.",
                 "Look at every pair of neighbouring pins: no solder bridge between them.",
                 "Then trim every pin with flush cutters to about 1 mm, so the wires can lie flat.",
                 "Wires later pass straight over these pins, which have no wire of their own: "
                 + ", ".join(f"{where(h)} ({h[0]},{h[1]})" for n in sorted(HOPS) for h in HOPS[n]) + "."]
        nb, h = notes_block(PANEL_H + 10, notes)
        done = list(ALL_JOINTS)
    elif kind == "rails":
        tk = sum(len(v) for v in TACKS.values())
        body = board_panel(True, title=title,
                           sub=[f"Bare tinned wire along row {RAILS['5V'][0]} (5V) and row {RAILS['GND'][0]} (GND), "
                                f"columns {RAILS['5V'][1]} to {RAILS['5V'][2]}.",
                                f"Red rings: solder the wire down at these {tk} holes."],
                           parts=0.35, rails=0.95, rail_tacks=True, joints_done=done)
        notes = ["!Cut two 75 mm lengths of bare wire (22 AWG). Straighten them (pull on both ends with pliers).",
                 f"5V rail, row {RAILS['5V'][0]}: solder at columns {', '.join(map(str, TACKS['5V']))}.  (Column {CAP_COL} on both rails is C1's legs.)",
                 f"GND rail, row {RAILS['GND'][0]}: solder at columns {', '.join(map(str, TACKS['GND']))}.",
                 "Lay the wire over the holes, solder one end, pull it tight, solder the other end, then the rest.",
                 "!The two rails are side by side: check with the meter that they do NOT beep."]
        nb, h = notes_block(PANEL_H + 10, notes)
        done = done + [(c, RAILS[n][0]) for n in TACKS for c in TACKS[n]]
    else:
        prev = [n for s_ in STEPS[:i - 1] if s_[2] for n in s_[2]]
        newj = [e for n in wires for e in (PATHS[n][0], PATHS[n][-1])]
        body = board_panel(True, title=title,
                           sub=["Underside view. Coloured: the wires for this step, with their path. Grey: wires done already.",
                                "Red rings: the solder joints for this step (both ends of each wire)."],
                           parts=0.35, rails=0.9, wires_on=wires, wires_done=prev, joints_done=done, joints_new=newj)
        notes = ["!Each wire: cut to the length below, strip 3 mm at each end, bend it along the path shown,",
                 "!lay each bare end flat against its pin (or the rail) and solder. Insulated wire may cross others.",
                 ""] + [wire_line(n) for n in wires]
        extra = {6: ["Wire 18 is the second wire on J2's 3V3 pin (wire 17 is the first): that is intended."],
                 7: [f"Wire 24 goes to column {PATHS[24][-1][0]} on the GND rail, the free hole nearest G1's GND pin."]}
        notes += [""] + extra.get(i, [])
        nb, h = notes_block(PANEL_H + 10, notes)
        done = done + newj
    write(path, body + nb, h + 20)

# ---------------- overview ----------------
top = board_panel(False, title="1. Top view - where the parts go",
                  sub=["Whole 7 x 9 cm board (31 x 26 holes; grey = left empty). XIAOs and the GPS module in female headers, "
                       "USB-C at the back edge. Rails underneath."],
                  parts=1.0, rails=0.3)
bottom = board_panel(True, title="2. Underside view - every wire and its path (mirrored: what you see while soldering)",
                     sub=["Each number is one insulated wire between the two holes with that number. "
                          "The build steps (docs/steps/) go one group at a time."],
                     parts=0.35, rails=0.9, wires_on=[w[0] for w in W])
legend = [("5V", "5 V"), ("GND", "ground"), ("3V3", "3.3 V (screen, GPS)"), ("c5", "link: main and 5 GHz board"),
          ("bt", "link: main and Bluetooth board"), ("sig", "button / buzzer / LED / screen / GPS")]
lg = []
for i, (k, lab) in enumerate(legend):
    x = M - 40 + (i % 3) * 330; y = 2 * PANEL_H + 40 + (i // 3) * 26
    lg.append(f'<line x1="{x}" y1="{y}" x2="{x + 30}" y2="{y}" stroke="{C[k]}" stroke-width="5"/>'
              f'<text x="{x + 38}" y="{y + 5}" class="lg">{lab}</text>')
body = top + [f'<g transform="translate(0,{PANEL_H})">'] + bottom + ["</g>"] + lg
write(os.path.join(OUT, "perfboard.svg"), body, 2 * PANEL_H + 100)

# ---------------- wire table into perfboard.md ----------------
rows = ["| # | From | Hole | To | Hole | Cut | Note |", "|---|---|---|---|---|---|---|"]
group = None
for n, a, _, key, g, note in W:
    b = END[n]
    if g != group:
        rows.append(f"| | **{g}** | | | | | |"); group = g
    hop = "; ".join(f"passes over the unused {where(h)} pin" for h in HOPS[n])
    note = "; ".join(x for x in (note, hop) if x)
    rows.append(f"| {n} | {where(a)} | {a[0]},{a[1]} | {where(b)} | {b[0]},{b[1]} | {cut_mm(n)} mm | {note} |")
md = os.path.join(OUT, "perfboard.md")
if os.path.exists(md):
    t = open(md).read()
    new, k = re.subn(r"(<!-- wires -->\n).*?(<!-- /wires -->)", lambda m: m.group(1) + "\n".join(rows) + "\n" + m.group(2), t, flags=re.S)
    if k: open(md, "w").write(new)
    else: print("perfboard.md has no <!-- wires --> markers; table not written")
print("ok", len(W), "wires routed; total wire", sum(cut_mm(n) for n in PATHS), "mm; tacks", TACKS)
