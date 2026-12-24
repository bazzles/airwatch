# Printed circuit board: three-board build, rev B

A two-layer board that replaces the perfboard in
[docs/perfboard.md](../docs/perfboard.md): the same three XIAO boards, parts
and connectors, on the same hole grid and in the same 90 x 70 mm outline, so it
fits the three-board case (`case/airwatch3_case.scad`), which is a draft too.
**Not ordered or built yet**: everything below comes from reading the Gerbers.

![Top side](airwatch3_rev_b/top.png)

| File | What |
|---|---|
| `airwatch3_rev_b/airwatch3_rev_b_gerbers.zip` | upload this to the board maker |
| `airwatch3_rev_b/gerbers/` | the same 8 files unpacked: copper, solder mask and silkscreen top and bottom (`GTL GTS GTO GBL GBS GBO`), outline (`GKO`), drills (`DRL`) |
| `airwatch3_rev_b/top.png`, `bottom_seen_from_below.png` | the silkscreen of each side |
| `check_netlist.py` | reads Gerbers, prints which holes the copper joins, and checks the rules below |

The Gerbers were written by a generator script (`pcb_gen.py`, named in their
headers) that is not in this repository. Gerbers are its output, so to change
the board, add that script or redraw it in a PCB editor.

## The board

- **Size and outline:** 90 x 70 mm with rounded corners: the 7 x 9 cm
  perfboard's size. Every part sits on the perfboard's 2.54 mm grid in the same
  place, so the case's USB and connector openings line up.
- **Layers:** two, both with a ground fill joined by 152 vias. All holes are
  plated, through-hole parts only, with no paste layer and no mounting holes:
  it slides into the case's slots like the perfboard.
- **Sizes:** traces 0.3 to 2.0 mm (power 1.5 to 2.0 mm). XIAO and part holes
  are 1.0 mm in 1.6 mm pads, connector holes 1.4 mm in 2.6 mm pads, vias
  0.4 mm in 0.8 mm. These are within any cheap board maker's limits, and the
  vias are covered by solder mask.
- **Thickness: order it 1.2 mm thick, not the usual 1.6 mm.** The case's slot
  is 1.6 mm tall, made for the 1.35 mm perfboard, so a 1.6 mm board would have
  no clearance to slide in. The other choice is to raise `slot_t` in the case.

## What connects to what

Checked with `check_netlist.py` (46 nets, no shorts between them), against the
firmware's pins (`airwatch_v2.ino`, `airwatch_bt.ino`, `airwatch_c5.ino`):

| From | Through | To | Firmware |
|---|---|---|---|
| Main D0 | R4 470 | Bluetooth D7 | link, main to Bluetooth board |
| Bluetooth D6 | R5 470 | Main D10 | link, Bluetooth board to main |
| Main D8 | R2 470 | 5 GHz D7 | link, main to 5 GHz board |
| 5 GHz D6 | R3 470 | Main D9 | link, 5 GHz board to main |
| Main D1 | | J5 SW (J5 GND beside it) | mark button, to ground |
| Main D2 | R6 1k, Q1 (R7 10k base to ground) | J4 -, J4 + on 5V, D3 across it | buzzer |
| Main D3 | R1 330 | J3 DIN | LED data |
| 5V | D4 | J3 5V | LED power |
| Main D4 / D5 | | J2 SDA / SCL | screen |
| Main 3V3 | | J2 3V3, G1 VCC (C5 and C6 beside them) | screen and GPS power |
| G1 TX | | Main D7 | GPS data in |
| Main 5V | D1 / D2 | Bluetooth 5V / 5 GHz 5V | helpers' power |
| 5V to GND | C1 470 µF; C2, C3, C4 at each XIAO | | power |

The three GND pins are one net. G1 RX and PPS, main D6, the helpers' 3V3 pins
and their unused pins connect to nothing, as the firmware expects.

## Compared with the perfboard

- **Series resistors on the four link wires (470 Ω) and the LED data (330 Ω):**
  these damp ringing on the 2 Mbaud link and protect the pins. The firmware is
  unchanged.
- **Power to the helpers through D1 / D2:** a helper on its own USB cable for
  flashing powers only itself. The silkscreen says to power the build through
  the main board's USB.
- **The LED's 5V through D4:** about 4.3 V, so the 3.3 V data line is high
  enough for the LED.
- **The buzzer on 5V through a transistor (Q1), with D3 against voltage
  spikes:** louder than straight from the pin. The firmware drives it the same
  way (high = on).
- **Bulk and per-board capacitors:** C1 is the 470 µF the perfboard notes
  recommend against brownouts.

## Before ordering or building

- **Q1's pins are E, B, C**, left to right as you look at its flat face (the
  silkscreen's straight side, towards R6). The emitter goes to ground. A 2N3904 or 2N2222A in TO-92 fits. A BC547 is
  C-B-E and would go in backwards.
- **The diode types aren't printed.** A Schottky (1N5817/1N5819) suits D1 and D2,
  so the helpers lose only ~0.3 V. D4 must be an ordinary silicon diode
  (1N4001 or 1N4148), because its 0.7 V drop is the point. D3 can be a 1N4148.
  These are suggestions: the files don't name parts, and there is no parts list.
- **Build order:** R1–R5 and C2–C4 sit under the XIAO boards. Solder them first,
  flat against the board, before the XIAOs' headers.
- **Check a new revision before ordering:**

  ```bash
  pip install gerbonara cairosvg numpy scipy pillow
  ```

  ```bash
  python3 pcb/check_netlist.py pcb/airwatch3_rev_b/gerbers
  ```

  It fails if the grounds aren't joined, 5V touches 3V3 or ground, two XIAO
  signal pins are joined directly, a helper's 3V3 is wired up, or a helper's 5V
  bypasses its diode. Then compare the printed nets with the table above.
