# Perfboard build: three XIAO boards side by side

![Perfboard layout: top view and underside view with every wire](perfboard.svg)

One 7 x 9 cm perfboard carries all three boards, used whole (30 x 24 holes, no trimming).
Each XIAO plugs into female headers, and so does the GPS module (G1), so any of them can be
pulled out. The screen, LED, buzzer and button plug into four small connectors on row 14.
The main board keeps exactly the pins it uses now, so this board runs today's firmware as
soon as it's built; the two new boards just sit idle until their firmware and the link
between the boards are written.

| Board | Job |
|---|---|
| XIAO ESP32-S3 (your current board), middle | main board: 2.4 GHz Wi-Fi, GPS, screen, alerts, logs, uploads |
| XIAO ESP32-S3 (new), left | Bluetooth |
| XIAO ESP32-C5 (new), right | 5 GHz Wi-Fi |

How to read the pictures: holes are given as **column,row**. Columns 1-30 run left to right
and rows 1-24 run from the back edge (USB-C side) to the front edge, as seen from the top.
Every picture has the numbers printed on all four sides. The underside pictures are
**mirrored** (column 1 is on the right), because that is how the board looks when you turn
it over to solder.

## What you need

- A perfboard kit with 7 x 9 cm double-sided boards and 2.54 mm female header strips. The
  Sunxeke 82-piece kit (5 sizes including 70 x 90 mm, FR4 1.6 mm, tin-plated, with 8 x 40-pin
  female, 8 x 40-pin male and 8 x right-angle male strips) has everything on this list
  except the JST connectors, the wire and the meter. When it arrives, count the holes on the
  70 x 90 board: it should be 30 x 24.
- Female headers, cut from the 40-pin strips: **six 7-pin** pieces (two per XIAO) and
  **one 5-pin** piece (G1, the GPS). Cutting through a position wastes it, so a 7-pin piece
  takes 8 positions: pull the 8th pin out with pliers, cut through its empty slot with flush
  cutters, then sand the cut end flat. One 40-pin strip makes four 7-pin pieces; two
  strips are plenty.
- Header pins on all three XIAOs (the "pre-soldered" versions come with them) and on the
  GPS module (yours already has its 5 pins, pointing up from the side with the parts).
- JST-XH 2.5 mm PCB headers: 2 x 2-pin, 1 x 3-pin, 1 x 4-pin, plus matching pre-crimped
  JST-XH leads for the screen, LED, buzzer and button. (The GPS no longer needs one.)
- Bare tinned copper wire for the two rails: 22 AWG, 2 x 75 mm.
- Insulated solid-core hookup wire, 24-26 AWG, about 1.2 m in several colours (the 24
  wires add up to about 1 m).
- Flush cutters, wire strippers, masking tape, and a multimeter with a beep (continuity) mode.

## The GPS module and G1

The GPS module goes in **upside down**: its pins point down into G1 (row 22, columns 19 to
23), its metal RF shield faces up, and its board reaches back over rows 16 to 21. It sits
on the same 8.5 mm headers as the XIAOs, so nothing under it touches the perfboard. Plug the
antenna's U.FL lead into the module before you plug the module in.

**Check the pin order before you solder anything.** G1 is drawn as VCC, GND, TX, RX, PPS,
left to right in the top view. To compare it with your module, hold the module face up
(labels readable, pins pointing up) with its pins along the edge **away from you**: the
labels must read VCC, GND, TX, RX, PPS from left to right. If yours reads differently, edit
`GPS_PINS` at the top of `perfboard_gen.py` to match and run it again (or ask Claude to):
the pictures, routes and table all follow. Only VCC, GND and TX are wired; RX and PPS stay
unconnected, like today.

## Steps

### 1. Headers and connectors (top side)

![Step 1](build/step-1.svg)

Push the female headers onto each XIAO's pins, set the XIAO on the board where the
picture shows it (USB-C toward the back edge) and tape it down. Plugging the boards in
first keeps the spacing exact. Put the 5-pin G1 on row 22 and the four JST headers on
row 14, open side toward the front edge.

### 2. Solder them (underside)

![Step 2](build/step-2.svg)

Turn the board over. Solder one pin at each end of every header first, check that it
still sits flat, then do the rest. Pull the XIAOs out once the headers are soldered and
keep them out until the end, so the heat doesn't reach them. Trim the pins to about 1 mm.

### 3. The two rails (underside)

![Step 3](build/step-3.svg)

Bare wire along row 9 (5 V) and row 10 (GND), columns 2 to 28, soldered at the holes
marked. With the meter on beep, the two rails must **not** beep against each other.

### 4. Power wires 1 to 6

![Step 4](build/step-4.svg)

### 5. Board links, wires 7 to 10

![Step 5](build/step-5.svg)

### 6. Part wires 11 to 19

![Step 6](build/step-6.svg)

### 7. Ground hops, wires 20 to 24

![Step 7](build/step-7.svg)

