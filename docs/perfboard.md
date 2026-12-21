# Perfboard build: three XIAO boards side by side

![Perfboard layout: top view and underside view with every wire](perfboard.svg)

One 7 x 9 cm perfboard carries all three boards, used whole (31 x 26 holes, no trimming).
Each XIAO plugs into female headers, and so does the GPS module (G1), so any of them can be
pulled out. The screen, LED, buzzer and button wires go into screw terminals near the
front edge, close to where those parts sit in the case.
The main board keeps exactly the pins it uses now. The two new boards run their own
firmware (`airwatch_bt/`, `airwatch_c5/`: main README, Three-board firmware) and send
what they hear to the main board over the link wires.

| Board | Job |
|---|---|
| XIAO ESP32-S3 (your current board), middle | main board: 2.4 GHz Wi-Fi, GPS, screen, alerts, logs, uploads |
| XIAO ESP32-S3, C3 or C6 (any of them: same pins, same wires), left | Bluetooth |
| XIAO ESP32-C5 (new), right | 5 GHz Wi-Fi |

How to read the pictures: holes are given as **column,row**, counted on the board itself.
Columns 1-31 run left to right and rows 1-26 run from the back edge (USB-C side) to the
front edge, as seen from the top. **Columns 1 and 31 and rows 1 and 26 stay empty** (grey
in the pictures): nothing goes in them (the case's bottom screw posts sit under columns 1
and 31). Your board is the same on every side, so any long edge
can be the back.
Every picture has the numbers printed on all four sides. The underside pictures are
**mirrored** (column 1 is on the right), because that is how the board looks when you turn
it over to solder.

## What you need

- A perfboard kit with 7 x 9 cm double-sided boards and 2.54 mm female header strips. The
  Sunxeke 82-piece kit (5 sizes including 70 x 90 mm, tin-plated, with 8 x 40-pin
  female, 8 x 40-pin male and 8 x right-angle male strips, 8 x 2-way and 6 x 3-way 5.08 mm
  screw terminals) has everything on this list except C1, the wire and the meter. Its
  70 x 90 board measures 90.1 x 70.1 mm and 1.35 mm thick (not the 1.6 mm listed), with
  31 x 26 holes; the case is made for exactly that.
- Female headers, cut from the 40-pin strips: **six 7-pin** pieces (two per XIAO) and
  **one 5-pin** piece (G1, the GPS). Cutting through a position wastes it, so a 7-pin piece
  takes 8 positions: pull the 8th pin out with pliers, cut through its empty slot with flush
  cutters, then sand the cut end flat. One 40-pin strip makes four 7-pin pieces; two
  strips are plenty.
- Header pins on all three XIAOs (the "pre-soldered" versions come with them) and on the
  GPS module (yours already has its 5 pins, pointing up from the side with the parts).
