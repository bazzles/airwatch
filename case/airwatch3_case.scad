// AirWatch 3-board Case v1.0 - 2-Part All-PA6-CF Print (0.16 mm, Zero Supports)
// For the three-XIAO perfboard (docs/perfboard.md): one 7 x 9 cm perfboard, used whole,
// with the Bluetooth S3, the main S3 and the 5 GHz C5 side by side on female headers.
//
// - Perfboard: slides in from the back like a drawer on side ledges (8 mm underneath for
//   the wiring), held down by side lips; the lid closes behind it
// - USB-C: the XIAOs' first pins are on the board's first row, so their ports sit at the
//   back edge - three openings in the lid (power on the main board, flashing on the others)
// - Front (driver side): 0.96" 128x64 OLED screwed on 4 x M2 (or the v4.3 0.91" C-frame:
//   oled_096 = false), 12 mm buzzer ring, WS2812B LED ring
// - Roof: the v4.3 exposed GPS ceramic antenna pocket, at the back (between the middle
//   antenna and the lid), the 6x6 button seat at the front left, and three RP-SMA bulkhead
//   holes across the width, labelled BT / 5G / MAIN
// - GPS module: plugs into its own 5-pin female header (G1) on the perfboard, upside down
//   (shield up), like the XIAOs, under the middle antenna and close to the antenna pocket,
//   so it slides in with the board
// - Lid: the three USB-C openings are labelled BT / POWER / 5G (power the middle one only)
// - Lid: 4x M3 into heat-set inserts, one in each back corner (the bottom two sit under
//   the perfboard, which slides in over them)
//
// The perfboard below is the kit's 7 x 9 cm board as measured: 90.1 x 70.1 x 1.35 mm,
// 31 x 26 holes at 2.54 mm, centred. Hole numbers are as counted on the board (column 1 at
// the left, row 1 at the back), the same as docs/perfboard.md: columns 1 and 31 and rows 1
// and 26 stay empty.
//
// Print orientations (pre-rotated):
//   part = "shell" -> front face down, zero supports (PA6-CF)
//   part = "lid"   -> outside down, zero supports (PA6-CF)
// Preview:
//   part = "assembly"

part = "assembly";

// ---------------- general ----------------
wall      = 2.0;    // side / top / bottom walls
front     = 2.0;    // driver-facing front wall
lid_t     = 4.0;    // back lid thickness: 1.9 mm of solid plastic under each M3 head (3.0 left 0.9)
fit       = 0.25;   // lid lip & buzzer clearance
corner_r  = 3.0;    // outer edge rounding
layer_h   = 0.16;   // slicer layer height (clean counterbore bridges)

// ---------------- perfboard (7 x 9 cm, 31 x 26 holes, long side left-right) ----------------
pcb_w        = 90.1;  // left-right (measured)
pcb_l        = 70.1;  // front-back (measured)
pcb_t        = 1.35;  // measured (the listing says 1.6)
pcb_clr      = 0.3;   // gap to the walls on each side
pcb_cols     = 31;
pcb_rows     = 26;
pitch        = 2.54;
pcb_margin_x = (pcb_w - (pcb_cols - 1) * pitch) / 2;  // board edge to column 1's centre (6.95)
pcb_margin_y = (pcb_l - (pcb_rows - 1) * pitch) / 2;  // board edge to row 1's centre (3.30)
// The slot the board slides into is made for a slightly bigger, thicker board, so it slides
// in and out easily (the holes and everything on the board still come from the real one).
slot_w       = 90.25;
slot_l       = 70.25;
slot_t       = 1.6;
// screw terminal block size (per way: 5 mm wide), from the kit's spec
term_w       = 5.08;         // the blocks' pitch: side by side they touch (slide them together)
term_d       = 7.0;
term_h       = 9.9;          // measured: 11.25 from the perfboard's underside
under_clr    = 8.0;   // board sits on ledges this high: the bottom lid-screw bosses (7.5) fit
                      // under its back corners, and the wiring has room underneath
ledge_w      = 2.5;   // side ledges the board slides on (under its hole-free margin)
lip_over     = 1.4;   // side lips over the board's edge (keep it from lifting)
lip_gap      = 0.3;   // above the board's top surface