For every wire in steps 4 to 7: cut it to the length in the table, strip 3 mm at each
end, and bend it along the path in the picture (each path runs along the rows and columns
of holes, so you can count it). Lay each bare end flat against its pin (or the rail) and
solder it there. Insulated wire may cross other wires and the rails. Where a path passes
over a pin, it is a pin with no wire of its own; just keep the iron away from the insulation.

### 8. Check before power (meter on beep)

- each wire: its two ends beep;
- the 5V rail and the GND rail do **not** beep;
- J2 3V3 and the GND rail do **not** beep, and nor do J2 3V3 and the 5V rail;
- G1 VCC beeps to J2 3V3, G1 GND beeps to the GND rail, G1 TX beeps to the main board's D7;
- neighbouring pins don't beep (no solder bridges).

### 9. First power and the parts

Plug in only the main board and power it by USB. The 5V rail should read about 5 V, and
J2's 3V3 pin about 3.3 V. Unplug, add the GPS module, the screen (J2), LED (J3), buzzer
(J4) and button (J5), power up again and check that the GPS gets a fix. Then add the
other two XIAOs.

Each board's antenna connector gets a short pigtail to an SMA socket in the case. The
**dual-band** antenna (5.15-5.85 GHz) goes to the C5.

## Wire list

The cut length includes 3 mm stripped at each end and a little slack.

<!-- wires -->
| # | From | Hole | To | Hole | Cut | Note |
|---|---|---|---|---|---|---|
| | **Power** | | | | | |
| 1 | Bluetooth 5V | 9,1 | 5V rail | 4,9 | 50 mm |  |
| 2 | Bluetooth GND | 9,2 | GND rail | 7,10 | 40 mm |  |
| 3 | Main 5V | 18,1 | 5V rail | 17,9 | 35 mm |  |
| 4 | Main GND | 18,2 | GND rail | 19,10 | 35 mm |  |
| 5 | 5 GHz 5V | 27,1 | 5V rail | 28,9 | 35 mm |  |
| 6 | 5 GHz GND | 27,2 | GND rail | 26,10 | 35 mm |  |
| | **Board links** | | | | | |
| 7 | Main D8 | 18,6 | 5 GHz D7 | 27,7 | 40 mm | main talks to the 5 GHz board; passes over the unused 5 GHz D5 pin |
| 8 | 5 GHz D6 | 21,7 | Main D9 | 18,5 | 25 mm | the 5 GHz board talks to main |
| 9 | Main D0 | 12,1 | Bluetooth D7 | 9,7 | 35 mm | main talks to the Bluetooth board |
| 10 | Bluetooth D6 | 3,7 | Main D10 | 18,4 | 65 mm | the Bluetooth board talks to main |
| | **Parts** | | | | | |
| 11 | Main D1 | 12,2 | J5 SW | 2,14 | 75 mm | button |
| 12 | Main D2 | 12,3 | J4 + | 5,14 | 60 mm | buzzer; passes over the unused Bluetooth 3V3 pin |
| 13 | Main D3 | 12,4 | J3 DIN | 8,14 | 50 mm | LED data; passes over the unused Bluetooth D10 pin |
| 14 | Main D4 | 12,5 | J2 SDA | 13,14 | 40 mm | screen |
| 15 | Main D5 | 12,6 | J2 SCL | 14,14 | 40 mm | screen |
| 16 | Main D7 | 18,7 | G1 TX | 21,22 | 60 mm | GPS data into the main board |
| 17 | Main 3V3 | 18,3 | J2 3V3 | 15,14 | 50 mm | screen power |
| 18 | J2 3V3 | 15,14 | G1 VCC | 19,22 | 45 mm | GPS power (second wire on J2 3V3) |
| 19 | J3 5V | 9,14 | 5V rail | 9,9 | 25 mm | LED power (crosses the GND rail) |
| | **Ground hops** | | | | | |
| 20 | J5 GND | 3,14 | GND rail | 3,10 | 25 mm |  |
| 21 | J4 - | 6,14 | GND rail | 6,10 | 25 mm |  |
| 22 | J3 GND | 10,14 | GND rail | 10,10 | 25 mm |  |
| 23 | J2 GND | 16,14 | GND rail | 16,10 | 25 mm |  |
| 24 | G1 GND | 20,22 | GND rail | 20,10 | 45 mm |  |
<!-- /wires -->

Every XIAO pin has at most one wire. J2's 3V3 pin has two (17 and 18), which is fine on a
connector pin.

## Rules

- Power the whole thing through the **main board's** USB-C only. Before you plug a
  computer into **any** of the three boards, unplug the car cable, so two 5 V supplies
  never meet.
- Never join the three boards' 3V3 pins; each makes its own 3.3 V from the 5 V rail.
- The links (wires 7 to 10) cross over: one board's D6 sends to the other board's
  receiving pin. That is intended.

The pictures, the routes and the wire list come from `perfboard_gen.py`
(`python3 docs/perfboard_gen.py docs`). It routes each wire on the hole grid so that
none runs over a soldered joint or along a rail, and keeps the shortest layout it finds.