- Screw terminals from the kit (5.08 mm pitch: their pins go in every second hole;
  5.08 mm wide per way, 7 deep, 10 tall). The LED's and the button's sit side by side on
  row 24 and touch: **slide them together by their dovetails before soldering** (as for
  J2's two blocks), or trim the facing dovetail so they sit flat. The buzzer's is on the
  same row on the right; the screen's on row 15, which leaves its wires room to bend:
  - J3, LED: one 3-way (DIN, 5V, GND);
  - J5, button: one 2-way (SW, GND);
  - J4, buzzer: one 2-way (+, -);
  - J2, screen: two 2-way blocks slid together into one 4-way (GND, 3V3, SCL, SDA: the
    0.96" screen's own pin order, so its four jumper wires run straight across). If your
    screen's pins are in a different order, just put each wire under the matching label.
- For the screen: four female jumper wires on its pins, the other ends cut, stripped and
  screwed into J2.
- C1: one 470 uF electrolytic capacitor, 10 V or 16 V, 6.3 or 8 mm across. It steadies
  the 5 V rail when the three boards' radios draw current at once (the "power dipped" cure
  in the main README). Its striped leg is minus.
- Bare tinned copper wire for the two rails: 22 AWG, 2 x 75 mm.
- Insulated solid-core hookup wire, 24-26 AWG, about 1.5 m in several colours (the 24
  wires add up to about 1.15 m).
- Flush cutters, wire strippers, masking tape, and a multimeter with a beep (continuity) mode.

## The GPS module and G1

The GPS module goes in **upside down**: its pins point down into G1 (row 17, columns 20 to
24), its metal RF shield faces up, and its board reaches back over rows 11 to 16, under
the middle antenna. The GPS antenna's pocket is at the back of the roof, just above it, so
the antenna's lead to the module's U.FL socket is only about 2 cm. It sits on the same
8.5 mm headers as the XIAOs, so nothing under it touches the perfboard. Plug the
antenna's U.FL lead into the module before you plug the module in.

**The pin order matches the GOOUUU ATGM336H board** (the black "GPS+BD" one with the
labels VCC, GND, TX, RX, PPS printed beside its pins on the shield side, PPS on the square
pad). Its pins stick out of the parts side, so plugged in, the shield and its labels face
up, and with the pin row at the front they read VCC, GND, TX, RX, PPS from left to right:
the same as G1. For a different module, or one whose pins were soldered the other way
(sticking out of the shield side), the order flips: edit `GPS_PINS` at the top of
`perfboard_gen.py` and run it again (or ask Claude to), and the pictures, routes and table
all follow. Only VCC, GND and TX are wired; RX and PPS stay unconnected, like today.

## Steps

### 1. Headers and connectors (top side)

![Step 1](steps/step-1.svg)

Push the female headers onto each XIAO's pins, set the XIAO on the board where the
picture shows it (USB-C toward the back edge) and tape it down. Plugging the boards in
first keeps the spacing exact. Put the 5-pin G1 on row 17 and the screw terminals where
the picture shows them, wire entries toward the front edge. Push C1's legs through
column 6, rows 10 (+) and 11 (minus, the striped side), then bend the body over so it lies
flat along the rails to the right; it gets soldered with the rails in step 3. If the
terminals' pins are a tight fit in the holes, don't force them: open the two holes a
little with a 1.2 mm drill bit.

### 2. Solder them (underside)

![Step 2](steps/step-2.svg)

Turn the board over. Solder one pin at each end of every header first, check that it
still sits flat, then do the rest. Pull the XIAOs out once the headers are soldered and
keep them out until the end, so the heat doesn't reach them. Trim the pins to about 1 mm.

### 3. The two rails (underside)

![Step 3](steps/step-3.svg)

Bare wire along row 10 (5 V) and row 11 (GND), columns 3 to 29, soldered at the holes
marked. Column 6 is where C1's legs come through: solder each leg to its rail there.
With the meter on beep, the two rails must **not** beep against each other (with C1 in,
the meter may chirp once while the capacitor charges, then go quiet: that is fine).

### 4. Power wires 1 to 6

![Step 4](steps/step-4.svg)

### 5. Board links, wires 7 to 10

![Step 5](steps/step-5.svg)

### 6. Part wires 11 to 19

![Step 6](steps/step-6.svg)

### 7. Ground hops, wires 20 to 24

![Step 7](steps/step-7.svg)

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
- C1's striped leg is on the GND rail (row 11);
- neighbouring pins don't beep (no solder bridges).

### 9. First power and the parts

Plug in only the main board and power it by USB. The 5V rail should read about 5 V, and
J2's 3V3 pin about 3.3 V. Unplug, add the GPS module, the screen (J2), LED (J3), buzzer
(J4) and button (J5), power up again and check that the GPS gets a fix. Then add the
other two XIAOs.

### 10. Into the case

The board slides in from the back like a drawer, and the terminals' screws face up, so
every wire from the case (screen, LED, buzzer, button) is screwed in **with the board
pulled out behind the case**, then the board slides home. Give those wires about 10 cm
(the board's terminals sit 2 to 7 cm behind the front wall once it is in, and they have to
reach out past the back opening while you screw them). The spare length folds into the
empty space at the front corners as the board goes in. In order:

1. Screen first, with the case empty: four M2 x 4 mm self-tapping screws from behind,
   through its corner holes into the posts on the inside of the front wall (a long
   screwdriver, at least 80 mm, through the back opening). Jumper wires onto its pins.
2. Antennas' bulkheads in the roof, LED and buzzer into their rings, button into its seat.
   GPS antenna into its pocket at the back of the roof, from outside, its lead fed down
   through the hole in the pocket's floor into the case.
3. With the board fully behind the case, **without the GPS module on G1**: screw in the
   screen, LED, buzzer and button wires.
   Dress the screen's four wires sideways or up right behind their jumper sockets
   (or solder them straight to the screen's pins, with heat-shrink, instead of using
   sockets), and the LED's wires down and toward the front-left corner: both pass
   close to other parts as the board goes in.
4. Slide the board in until about 5 cm still sticks out of the back: the three XIAOs and
   G1 are then outside the case. Plug the GPS antenna's lead into the module (its socket
   is underneath once the module is upside down, so it can't be reached later), push the
   module onto G1, then plug the three pigtails into the XIAOs: left bulkhead to the
   Bluetooth board, middle bulkhead (the dual-band antenna) to the C5 on the right, right
   bulkhead to the main board in the middle (the two 2.4 GHz antennas sit as far apart as
   the roof allows, so those two pigtails cross).
5. Slide the board home, folding the pigtails' spare length over the XIAOs (there is
   15 mm of room above them); then the lid.

