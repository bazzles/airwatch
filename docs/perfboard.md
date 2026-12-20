# Perfboard build: three XIAO boards side by side

![Perfboard layout: top view and underside view](perfboard.svg)

One perfboard carries all three boards; the layout uses 28 x 20 holes (about 71 x 51 mm). Each XIAO plugs into female
headers, so any board can be pulled out. The parts you have today (GPS,
screen, LED, buzzer, button) plug into five small connectors along the bottom.
The main board keeps exactly the pins it uses now, so this board runs today's
firmware as soon as it's built; the two new boards just sit idle until their
firmware and the link between the boards are written.

| Board | Job |
|---|---|
| XIAO ESP32-S3 (your current board), middle | main board: 2.4 GHz Wi-Fi, GPS, screen, alerts, logs, uploads |
| XIAO ESP32-S3 (new), left | Bluetooth |
| XIAO ESP32-C5 (new), right | 5 GHz Wi-Fi |

## What you need

- 1 x double-sided perfboard, 2.54 mm pitch, at least 28 x 20 holes. The common
  7 x 9 cm board (30 x 24 holes) fits with room to spare: turn it so the long side runs
  left to right, use the top-left 28 x 20 holes, and trim the rest off (score both sides
  along a row of holes and snap it, or cut it with a fine saw) if the case needs it
- 6 x 7-pin female headers, 2.54 mm (two per XIAO; or cut them from a 40-pin strip)
- Header pins on all three XIAOs. The "pre-soldered" versions come with them. If wires
  are soldered straight onto your current board, unsolder them and fit pins.
- JST-XH 2.5 mm right-angle or straight PCB headers: 2 x 2-pin, 2 x 3-pin, 1 x 4-pin,
  plus matching pre-crimped JST-XH leads for the GPS, screen, LED, buzzer and button
- Bare tinned copper wire for the two rails (about 22 AWG, 15 cm)
- Insulated solid-core hookup wire, 24-26 AWG, several colours
- A multimeter with a beep (continuity) mode

## Steps

1. **Headers.** Push the female headers onto the XIAOs' pins, set the XIAOs on the
   board where the top view shows them (USB-C toward the top edge), and solder the
   headers. Plugging the boards in first keeps the spacing exact. Then pull the XIAOs
   out until the end, so the heat doesn't reach them.
2. **Connectors.** Solder J1 to J5 on row 16, where the top view shows them, all
   facing the same way.
3. **Rails.** Turn the board over. Run the bare wire along row 11 from column 2 to 28
   (5 V) and along row 12 (GND), soldering it down every few holes. The two must not
   touch.
4. **Wires 1 to 24.** Use the underside view: each wire goes between the two holes
   with the same number. Run it any way you like; crossing other wires (and crossing
   a rail, with insulated wire) is fine. Never run a wire over a pin.
5. **Check before power** (meter on beep):
   - each wire: its two ends beep;
   - the 5V rail and the GND rail do **not** beep;
   - J2 3V3 and the GND rail do **not** beep, and nor do J2 3V3 and the 5V rail;
   - neighbouring header pins don't beep (no solder bridges).
6. **First power.** Plug in only the main board and power it by USB. The 5V rail should
   read about 5 V, and J2's 3V3 pin about 3.3 V. Then unplug, add the other two boards,
   and power up again.
7. **Plug in the parts:** GPS into J1, screen into J2, LED into J3, buzzer into J4 and
   button into J5.
8. **Antennas.** Each board's antenna connector gets a short pigtail to an SMA socket in
   the case. The **dual-band** antenna (5.15-5.85 GHz) goes to the C5.

## Wire list

| # | From | To | Hole (col,row) | Hole (col,row) | Note |
|---|---|---|---|---|---|
| | **Power** | | | | |
| 1 | Bluetooth 5V | 5V rail | 9,3 | 10,11 |  |
| 2 | Bluetooth GND | GND rail | 9,4 | 11,12 |  |
| 3 | Main 5V | 5V rail | 18,3 | 19,11 |  |
| 4 | Main GND | GND rail | 18,4 | 20,12 |  |
| 5 | 5 GHz 5V | 5V rail | 27,3 | 28,11 |  |
| 6 | 5 GHz GND | GND rail | 27,4 | 26,12 |  |
| | **Board links** | | | | |
| 7 | Main D8 | 5 GHz D7 | 18,8 | 27,9 | 5 GHz board D7 (main talks to it) |
| 8 | 5 GHz D6 | Main D9 | 21,9 | 18,7 | main D9 (it talks to main) |
| 9 | Main D0 | Bluetooth D7 | 12,3 | 9,9 | Bluetooth board D7 (main talks to it) |
| 10 | Bluetooth D6 | Main D10 | 3,9 | 18,6 | main D10 (it talks to main) |
| | **Parts** | | | | |
| 11 | Main D1 | J5 SW | 12,4 | 2,16 |  |
| 12 | Main D2 | J4 + | 12,5 | 5,16 |  |
| 13 | Main D3 | J3 DIN | 12,6 | 8,16 |  |
| 14 | Main D4 | J2 SDA | 12,7 | 13,16 |  |
| 15 | Main D5 | J2 SCL | 12,8 | 14,16 |  |
| 16 | Main D7 | J1 TX | 18,9 | 22,16 |  |
| 17 | Main 3V3 | J2 3V3 | 18,5 | 15,16 |  |
| 18 | J2 3V3 | J1 3V3 | 15,16 | 23,16 | J1 GPS 3V3 (second wire on that pin) |
| 19 | J3 5V | 5V rail | 9,16 | 9,11 | 5V rail (crosses the GND rail) |
| | **Ground hops** | | | | |
| 20 | J5 GND | GND rail | 3,16 | 3,12 |  |
| 21 | J4 - | GND rail | 6,16 | 6,12 |  |
| 22 | J3 GND | GND rail | 10,16 | 10,12 |  |
| 23 | J2 GND | GND rail | 16,16 | 16,12 |  |
| 24 | J1 GND | GND rail | 24,16 | 24,12 |  |

Every header pin has exactly one wire. J2's 3V3 pin has two (17 and 18), which is fine
on a connector pin.

## Rules

- Power the whole thing through the **main board's** USB-C only. Before you plug a
  computer into **any** of the three boards, unplug the car cable, so two 5 V supplies
  never meet.
- Never join the three boards' 3V3 pins; each makes its own 3.3 V from the 5 V rail.
- The links (wires 7 to 10) cross over: one board's D6 sends to the other board's
  receiving pin. That is intended.

The diagram and the wire list come from `perfboard_gen.py` (`python3 docs/perfboard_gen.py docs`).