// XIAO on 2.54 mm female headers (8.5 mm), first pins on row 2 (row 1 stays empty). The black
// plastic strip on the XIAO's own pins rests on top of the female header, so the XIAO's
// board sits hdr_h + pin_spacer above the perfboard. Measured with a XIAO in its headers on
// the board: 16.85 mm from the perfboard's underside to the top of the USB-C port, 15.75 to
// the top of the shield, so the stack is 11.3 (8.5 + 2.8) and the shield 2.1 tall.
hdr_h      = 8.5;
pin_spacer = 2.8;
xiao_shield_h = 2.1;
usb_h      = 3.2;           // USB-C port height above the XIAO's board
xiao_pcb_t = 1.0;
xiao_cols  = [7, 16, 25];   // centre columns: Bluetooth, main S3, 5 GHz C5 (docs/perfboard.md)
xiao_row0  = 2;             // their first pins (row 1 stays empty)
usb_open_w = 15.0;          // the ports sit 6.7 mm in from the lid's face (4 mm lid), so a plug's
usb_open_h = 10.0;          // moulding has to go in: room for most straight cables (test-fit yours)
usb_chamfer = 2.5;          // 45-degree lead-in on the outside; straight after it: 1.5 mm (the rest
                            // of the 4 mm lid; its alignment lip runs round the edge, not past the ports)
usb_labels = ["BT", "POWER", "5G"];   // debossed over the openings, outside of the lid
label_size = 3.6;
label_deep = 0.6;

// GPS module (ATGM336H, 13 x 16 mm board, 5 pins along one 13 mm edge) on G1: a 5-pin
// female header at row 16, columns 19-23; the module goes in upside down, its board
// reaching back over rows 10-15 (docs/perfboard.md)
gps_row      = 17;
gps_col_mid  = 22;
gps_brd_w    = 13.0;
gps_brd_l    = 16.0;
gps_pin_edge = 1.33;        // pin centre line to the module's near edge

// ---------------- screen ----------------
// true: 0.96" 128x64 SSD1306 module (27.3 x 27.8 mm board, 4 x M2 holes 23.5 mm apart),
// held by 4 x M2 x 4 mm self-tapping screws from behind into posts on the inside of the
// front wall (blind holes, about 2.7 mm of thread; nothing shows on the front),
// mounted upside down (pin header at the bottom, so its lead runs back over the board
// instead of into the GPS antenna trough; the firmware turns the picture round).
// false: the 0.91" 128x32 module in the v4.3 C-frame.
oled_096     = true;
o96_w        = 27.62;       // measured: along the pin header
o96_h        = 27.15;       // measured: the other way (holes 23.5 apart both ways, measured)
o96_hole     = 23.5;        // hole spacing, both ways, centred on the board
o96_pilot    = 1.6;         // M2 self-tapping pilot, blind (nothing shows on the front)
o96_skin     = 0.8;         // solid front wall left in front of each blind hole
o96_glass_t  = 1.5;
o96_pcb_t    = 1.3;
o96_stand    = o96_glass_t + 0.3;   // standoffs: the glass stays 0.3 mm off the wall
o96_stand_d  = 3.8;         // posts on the module's corner pads, clear of the glass (1.1 mm around the pilot)
o96_aa_c     = 11.65;       // centre of the lit area from the pin-header edge: the listing's
                            // drawing puts it at 12.6, its photo at 10.7; the window covers both
o96_win_w    = 24.0;        // lit area 21.74 x 10.86 (listing), plus a margin
o96_win_h    = 14.0;
o96_hdr_edge = 1.6;         // header pin centre line from that edge
o96_gap      = 0.6;         // module's lower edge above the perfboard

// Inner cavity
W = slot_w + 2 * pcb_clr;           // 90.85
lip_h = 1.5;                        // lid alignment lip depth (into the case)
D = slot_l + 2 * pcb_clr + lip_h;   // 72.35 (the board stops just short of the lid lip)
// floor to roof: 40 (outer 94.85 x 78.35 x 44 mm) with either screen: the RP-SMA bulkheads (up to 20 mm) set it
sma_below  = 20.0;          // how far a bulkhead (nut + body + pigtail) hangs below the roof (measured, at most)
// ... and at least tall enough that the RP-SMA bulkheads (sma_below, the most they hang down)
// stay 0.5 mm over the screw terminals (the middle one is right behind the screen's J2)
H = max(oled_096 ? ceil(under_clr + pcb_t + o96_gap + o96_h + 1.5) : under_clr + 28,
        ceil(under_clr + pcb_t + term_h + 0.5 + sma_below));

