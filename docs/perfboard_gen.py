"""Perfboard layout for the three-XIAO AirWatch build (makes docs/perfboard.svg and the wire list).
Grid: the whole common 7 x 9 cm board, 30 columns x 24 rows, 2.54 mm pitch, (col, row), 1-based,
long side left to right. The XIAOs' first pins are on row 1 so their USB-C ports reach the back edge
(the case's lid); the free rows at the front take the GPS module.
Writes perfboard.svg (top view + mirrored underside view) and wires.md (the list)."""
import sys

OUT = sys.argv[1] if len(sys.argv) > 1 else "."   # python3 perfboard_gen.py docs
COLS, ROWS = 30, 24
LEFT_PINS  = ["D0", "D1", "D2", "D3", "D4", "D5", "D6"]
RIGHT_PINS = ["5V", "GND", "3V3", "D10", "D9", "D8", "D7"]
BOARDS = {  # key: (left col, right col, chip, role)
    "BT":   (3, 9,  "XIAO ESP32-S3", "Bluetooth board"),
    "MAIN": (12, 18, "XIAO ESP32-S3", "Main board (yours)"),
    "C5":   (21, 27, "XIAO ESP32-C5", "5 GHz board"),
}
NAMES = {"BT": "Bluetooth", "MAIN": "Main", "C5": "5 GHz"}
PIN_ROW0 = 1
def pin(b, n):
    l, r, *_ = BOARDS[b]
    return (l, PIN_ROW0 + LEFT_PINS.index(n)) if n in LEFT_PINS else (r, PIN_ROW0 + RIGHT_PINS.index(n))

RAILS = {"5V": (9, 2, 28), "GND": (10, 2, 28)}          # row, from col, to col (underside, bare wire)
CONN_ROW = 14
GPS_ZONE = (17, 23, 19, 23)   # cols, rows: the GPS module sits here on VHB tape (its own short wires to J1)
CONNS = {   # key: (first col, pin labels, title, what plugs in)
    "J5": (2,  ["SW", "GND"], "Button", "mark button"),
    "J4": (5,  ["+", "-"], "Buzzer", "buzzer"),
    "J3": (8,  ["DIN", "5V", "GND"], "LED", "WS2812B LED"),
    "J2": (13, ["SDA", "SCL", "3V3", "GND"], "OLED", "screen"),
    "J1": (22, ["TX", "3V3", "GND"], "GPS", "ATGM336H GPS (its TX)"),
}
def cpin(c, lab):
    col, labs, *_ = CONNS[c]
    return (col + labs.index(lab), CONN_ROW)

C = {"5V": "#d62728", "GND": "#1a1a1a", "3V3": "#ff7f0e", "c5": "#1f77b4", "bt": "#9467bd", "sig": "#2ca02c"}
def rail(net, col): return (col, RAILS[net][0])
# (n, end A, end B, colour key, group, text)
W = [
    (1,  pin("BT", "5V"),    rail("5V", 10),  "5V",  "Power", "Bluetooth board 5V -> 5V rail"),
    (2,  pin("BT", "GND"),   rail("GND", 11), "GND", "Power", "Bluetooth board GND -> GND rail"),
    (3,  pin("MAIN", "5V"),  rail("5V", 19),  "5V",  "Power", "Main board 5V -> 5V rail"),
    (4,  pin("MAIN", "GND"), rail("GND", 20), "GND", "Power", "Main board GND -> GND rail"),
    (5,  pin("C5", "5V"),    rail("5V", 28),  "5V",  "Power", "5 GHz board 5V -> 5V rail"),
    (6,  pin("C5", "GND"),   rail("GND", 26), "GND", "Power", "5 GHz board GND -> GND rail"),
    (7,  pin("MAIN", "D8"),  pin("C5", "D7"), "c5",  "Board links", "Main D8 -> 5 GHz board D7 (main talks to it)"),
    (8,  pin("C5", "D6"),    pin("MAIN", "D9"), "c5", "Board links", "5 GHz board D6 -> main D9 (it talks to main)"),
    (9,  pin("MAIN", "D0"),  pin("BT", "D7"), "bt",  "Board links", "Main D0 -> Bluetooth board D7 (main talks to it)"),
    (10, pin("BT", "D6"),    pin("MAIN", "D10"), "bt", "Board links", "Bluetooth board D6 -> main D10 (it talks to main)"),
    (11, pin("MAIN", "D1"),  cpin("J5", "SW"),  "sig", "Parts", "Main D1 -> J5 button"),
    (12, pin("MAIN", "D2"),  cpin("J4", "+"),   "sig", "Parts", "Main D2 -> J4 buzzer +"),
    (13, pin("MAIN", "D3"),  cpin("J3", "DIN"), "sig", "Parts", "Main D3 -> J3 LED DIN"),
    (14, pin("MAIN", "D4"),  cpin("J2", "SDA"), "sig", "Parts", "Main D4 -> J2 screen SDA"),
    (15, pin("MAIN", "D5"),  cpin("J2", "SCL"), "sig", "Parts", "Main D5 -> J2 screen SCL"),
    (16, pin("MAIN", "D7"),  cpin("J1", "TX"),  "sig", "Parts", "Main D7 -> J1 GPS TX"),
    (17, pin("MAIN", "3V3"), cpin("J2", "3V3"), "3V3", "Parts", "Main 3V3 -> J2 screen 3V3"),
    (18, cpin("J2", "3V3"),  cpin("J1", "3V3"), "3V3", "Parts", "J2 3V3 -> J1 GPS 3V3 (second wire on that pin)"),
    (19, cpin("J3", "5V"),   rail("5V", 9),     "5V",  "Parts", "J3 LED 5V -> 5V rail (crosses the GND rail)"),
    (20, cpin("J5", "GND"),  rail("GND", 3),    "GND", "Ground hops", "J5 GND -> GND rail, straight up"),
    (21, cpin("J4", "-"),    rail("GND", 6),    "GND", "Ground hops", "J4 buzzer - -> GND rail, straight up"),
    (22, cpin("J3", "GND"),  rail("GND", 10),   "GND", "Ground hops", "J3 LED GND -> GND rail, straight up"),
    (23, cpin("J2", "GND"),  rail("GND", 16),   "GND", "Ground hops", "J2 screen GND -> GND rail, straight up"),
    (24, cpin("J1", "GND"),  rail("GND", 24),   "GND", "Ground hops", "J1 GPS GND -> GND rail, straight up"),
]