Each board's antenna connector gets a pigtail to an RP-SMA bulkhead in the roof:
**10 to 15 cm** long, so it reaches the XIAO while the board is still 5 cm out (step 4);
thin coax (RG1.13 or RG178) folds away most easily. The GPS antenna's lead needs about
6 cm for the same step. The **dual-band** antenna (5.15-5.85 GHz) goes to the C5.

## Wire list

The cut length includes 3 mm stripped at each end and a little slack.

<!-- wires -->
| # | From | Hole | To | Hole | Cut | Note |
|---|---|---|---|---|---|---|
| | **Power** | | | | | |
| 1 | Bluetooth 5V | 10,2 | 5V rail | 8,10 | 40 mm |  |
| 2 | Bluetooth GND | 10,3 | GND rail | 9,11 | 35 mm |  |
| 3 | Main 5V | 19,2 | 5V rail | 21,10 | 40 mm |  |
| 4 | Main GND | 19,3 | GND rail | 23,11 | 45 mm | passes over the unused 5 GHz D1 pin |
| 5 | 5 GHz 5V | 28,2 | 5V rail | 29,10 | 35 mm |  |
| 6 | 5 GHz GND | 28,3 | GND rail | 27,11 | 35 mm |  |
| | **Board links** | | | | | |
| 7 | Main D8 | 19,7 | 5 GHz D7 | 28,8 | 40 mm | main talks to the 5 GHz board; passes over the unused 5 GHz D5 pin |
| 8 | 5 GHz D6 | 22,8 | Main D9 | 19,6 | 25 mm | the 5 GHz board talks to main |
| 9 | Main D0 | 13,2 | Bluetooth D7 | 10,8 | 35 mm | main talks to the Bluetooth board |
| 10 | Bluetooth D6 | 4,8 | Main D10 | 19,5 | 65 mm | the Bluetooth board talks to main |
| | **Parts** | | | | | |
| 11 | Main D1 | 13,3 | J5 SW | 8,24 | 80 mm | button |
| 12 | Main D2 | 13,4 | J4 + | 23,24 | 90 mm | buzzer |
| 13 | Main D3 | 13,5 | J3 DIN | 2,24 | 90 mm | LED data; passes over the unused Bluetooth D10 pin; passes over the unused Bluetooth D3 pin |
| 14 | Main D4 | 13,6 | J2 SDA | 18,15 | 50 mm | screen |
| 15 | Main D5 | 13,7 | J2 SCL | 16,15 | 40 mm | screen |
| 16 | Main D7 | 19,8 | G1 TX | 22,17 | 45 mm | GPS data into the main board |
| 17 | Main 3V3 | 19,4 | J2 3V3 | 14,15 | 60 mm | screen power |
| 18 | J2 3V3 | 14,15 | G1 VCC | 20,17 | 35 mm | GPS power (second wire on J2 3V3) |
| 19 | J3 5V | 4,24 | 5V rail | 4,10 | 50 mm | LED power (crosses the GND rail) |
| | **Ground hops** | | | | | |
| 20 | J5 GND | 10,24 | GND rail | 10,11 | 50 mm |  |
| 21 | J4 - | 25,24 | GND rail | 25,11 | 50 mm |  |
| 22 | J3 GND | 6,24 | GND rail | 5,11 | 50 mm |  |
| 23 | J2 GND | 12,15 | GND rail | 12,11 | 25 mm |  |
| 24 | G1 GND | 21,17 | GND rail | 21,11 | 30 mm |  |
<!-- /wires -->

Every XIAO pin has at most one wire. J2's 3V3 pin has two (17 and 18), which is fine on a
connector pin.

## Rules

- Power the whole thing through the **main board's** USB-C only. Before you plug a
  computer into **any** of the three boards, unplug the car cable, so two 5 V supplies
  never meet.
- A computer plugged into any one board powers all three, plus the GPS, screen, LED
  and C1, from one computer port: more than some ports give (500 mA), so flashing can
  fail or the board can brown out. Do the first flash of each new board **loose, before
  it goes in its headers**. After that the main board updates them over the wires; if
  you ever need USB again, pull the other two boards out of their headers first.
- Never join the three boards' 3V3 pins; each makes its own 3.3 V from the 5 V rail.
- The links (wires 7 to 10) cross over: one board's D6 sends to the other board's
  receiving pin. That is intended.

The pictures, the routes and the wire list come from `perfboard_gen.py`
(`python3 docs/perfboard_gen.py docs`). It routes each wire on the hole grid so that
none runs over a soldered joint or along a rail, and keeps the shortest layout it finds.