// ---------------- built-in exposed GPS ceramic antenna pocket (v4.3, moved to the back) ----------------
// 20 x 6 x 6.1 mm ceramic antenna; coax exits front-left (+X) notch into bottom pass-through
gant_in_w    = 6.4;          // 0.2 mm each side of the 6.0 mm antenna, ...
gant_in_l    = 20.5;
gant_h       = 6.1;
gant_proud   = 0.5;
gant_grip    = 5.8;          // ... and crush ribs 0.3 mm high that grip it (0.075 mm did not print)
gant_shelf_t = 1.4;
gant_wall    = 1.4;
gant_pass_w  = 4.5;
gant_pass_l  = 6.5;
gant_notch_w = 2.8;
gant_drop = gant_h - gant_proud - wall;
gant_nub  = max(0, (gant_in_w - gant_grip) / 2);

// ---------------- front parts (v4.3 parts and cradles) ----------------
oled_w       = 38.0;
oled_h_clr   = 12.2;
oled_frame_t = 1.6;
oled_frame_d = 3.5;
oled_win_w   = 25.0;
oled_win_h   = 7.6;
oled_cx      = W / 2 + 0.4;
oled_cz      = under_clr + 18.0;   // 0.91": its frame clears the board, its terminals and the XIAOs

buz_d      = 12.0;
buz_clr_d  = buz_d + 2 * fit;
buz_ring_h = 7.0;

led_d      = 9.5;
led_clr_d  = 10.4;
led_ring_h = 3.4;
led_hole   = 4.8;

// Roof: 6x6 2-pin tact switch & three RP-SMA bulkheads
btn_body   = 6.2;
btn_pitch  = 5.0;
btn_leg_d  = 1.4;
btn_seat_d = 0.6;
sma_hole   = 6.7;           // RP-SMA bulkhead, 1/4"-36 thread
sma_labels = ["BT", "5G", "MAIN"];   // debossed in the roof in front of each bulkhead (left to right)
sma_label_dy = 10.5;        // label centre this far in front of the bulkhead (clear of its nut / antenna base)

// Vents (side walls), two rows of three per side, both above the board: the board fills
// the case's width and nearly its depth, so the space under it is all but sealed from the
// boards on top (and nothing under it makes heat). Air comes in just above the board's
// lips, level with the XIAOs, and leaves ~20 mm higher, under the roof.
vents      = true;
vent_len   = 9.0;
vent_y     = [12, 26, 40];       // front ends of the slots (the corner bosses start at y 55.6)
vent_z_low  = 14.5;              // slot 13.25-15.75: 2 mm over the lips (top 11.2)
vent_z_high = H - 6.0;           // 34 (slot 32.75-35.25) with the 0.96" screen; follows H, so it stays
                                 // under the roof's 3 mm edge rounding (which starts at H - 1)
o96_relief  = 0.8;               // front-wall relief behind the screen's pins (wall stays 1.2 there)

// Lid: 4x M3 screws into heat-set inserts (Ruthex RX-M3x5.7)
insert_d     = 4.0;
insert_hole  = 7.5;
boss         = 7.5;          // all four the same; the bottom two clear the board's column-2 pins (1 stays empty)
boss_len     = 9.0;
screw_clear  = 3.4;
screw_head   = 6.0;
screw_head_h = 1.8;          // M3 x 8 socket-head screws (thread under the head: 2.2 + 7.5; M3 x 10 bottoms out)
lip_w        = 1.2;

$fn = 48;

// ---------------- layout (inner coords: origin = front-bottom-left) ----------------
board_x0 = pcb_clr + (slot_w - pcb_w) / 2;   // the board, centred in its slot
board_y0 = pcb_clr + (slot_l - pcb_l) / 2;   // front edge
board_y1 = board_y0 + pcb_l;                 // back edge
board_z0 = under_clr;
board_top = board_z0 + pcb_t;
function col_x(c) = board_x0 + pcb_margin_x + (c - 1) * pitch;
function row_y(r) = board_y1 - pcb_margin_y - (r - 1) * pitch;   // row 1 = back

xiao_z = board_top + hdr_h + pin_spacer;                          // XIAO board underside (20.6)
usb_z  = xiao_z + xiao_pcb_t + 1.6;                               // USB-C centre height (23.2)