# sanity: no two wires end on the same rail hole; every end is a real hole
ends = {}
for n, a, b, *_ in W:
    for e in (a, b):
        assert 1 <= e[0] <= COLS and 1 <= e[1] <= ROWS, (n, e)
        if e[1] in (RAILS["5V"][0], RAILS["GND"][0]):
            assert e not in ends, (n, e, ends.get(e))
        ends.setdefault(e, []).append(n)
pinholes = {pin(b, p) for b in BOARDS for p in LEFT_PINS + RIGHT_PINS}
for e, ns in ends.items():
    if e in pinholes: assert len(ns) == 1, (e, ns)       # one wire per header pin

P, M, TOP = 32, 80, 120
PW = COLS * P + 2 * M
PH = ROWS * P + TOP + 120
def xy(c, r, mir):
    cc = COLS + 1 - c if mir else c
    return M + (cc - 0.5) * P, TOP + (r - 0.5) * P

def tag(x, y, n, col, small=False):
    r = 10
    return (f'<circle cx="{x:.1f}" cy="{y:.1f}" r="{r}" fill="#fff" stroke="{col}" stroke-width="3"/>'
            f'<text x="{x:.1f}" y="{y+4:.1f}" class="wn">{n}</text>')

def panel(oy, mir, title, sub):
    s = [f'<g transform="translate(0,{oy})">',
         f'<text x="{M-40}" y="28" class="t">{title}</text><text x="{M-40}" y="50" class="st">{sub}</text>',
         f'<rect x="{M-10}" y="{TOP-10}" width="{COLS*P+20}" height="{ROWS*P+20}" rx="10" class="pcb"/>']
    for r in range(1, ROWS + 1):
        for c in range(1, COLS + 1):
            x, y = xy(c, r, mir); s.append(f'<circle cx="{x:.1f}" cy="{y:.1f}" r="3.4" class="hole"/>')
    for c in (1, 5, 10, 15, 20, 25, 30):
        x, _ = xy(c, 1, mir); s.append(f'<text x="{x:.1f}" y="{TOP + ROWS * P + 24}" class="n">{c}</text>')
    gc0, gc1, gr0, gr1 = GPS_ZONE
    (gx0, gy0), (gx1, gy1) = xy(gc0, gr0, mir), xy(gc1, gr1, mir)
    s.append(f'<rect x="{min(gx0, gx1) - P / 2:.1f}" y="{gy0 - P / 2:.1f}" width="{abs(gx1 - gx0) + P:.1f}" '
             f'height="{gy1 - gy0 + P:.1f}" rx="6" fill="#d9ead3" stroke="#6a9a5b" stroke-dasharray="6 4" '
             f'opacity="{0.35 if mir else 1}"/>')
    if not mir:
        s.append(f'<text x="{(gx0 + gx1) / 2:.1f}" y="{(gy0 + gy1) / 2:.1f}" class="ct">GPS module</text>'
                 f'<text x="{(gx0 + gx1) / 2:.1f}" y="{(gy0 + gy1) / 2 + 16:.1f}" class="n">on VHB tape, short wires to J1</text>')
    for r in (1, 5, 10, 15, 20, 24):
        _, y = xy(1, r, mir); xx = M - 24 if not mir else M + COLS * P + 24
        s.append(f'<text x="{xx}" y="{y+4:.1f}" class="n">{r}</text>')
    # rails (on the underside: drawn faint in the top view)
    for net, (row, a, b) in RAILS.items():
        x1, y = xy(a, row, mir); x2, _ = xy(b, row, mir)
        s.append(f'<line x1="{x1:.1f}" y1="{y:.1f}" x2="{x2:.1f}" y2="{y:.1f}" stroke="{C[net]}" stroke-width="6" '
                 f'stroke-linecap="round" opacity="{0.9 if mir else 0.35}"/>')
        lx = (max(x1, x2) + 18) if not mir else (min(x1, x2) - 18)
        s.append(f'<text x="{lx:.1f}" y="{y+4:.1f}" class="rl" text-anchor="{"start" if not mir else "end"}" fill="{C[net]}">{net} rail</text>')
    # boards
    for key, (l, r, chip, role) in BOARDS.items():
        x1, y1 = xy(l, PIN_ROW0, mir); x2, y2 = xy(r, PIN_ROW0 + 6, mir)
        lx, rx = min(x1, x2) - P * 0.6, max(x1, x2) + P * 0.6
        ty, by = y1 - P * 1.2, y2 + P * 1.2
        s.append(f'<rect x="{lx:.1f}" y="{ty:.1f}" width="{rx-lx:.1f}" height="{by-ty:.1f}" rx="6" class="xiao" opacity="{0.18 if mir else 0.92}"/>')
        ux = (lx + rx) / 2
        s.append(f'<rect x="{ux-15:.1f}" y="{ty-14:.1f}" width="30" height="16" rx="4" class="usb" opacity="{0.3 if mir else 1}"/>')
        if not mir:
            s.append(f'<text x="{ux:.1f}" y="{(ty+by)/2-6:.1f}" class="bl">{chip}</text>'
                     f'<text x="{ux:.1f}" y="{(ty+by)/2+12:.1f}" class="bs">{role}</text>')
        else:
            s.append(f'<text x="{ux:.1f}" y="{ty-20:.1f}" class="bs2">{role}</text>')
        for names, col, other in ((LEFT_PINS, l, r), (RIGHT_PINS, r, l)):
            ox, _ = xy(other, PIN_ROW0, mir)
            for i, n in enumerate(names):
                x, y = xy(col, PIN_ROW0 + i, mir)
                s.append(f'<rect x="{x-6:.1f}" y="{y-6:.1f}" width="12" height="12" class="pad"/>')
                inward = 1 if ox > x else -1          # pin names inside the board, like its silkscreen
                tx = x + inward * 15
                cls = "pli" if not mir else "pl"
                s.append(f'<text x="{tx:.1f}" y="{y+4:.1f}" class="{cls}" text-anchor="{"start" if inward > 0 else "end"}">{n}</text>')
        if not mir:
            s.append(f'<text x="{ux:.1f}" y="{by+16:.1f}" class="n">USB-C to the top edge</text>')
    # connectors
    for key, (col, labs, title, what) in CONNS.items():
        xs = [xy(col + i, CONN_ROW, mir)[0] for i in range(len(labs))]
        _, y = xy(col, CONN_ROW, mir)
        s.append(f'<rect x="{min(xs)-14:.1f}" y="{y-13:.1f}" width="{max(xs)-min(xs)+28:.1f}" height="26" rx="3" class="jst"/>')
        for i, lab in enumerate(labs):
            s.append(f'<rect x="{xs[i]-5:.1f}" y="{y-5:.1f}" width="10" height="10" class="pad"/>'
                     f'<text x="{xs[i]:.1f}" y="{y+34:.1f}" class="cl">{lab}</text>')
        s.append(f'<text x="{(min(xs)+max(xs))/2:.1f}" y="{y+54:.1f}" class="ct">{key} {title}</text>')
    # wire ends: numbered tags (+ faint guide line in the underside view)
    if mir:
        for n, a, b, key, *_ in W:
            (xa, ya), (xb, yb) = xy(*a, True), xy(*b, True)
            s.append(f'<line x1="{xa:.1f}" y1="{ya:.1f}" x2="{xb:.1f}" y2="{yb:.1f}" stroke="{C[key]}" stroke-width="2" '
                     f'stroke-dasharray="5 4" opacity=".45"/>')
    for n, a, b, key, *_ in W:
        for e in (a, b):
            x, y = xy(*e, mir)
            s.append(tag(x, y, n, C[key]))
    s.append('</g>')
    return "\n".join(s)

