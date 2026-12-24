#!/usr/bin/env python3
"""Reads a board's Gerbers and prints which holes its copper joins (the
netlist), naming the three XIAO footprints' pins by position, then checks the
rules that matter for AirWatch. For checking a new revision before ordering it.

    pip install gerbonara cairosvg numpy scipy pillow
    python3 pcb/check_netlist.py pcb/airwatch3_rev_b/gerbers

How: each copper layer is drawn at 40 pixels per mm and split into connected
areas; every drilled hole joins the areas it sits in on both layers. Copper
that does not touch is a separate net, so an accidental short shows up as two
nets merged. A pad's name comes from where it is: three XIAO footprints are
found as pairs of 7-hole columns 15.24 mm apart, left to right Bluetooth,
main, 5 GHz, with the USB end at the top (left column D0-D6 from the top, right
column 5V, GND, 3V3, D10-D7). Other holes are listed by position (mm from the
board's bottom-left corner; J = a 1.4 mm hole, a connector).

Checks (exit status 1 if one fails):
- the three GND pins share one net, and 5V never touches 3V3 or GND;
- no two XIAO signal pins are joined directly (each link or part line goes
  through its own resistor or part);
- the helpers' 3V3 pins are not wired to anything (their regulators would
  fight the main board's);
- each helper's 5V is not wired straight to the main board's 5V (rev B puts a
  diode in between, so a helper on its own USB cable does not power the rest).
The rest - which pin reaches which connector through which part - is printed
for comparing with the table in pcb/README.md.
"""
import collections
import io
import os
import sys
import warnings

warnings.filterwarnings("ignore")
import cairosvg                      # noqa: E402
import numpy as np                   # noqa: E402
from PIL import Image                # noqa: E402
from scipy import ndimage            # noqa: E402
from gerbonara import ExcellonFile, GerberFile, LayerStack   # noqa: E402

PX = 40.0                            # pixels per mm: a 0.2 mm gap is 8 pixels
LEFT = ["D0", "D1", "D2", "D3", "D4", "D5", "D6"]
RIGHT = ["5V", "GND", "3V3", "D10", "D9", "D8", "D7"]
BOARDS = ["BT", "MAIN", "C5"]


def netlist(folder):
    stack = LayerStack.open(folder)
    (x0, y0), (x1, y1) = stack.board_bounds(unit="mm")
    bounds = ((x0, y0), (x1, y1))
    w, h = int((x1 - x0) * PX), int((y1 - y0) * PX)

    def raster(layer):
        svg = str(layer.to_svg(force_bounds=bounds, fg="black", bg="white"))
        png = cairosvg.svg2png(bytestring=svg.encode(), output_width=w, output_height=h)
        return ndimage.label(np.array(Image.open(io.BytesIO(png)).convert("L")) < 128)[0]

    layers = [raster(stack.graphic_layers[(side, "copper")]) for side in ("top", "bottom")]
    holes = []
    for drill in stack.drill_layers:
        holes += [(o.x, o.y, round(o.tool.diameter, 2)) for o in drill.objects]

    def area(lab, x, y):
        c, r = int((x - x0) * PX), int((y1 - y) * PX)
        v = lab[max(0, r - 3):r + 4, max(0, c - 3):c + 4]
        v = v[v > 0]
        return int(np.bincount(v).argmax()) if v.size else 0

    parent = {}

    def find(a):
        while parent.setdefault(a, a) != a:
            a = parent[a]
        return a

    for i, (x, y, _) in enumerate(holes):
        find(("h", i))
        for n, lab in enumerate(layers):
            a = area(lab, x, y)
            if a:
                parent[find(("h", i))] = find((n, a))
    nets = collections.defaultdict(list)
    for i in range(len(holes)):
        nets[find(("h", i))].append(i)
    return holes, list(nets.values()), (x1 - x0, y1 - y0)


def names(holes):
    cols = collections.defaultdict(list)
    for i, (x, y, d) in enumerate(holes):
        if 0.9 <= d <= 1.1:
            cols[round(x, 1)].append((y, i))
    xs = sorted(x for x, v in cols.items() if len(v) >= 7)
    pairs = [(a, b) for a in xs for b in xs if 14.7 < b - a < 15.8]
    out = {}
    for (xl, xr), board in zip(sorted(pairs), BOARDS):
        for (_, i), n in zip(sorted(cols[xl], reverse=True)[:7], LEFT):
            out[i] = f"{board}.{n}"
        for (_, i), n in zip(sorted(cols[xr], reverse=True)[:7], RIGHT):
            out[i] = f"{board}.{n}"
    for i, (x, y, d) in enumerate(holes):
        if i not in out and d >= 0.9:
            out[i] = f"{'J' if d >= 1.3 else 'P'}@({x:.1f},{y:.1f})"
    return out, len(pairs)


def main(folder):
    holes, nets, size = netlist(folder)
    named, boards = names(holes)
    print(f"board {size[0]:.1f} x {size[1]:.1f} mm, {len(holes)} holes, {len(nets)} nets, {boards} XIAO footprints")
    net_of = {named[i]: k for k, net in enumerate(nets) for i in net if i in named}
    bad = []
    if boards != 3:
        bad.append(f"found {boards} XIAO footprints, not 3: names below are unreliable")
    gnd = {net_of.get(f"{b}.GND") for b in BOARDS}
    if len(gnd) != 1:
        bad.append("the three GND pins are not one net")
    for b in BOARDS:
        if net_of.get(f"{b}.5V") in (net_of.get("MAIN.3V3"), net_of.get("MAIN.GND")):
            bad.append(f"{b}.5V touches 3V3 or GND")
    signals = [f"{b}.{p}" for b in BOARDS for p in LEFT + RIGHT[3:]]
    by_net = collections.defaultdict(list)
    for s in signals:
        by_net[net_of.get(s)].append(s)
    for k, pins in by_net.items():
        if k is not None and len(pins) > 1:
            bad.append(f"signal pins joined directly: {', '.join(pins)}")
    for b in ("BT", "C5"):
        k = net_of.get(f"{b}.3V3")
        if k is not None and len([i for i in nets[k] if i in named]) > 1:
            bad.append(f"{b}.3V3 is wired to something")
        if net_of.get(f"{b}.5V") == net_of.get("MAIN.5V"):
            bad.append(f"{b}.5V is wired straight to MAIN.5V (no diode)")
    rows = []
    for k, net in enumerate(nets):
        pins = sorted(named[i] for i in net if i in named)
        vias = sum(1 for i in net if holes[i][2] < 0.9)
        if len(pins) > 1:
            rows.append((pins, vias))
    print("\nnets with 2+ pads (vias are stitching or layer changes):")
    for pins, vias in sorted(rows, key=lambda r: (-len(r[0]), r[0])):
        print(f"  {len(pins):2d} pads{f', {vias} vias' if vias else ''}: {', '.join(pins)}")
    unused = sorted(n for n, k in net_of.items() if "." in n and len([i for i in nets[k] if i in named]) == 1)
    print("\nXIAO pins wired to nothing:", ", ".join(unused) or "none")
    print()
    for b in bad:
        print("FAIL:", b)
    print("all checks passed" if not bad else f"{len(bad)} check(s) failed")
    return 1 if bad else 0


if __name__ == "__main__":
    if len(sys.argv) != 2 or not os.path.isdir(sys.argv[1]):
        sys.exit(__doc__)
    sys.exit(main(sys.argv[1]))