o96_z0  = under_clr + pcb_t + o96_gap;                          // screen's lower (header) edge
o96_cx  = W / 2;
o96_wz  = o96_z0 + o96_aa_c;                                      // window centre height (21.85)
o96_holes = [for (sx = [-1, 1], sz = [-1, 1]) [o96_cx + sx * o96_hole / 2, o96_z0 + o96_h / 2 + sz * o96_hole / 2]];
front_z = oled_096 ? o96_wz : oled_cz;                            // buzzer and LED in line with the window
// LED front left, buzzer front right (next to their connectors on the perfboard)
led_c   = [13.0, front_z];
buz_c   = [W - 12.0, front_z];   // 12 from the right: its ring clears the buzzer terminal J4 (cols 23 / 25)
gant_x0 = (W - gant_in_w) / 2;
// GPS antenna pocket at the back of the roof: its sloped front starts just behind the middle
// antenna's bulkhead nut (y 42.6) and its back wall ends just short of the lid's lip (y 70.6)
gant_y0 = smas_y_back() + 0.6 + (gant_h - gant_proud - wall + gant_shelf_t);
// Button: on the roof toward the left side (as seen from the front), in front of the left
// antenna, level with the GPS antenna. button2 = true adds a seat in the mirror spot on
// the right (no firmware for it yet).
button2 = false;
btn_c   = [15.0, 19.0];
btns    = button2 ? [btn_c, [W - btn_c[0], btn_c[1]]] : [btn_c];
function smas_y_back() = 38.0 + 9.2 / 2;                         // back of the middle bulkhead's nut
// Antennas: the two 2.4 GHz radios (Bluetooth S3, main S3) on the outer holes, as far
// apart as the roof allows; the 5 GHz C5 in the middle. Clear of the XIAOs behind them.
sma_y   = 38.0;
smas    = [[12.0, sma_y], [W / 2, sma_y], [W - 12.0, sma_y]];
// one screw in each corner of the lid; the bottom two bosses sit on the floor, under the board
screws  = [[boss / 2, H - boss / 2], [W - boss / 2, H - boss / 2],
           [boss / 2, boss / 2],     [W - boss / 2, boss / 2]];
assert(boss + 0.5 <= under_clr, "bottom screw bosses must fit under the board");
// columns 1 and 31 stay empty: the bottom bosses must clear column 2 / column 30 (the first used)
assert(boss <= pcb_clr + pcb_margin_x + pitch - 0.5 - 0.4, "bottom bosses must clear the board's column-2 pins (pin half-width 0.5 + 0.4 gap)");

// Screw terminals (5.08 mm "301" blocks, 5 mm wide per way, 7 deep, 10 tall):
// [first column, row, ways]. Pins every second hole; the 4-way is two 2-ways side by side.
terms   = [[2, 24, 3], [8, 24, 2], [12, 15, 4], [23, 24, 2]];
cap_col = 6;
cap_rows = [10, 11];        // the 5V and GND rails
module term_box(t) {
  cx = (col_x(t[0]) + col_x(t[0] + 2 * (t[2] - 1))) / 2;
  translate([cx - t[2] * term_w / 2, row_y(t[1]) - term_d / 2, board_top])
    cube([t[2] * term_w, term_d, term_h]);
}

// GPS module on G1 (upside down): its board's footprint and height
gps_x0 = col_x(gps_col_mid) - gps_brd_w / 2;
gps_y0 = row_y(gps_row) - gps_pin_edge;
gps_z  = board_top + hdr_h + pin_spacer;                          // module board underside

// ---------------- helpers (v4.3) ----------------
module rounded_box(x0, x1, y0, y1, z0, z1, r) {
  hull() for (x = [x0 + r, x1 - r], z = [z0 + r, z1 - r])
    translate([x, y0, z]) rotate([-90, 0, 0]) cylinder(r = r, h = y1 - y0);
}

module tear_z(d, h) {
  linear_extrude(h) hull() {
    circle(d = d);
    translate([0, d / 2 * 1.414]) circle(d = 0.01);
  }
}

module sloped_top_pocket(x0, y0, w, l, depth) {
  hull() {
    translate([x0, y0, H + wall - depth]) cube([w, l, 0.01]);
    translate([x0, y0, H + wall]) cube([w, l + depth, 1]);
  }
}

// M3 heat-set boss in a back corner, ramped at 45 deg off its side wall (zero overhang
// printed front-down)
module insert_boss(c) {
  left = c[0] < W / 2;
  x0 = left ? 0 : W - boss;
  z0 = max(0, min(H - boss, c[1] - boss / 2));
  difference() {
    hull() {
      translate([x0, D - boss_len, z0]) cube([boss, boss_len, boss]);
      translate([left ? 0 : W - 0.01, D - boss_len - boss, z0]) cube([0.01, 0.01, boss]);
    }
    translate([c[0], D - insert_hole, c[1]])
      rotate([-90, 0, 0]) cylinder(d = insert_d, h = insert_hole + 1);
  }
}