H = 2 * PH + 90
out = [f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {PW} {H}" width="{PW}" height="{H}" font-family="Helvetica, Arial, sans-serif">',
       '<style>.t{font-size:22px;font-weight:700;fill:#111}.st{font-size:14px;fill:#444}'
       '.pcb{fill:#e8d8a4;stroke:#b39b55;stroke-width:2}.hole{fill:#fff8e1;stroke:#c9b06a;stroke-width:1}'
       '.n{font-size:11px;fill:#555;text-anchor:middle}.rl{font-size:13px;font-weight:700}'
       '.xiao{fill:#2f6f4f;stroke:#174030;stroke-width:2}.usb{fill:#9aa0a6;stroke:#555}'
       '.bl{font-size:13px;font-weight:700;fill:#fff;text-anchor:middle}.bs{font-size:12px;fill:#d7f5e5;text-anchor:middle}'
       '.bs2{font-size:12px;font-weight:700;fill:#174030;text-anchor:middle}.pad{fill:#c0c0c0;stroke:#555;stroke-width:1}'
       '.pl{font-size:10px;font-weight:700;fill:#174030}.pli{font-size:10px;font-weight:700;fill:#ffffff}.jst{fill:#f6f6f6;stroke:#666;stroke-width:1.5}'
       '.cl{font-size:10px;fill:#222;text-anchor:middle}.ct{font-size:12px;font-weight:700;fill:#222;text-anchor:middle}'
       '.wn{font-size:11px;font-weight:700;fill:#111;text-anchor:middle}.lg{font-size:13px;fill:#222}</style>',
       f'<rect width="{PW}" height="{H}" fill="#fff"/>',
       panel(0, False, "1. Top view - where the parts go",
             "Whole 7 x 9 cm board (30 x 24 holes). XIAOs in female headers from row 1, USB-C at the back edge. "
             "Rails underneath."),
       panel(PH, True, "2. Underside view - the wires (mirrored: what you see while soldering)",
             "Solder one insulated wire between the two holes with the same number. Route it any way; crossing other wires is fine.")]