module gps_nub(x_wall, dir, y_mid) {
  if (gant_nub > 0) {
    z0 = H - gant_drop;
    zh = gant_drop + wall - 0.8;
    bx = dir > 0 ? x_wall - 0.3 : x_wall;
    tx = dir > 0 ? x_wall + gant_nub - 0.01 : x_wall - gant_nub;
    hull() {
      translate([bx, y_mid - 1.0, z0]) cube([0.3, 2.0, zh]);
      translate([tx, y_mid - 0.3, z0]) cube([0.01, 0.6, zh]);
    }
  }
}

// Perfboard ledge (under) and lip (over) along one side wall, front to just short of the lid
// one vent: 2.5 mm wide (across the print), vent_len long, its top end pointed
// x0..x0+len across the wall
module vent_slot(x0, y0, zc, len) {
  hull() {
    translate([x0, y0, zc - 1.25]) cube([len, vent_len, 2.5]);
    translate([x0, y0 + vent_len + 1.25, zc - 0.01]) cube([len, 0.01, 0.02]);
  }
}

module board_rails(left) {
  len = 2 * pcb_clr + slot_l;
  x_ledge = left ? 0 : W - ledge_w;
  x_lip   = left ? 0 : W - lip_over;
  translate([x_ledge, 0, 0]) cube([ledge_w, len, board_z0]);
  translate([x_lip, 0, board_z0 + slot_t + lip_gap]) cube([lip_over, len, 1.3]);   // over the slot
}

// ---------------- shell ----------------
module shell() {
  total_drop = gant_drop + gant_shelf_t;
  pass_x0    = gant_x0 + gant_in_w - gant_pass_w;
  notch_x0   = gant_x0 + gant_in_w - gant_notch_w;