lx, ly = M - 40, 2 * PH + 30
legend = [("5V", "5 V"), ("GND", "ground"), ("3V3", "3.3 V (screen, GPS)"), ("c5", "link: main and 5 GHz board"),
          ("bt", "link: main and Bluetooth board"), ("sig", "button / buzzer / LED / screen / GPS")]
for i, (k, lab) in enumerate(legend):
    x = lx + (i % 3) * 300; y = ly + (i // 3) * 26
    out.append(f'<line x1="{x}" y1="{y}" x2="{x+30}" y2="{y}" stroke="{C[k]}" stroke-width="5"/><text x="{x+38}" y="{y+5}" class="lg">{lab}</text>')
out.append("</svg>")
open(OUT + "/perfboard.svg", "w").write("\n".join(out))

def where(e):
    for b in BOARDS:
        for p in LEFT_PINS + RIGHT_PINS:
            if pin(b, p) == e: return f"{NAMES[b]} {p}"
    for k, (col, labs, title, _) in CONNS.items():
        for i, lab in enumerate(labs):
            if (col + i, CONN_ROW) == e: return f"{k} {lab}"
    for net, (row, a, b) in RAILS.items():
        if e[1] == row and a <= e[0] <= b: return f"{net} rail"
    return "?"
rows = ["| # | From | To | Hole (col,row) | Hole (col,row) | Note |", "|---|---|---|---|---|---|"]
group = None
for n, a, b, key, g, text in W:
    if g != group:
        rows.append(f"| | **{g}** | | | | |"); group = g
    rows.append(f"| {n} | {where(a)} | {where(b)} | {a[0]},{a[1]} | {b[0]},{b[1]} | {text.split(' -> ')[-1] if '(' in text else ''} |")
open(OUT + "/wires.md", "w").write("\n".join(rows) + "\n")
print("ok", len(W), "wires")