  union() {
    difference() {
      union() {
        difference() {
          rounded_box(-wall, W + wall, -front, D, -wall, H + wall, corner_r);
          cube([W, D + 1, H]);
        }

        // --- perfboard drawer: ledges under, lips over, both sides ---
        board_rails(true);
        board_rails(false);

        // --- GPS antenna roof trough (v4.3) ---
        hull() {
          translate([gant_x0 - gant_wall, gant_y0 - total_drop, H - 0.01])
            cube([gant_in_w + 2 * gant_wall, 0.01, 0.02]);
          translate([gant_x0 - gant_wall, gant_y0, H - total_drop])
            cube([gant_in_w + 2 * gant_wall, gant_in_l + gant_wall, total_drop + 0.01]);
        }

        if (oled_096) {
          // --- 0.96" OLED: four screw posts on the inside of the front wall ---
          for (h = o96_holes) translate([h[0], 0, h[1]]) rotate([-90, 0, 0]) cylinder(d = o96_stand_d, h = o96_stand);
        } else {
          // --- 0.91" OLED 3-sided C-frame (v4.3) ---
          oled_x_stop = oled_cx - oled_w / 2 - 0.3;
          oled_rail_l = oled_w + 0.3 + oled_frame_t;
          translate([oled_x_stop - oled_frame_t, 0, oled_cz - oled_h_clr / 2 - oled_frame_t])
            cube([oled_frame_t, oled_frame_d, oled_h_clr + 2 * oled_frame_t]);
          for (z = [oled_cz - oled_h_clr / 2 - oled_frame_t, oled_cz + oled_h_clr / 2])
            translate([oled_x_stop - oled_frame_t, 0, z])
              cube([oled_rail_l, oled_frame_d, oled_frame_t]);
        }

        // Buzzer ring (12.5 mm ID, 7 mm deep)
        translate([buz_c[0], 0, buz_c[1]]) rotate([-90, 0, 0]) difference() {
          cylinder(d = buz_clr_d + 2.4, h = buz_ring_h);
          translate([0, 0, -1]) cylinder(d = buz_clr_d, h = buz_ring_h + 2);
        }

        // LED ring (10.4 mm ID, 3.4 mm deep, wire-slotted)
        translate([led_c[0], 0, led_c[1]]) rotate([-90, 0, 0]) difference() {
          cylinder(d = led_clr_d + 2.2, h = led_ring_h);
          translate([0, 0, -1]) cylinder(d = led_clr_d, h = led_ring_h + 2);
          translate([-2.5, -led_clr_d, 0.8]) cube([5.0, 2 * led_clr_d, led_ring_h + 1]);
        }

        // 4x lid screw bosses
        for (c = screws) insert_boss(c);
      }

      // GPS antenna pocket, pass-through and coax notch (v4.3)
      translate([gant_x0, gant_y0, H - gant_drop])
        cube([gant_in_w, gant_in_l, gant_drop + wall + 1]);
      translate([pass_x0, gant_y0, H - total_drop - 1])
        cube([gant_pass_w, gant_pass_l, gant_shelf_t + 2]);
      translate([notch_x0, gant_y0 - total_drop - 0.1, H - total_drop - 1])
        cube([gant_notch_w, total_drop + 0.2, total_drop + 1]);

      // Vents: in level with the boards, out under the roof. Long along the
      // print's vertical, pointed at the top end: no overhangs.
      if (vents) for (side = [0, 1]) for (y = vent_y) for (z = [vent_z_low, vent_z_high])
        vent_slot(side ? W - 1 : -wall - 1, y, z, wall + 3);

      // Insert holes, cut last: nothing added above (the board's ledges run into the
      // bottom bosses) may fill them
      for (c = screws) translate([c[0], D - insert_hole, c[1]])
        rotate([-90, 0, 0]) cylinder(d = insert_d, h = insert_hole + 1);

      // 0.96" screen: room in the front wall for its header pins' tips and solder,
      // which stick out on the glass side (the pins are at the bottom edge)
      if (oled_096)
        translate([o96_cx - 6.5, -o96_relief, o96_z0 + o96_hdr_edge - 2.0])
          cube([13.0, o96_relief + 0.01, 4.0]);

      // OLED window (45-deg exterior chamfer)
      ow = oled_096 ? o96_win_w : oled_win_w;
      oh = oled_096 ? o96_win_h : oled_win_h;
      translate([oled_096 ? o96_cx : W / 2, -front - 0.01, front_z])
        hull() {
          translate([0, front, 0]) cube([ow, 0.02, oh], center = true);
          cube([ow + 1.4, 0.02, oh + 1.4], center = true);
        }
      // 0.96" screen: blind M2 pilot holes, from the post ends into the wall, stopping
      // o96_skin short of the front face
      if (oled_096) for (h = o96_holes) translate([h[0], -front + o96_skin, h[1]]) rotate([-90, 0, 0])
        cylinder(d = o96_pilot, h = front - o96_skin + o96_stand + 1, $fn = 24);

      // Buzzer acoustic holes (7x)
      for (a = [0 : 60 : 300])
        translate([buz_c[0] + 3.2 * cos(a), -front - 1, buz_c[1] + 3.2 * sin(a)])
          rotate([-90, 0, 0]) cylinder(d = 1.6, h = front + 2);
      translate([buz_c[0], -front - 1, buz_c[1]])
        rotate([-90, 0, 0]) cylinder(d = 1.9, h = front + 2);

      // LED hole
      translate([led_c[0], -front - 1, led_c[1]])
        rotate([-90, 0, 0]) cylinder(d = led_hole, h = front + 2);

      // Three RP-SMA bulkhead holes (teardrop)
      for (s = smas) translate([s[0], s[1], H - 1]) tear_z(sma_hole, wall + 2);

      // Antenna labels, readable from the front (debossed into the roof's outside)
      for (i = [0 : len(smas) - 1])
        translate([smas[i][0], smas[i][1] - sma_label_dy, H + wall - label_deep])
          linear_extrude(label_deep + 1)
            text(sma_labels[i], size = label_size, halign = "center", valign = "center",
                 font = "Liberation Sans:style=Bold");

      // 6x6 tact button leg holes + shallow glue seat
      for (b = btns) {
        for (s = [-1, 1])
          translate([b[0] + s * btn_pitch / 2, b[1], H - 1])
            tear_z(btn_leg_d, wall + 2);
        sloped_top_pocket(b[0] - btn_body / 2 - fit, b[1] - btn_body / 2 - fit,
                          btn_body + 2 * fit, btn_body + 2 * fit, btn_seat_d);
      }
    }

    for (ym = [gant_y0 + 5.5, gant_y0 + gant_in_l - 5.5]) {
      gps_nub(gant_x0, +1, ym);
      gps_nub(gant_x0 + gant_in_w, -1, ym);
    }
  }
}

// ---------------- lid ----------------
module lid() {
  difference() {
    union() {
      rounded_box(-wall, W + wall, D, D + lid_t, -wall, H + wall, corner_r);
      // Alignment lip, cleared around the 4 screw bosses
      difference() {
        translate([fit, D - lip_h, fit]) cube([W - 2 * fit, lip_h, H - 2 * fit]);
        translate([fit + lip_w, D - lip_h - 1, fit + lip_w])
          cube([W - 2 * fit - 2 * lip_w, lip_h + 2, H - 2 * fit - 2 * lip_w]);
        for (c = screws)
          translate([(c[0] < W / 2 ? 0 : W - boss) - fit, D - lip_h - 1,
                     max(0, min(H - boss, c[1] - boss / 2)) - fit])
            cube([boss + 2 * fit, lip_h + 2, boss + 2 * fit]);
        // (the board's ledges and lips end at D - lip_h, where this lip begins)
      }
    }

    // M3 counterbores with 2-layer clean-bridge trick (0.16 mm layers)
    for (c = screws) {
      translate([c[0], D - 1, c[1]])
        rotate([-90, 0, 0]) cylinder(d = screw_clear, h = lid_t + 2);
      translate([c[0], D + lid_t - screw_head_h, c[1]])
        rotate([-90, 0, 0]) cylinder(d = screw_head, h = screw_head_h + 1);
      cb = D + lid_t - screw_head_h;
      translate([c[0] - screw_head / 2, cb - layer_h, c[1] - screw_clear / 2])
        cube([screw_head, layer_h + 0.01, screw_clear]);
      translate([c[0] - screw_clear / 2, cb - 2 * layer_h, c[1] - screw_clear / 2])
        cube([screw_clear, 2 * layer_h + 0.01, screw_clear]);
    }

    // Labels over the openings, readable from behind (debossed into the outside face)
    for (i = [0 : len(xiao_cols) - 1])
      translate([col_x(xiao_cols[i]), D + lid_t - label_deep, usb_z + usb_open_h / 2 + usb_chamfer + 1.0 + label_size / 2])
        rotate([90, 0, 180]) linear_extrude(label_deep + 1)
          text(usb_labels[i], size = label_size, halign = "center", valign = "center",
               font = "Liberation Sans:style=Bold");

    // Three USB-C openings (rounded, a 45-degree lead-in outside for the plug's moulding)
    for (c = xiao_cols)
      translate([col_x(c), D - lip_h - 1, usb_z])
        rotate([-90, 0, 0]) {
          linear_extrude(lid_t + lip_h + 2)
            offset(r = 1.5) square([usb_open_w - 3, usb_open_h - 3], center = true);
          translate([0, 0, lid_t + lip_h + 1 - usb_chamfer])     // 45 degrees out to the outer face
            hull() {
              linear_extrude(0.01) offset(r = 1.5) square([usb_open_w - 3, usb_open_h - 3], center = true);
              translate([0, 0, usb_chamfer])
                linear_extrude(1) offset(r = 1.5 + usb_chamfer) square([usb_open_w - 3, usb_open_h - 3], center = true);
            }
        }
  }
}

// ---------------- preview stand-ins ----------------
module preview_parts() {
  // perfboard
  color("Green", 0.9) translate([board_x0, board_y0, board_z0]) cube([pcb_w, pcb_l, pcb_t]);
  // three XIAOs on female headers (USB-C toward the back edge)
  for (c = xiao_cols) {
    x = col_x(c);
    y_back = row_y(xiao_row0) + 2.88;     // board end, 2.88 mm past the first pin
    for (dx = [-3, 3])
      color("Black") translate([x + dx * pitch - 1.27, row_y(xiao_row0 + 6) - 1.27, board_top]) cube([2.54, 7 * pitch, hdr_h + pin_spacer]);
    color("SteelBlue") translate([x - 8.9, y_back - 21, xiao_z]) cube([17.8, 21, xiao_pcb_t]);
    color("Silver")    translate([x - 4.5, y_back - 7.4 + 2.0, xiao_z + xiao_pcb_t]) cube([9, 7.4, usb_h]);
    color("Gold")      translate([x - 6, y_back - 18, xiao_z + xiao_pcb_t]) cube([12, 11, xiao_shield_h]);
  }
  // GPS module upside down on G1: female header + its pins' plastic strip, the board,
  // the RF shield on top, battery and U.FL hanging under it
  color("Black")       translate([col_x(gps_col_mid) - 2.5 * pitch, row_y(gps_row) - 1.27, board_top]) cube([5 * pitch, 2.54, hdr_h + pin_spacer]);
  color("ForestGreen") translate([gps_x0, gps_y0, gps_z]) cube([gps_brd_w, gps_brd_l, 1.2]);
  color("Silver")      translate([gps_x0 + 1.5, gps_y0 + 2.0, gps_z + 1.2]) cube([10, 10, 2.3]);
  color("Silver")      translate([gps_x0 + 6.5, gps_y0 + 9.5, gps_z - 2.4]) cylinder(d = 5.5, h = 2.4);
  color("Goldenrod")   translate([gps_x0 + 2.5, gps_y0 + 13.2, gps_z - 2.3]) cylinder(d = 2.6, h = 2.3);
  // 470 uF capacitor C1: legs in column 5 (rows 9 and 10), body lying flat along the rails to the right
  color("SteelBlue") translate([col_x(cap_col) + 1.0, (row_y(cap_rows[0]) + row_y(cap_rows[1])) / 2, board_top + 4.0]) rotate([0, 90, 0]) cylinder(d = 8.0, h = 12.0);
  // 5.08 mm screw terminals: J3 LED, J5 button, J2 screen (2 x 2-way), J4 buzzer
  for (t = terms) color("Green") term_box(t);
  // RP-SMA bulkheads (below the roof) and antennas
  for (s = smas) {
    color("Goldenrod") translate([s[0], s[1], H - sma_below]) cylinder(d = 8.0, h = sma_below - 2.5);  // body + pigtail
    color("Goldenrod") translate([s[0], s[1], H - 2.5]) cylinder(d = 9.2, h = 2.5, $fn = 6);        // inner nut
    color("Goldenrod") translate([s[0], s[1], H - 0.01]) cylinder(d = 6.2, h = wall + 8.01);         // thread
    color("DimGray")   translate([s[0], s[1], H + wall + 8]) cylinder(d = 10, h = 60);              // antenna
  }
  // OLED, buzzer, LED, button
  if (oled_096) {
    // glass, board, pin header (bottom edge, pointing back) and a 4-pin DuPont housing on it
    color("Black")     translate([o96_cx - 26.7 / 2, 0.3, o96_z0 + 4.1]) cube([26.7, o96_glass_t, 18.5]);
    color("RoyalBlue") translate([o96_cx - o96_w / 2, o96_stand, o96_z0]) cube([o96_w, o96_pcb_t, o96_h]);
    color("Black")     translate([o96_cx - 5.1, o96_stand + o96_pcb_t, o96_z0 + o96_hdr_edge - 1.27]) cube([10.2, 2.5, 2.54]);
    color("DimGray")   translate([o96_cx - 5.1, o96_stand + o96_pcb_t + 2.5, o96_z0 + o96_hdr_edge - 1.3]) cube([10.2, 14.0, 2.6]);
  } else {
    color("RoyalBlue") translate([oled_cx - 19.0, 1.1, oled_cz - 6.0]) cube([38.0, 2.7, 12.0]);
    color("Black")     translate([oled_cx - 18.1, 3.8, oled_cz - 5.1]) cube([2.6, 14.0, 10.2]);
  }
  color("DimGray")   translate([buz_c[0], 0, buz_c[1]]) rotate([-90, 0, 0]) cylinder(d = buz_d, h = 9.0);   // measured 12 x 9
  color("White")     translate([led_c[0], 0, led_c[1]]) rotate([-90, 0, 0]) cylinder(d = led_d, h = 3.0);
  for (b = btns) color("Black") translate([b[0] - 3.1, b[1] - 3.1, H + wall - btn_seat_d]) cube([6.2, 6.2, 3.5]);
  // GPS ceramic antenna in its roof pocket
  color("PeachPuff") translate([W / 2 - 3.0, gant_y0 + 0.25, H - gant_drop]) cube([6.0, 20.0, gant_h]);
}

// ---------------- output ----------------
if (part == "shell")
  translate([0, 0, front]) rotate([90, 0, 0]) shell();
else if (part == "lid")
  translate([0, 0, D + lid_t]) rotate([-90, 0, 0]) lid();
else if (part == "assembly") {
  color("DarkSlateGray", 0.35) shell();
  color("DarkSlateGray", 0.35) translate([0, 25, 0]) lid();
  preview_parts();
}
