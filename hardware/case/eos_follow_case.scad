// Eos Follow bridge – case for Teensy 4.1 + PJRC Ethernet kit (MagJack board)
//
// Two printed parts: base + snap-on lid. No screws: the boards sit in cradles and are
// held down by ribs under the lid.
//
//   End A (x = 0): micro-USB (power)
//   End B (x = max): RJ45 Ethernet + microSD slot
//
// ALL BOARD DIMENSIONS BELOW ARE NOMINAL – measure your boards with calipers and adjust,
// then print part = "fittest" (≈15 min) before the full case.
//
// Render:  openscad -o base.stl -D 'part="base"' eos_follow_case.scad
//          openscad -o lid.stl  -D 'part="lid"'  eos_follow_case.scad

/* [Part] */
part = "assembly"; // [assembly, base, lid, fittest, section]

/* [Teensy 4.1 – measure] */
teensy_l = 61.0;        // PCB length
teensy_w = 17.8;        // PCB width
pcb_t = 1.6;            // PCB thickness (both boards)
teensy_lift = 2.5;      // space under the Teensy (bottom pads, short pins)
usb_overhang = 1.0;     // micro-USB shell sticks out past the PCB edge
usb_z = 1.5;            // USB connector centre above the PCB top
sd_z = 0.8;             // microSD slot centre above the PCB top

/* [Ethernet kit board – measure] */
mj_l = 27.0;            // board length (jack end → back edge)
mj_w = 22.0;            // board width
mj_standoff = 3.0;      // space under the board (solder joints)
jack_w = 16.0;          // RJ45 housing width
jack_h = 13.5;          // RJ45 housing height above the board
jack_overhang = 1.5;    // jack front sticks out past the board edge
jack_y = 0;             // jack offset from the board centre line (+ = away from Teensy)

/* [Case] */
wall = 2.2;
floor_t = 2.0;
top_t = 2.0;
clr = 0.4;              // clearance around boards
gap = 3.0;              // space between Teensy and Ethernet board (ribbon cable)
corner_r = 3.0;
lip_h = 4.0;            // lid lip height
lip_t = 1.4;            // lid lip thickness
lip_clr = 0.2;          // lip to wall clearance
snap = 0.45;            // snap bump height
label = "EOS FOLLOW";
vents = true;

$fn = 48;
e = 0.01;

// ---- Derived layout (inside cavity, origin = inner floor corner at end A) ----
teensy_x = clr + usb_overhang;
teensy_y = clr;
mj_y = teensy_y + teensy_w + gap;
inner_w = mj_y + mj_w + clr;
inner_l = max(teensy_x + teensy_l + clr, mj_l + jack_overhang + 4);
mj_x = inner_l - jack_overhang - mj_l;           // jack front touches the end-B wall
inner_h = mj_standoff + pcb_t + jack_h + 2.5;  // leaves a 2 mm bridge above the RJ45 opening
outer_l = inner_l + 2 * wall;
outer_w = inner_w + 2 * wall;
base_h = floor_t + inner_h;

teensy_top = teensy_lift + pcb_t;
jack_cy = mj_y + mj_w / 2 + jack_y;
jack_z0 = mj_standoff + pcb_t;

echo(str("Outer size: ", outer_l, " x ", outer_w, " x ", base_h + top_t, " mm"));

// Read by eos_follow_rack_1u.scad (which `use`s this file).
function case_outer() = [outer_l, outer_w, base_h, top_t];
function case_wall() = wall;
function case_floor() = floor_t;

// ---- Helpers ------------------------------------------------------------------
module rbox(l, w, h, r) {
  hull() for (x = [r, l - r], y = [r, w - r]) translate([x, y, 0]) cylinder(r = r, h = h);
}

// Port openings, in cavity coordinates (cut from base and lid).
module port_cutouts() {
  // micro-USB at end A, room for the plug overmold
  translate([-wall - 1, teensy_y + teensy_w / 2, teensy_top + usb_z])
    rotate([0, 90, 0]) hull() for (dy = [-2, 2]) translate([0, dy, 0]) cylinder(d = 7.5, h = wall + 2);
  // microSD slot at end B, with a finger notch
  translate([inner_l - 1, teensy_y + teensy_w / 2 - 7, teensy_top + sd_z - 1.6]) cube([wall + 2, 14, 3.2]);
  translate([inner_l + wall - 1, teensy_y + teensy_w / 2, teensy_top + sd_z])
    rotate([0, 90, 0]) cylinder(d = 10, h = 2);
  // RJ45 at end B
  translate([inner_l - 1, jack_cy - jack_w / 2 - clr, jack_z0 - clr]) cube([wall + 2, jack_w + 2 * clr, jack_h + 2 * clr]);
}

// ---- Base ----------------------------------------------------------------------
module base() {
  difference() {
    union() {
      difference() {
        rbox(outer_l, outer_w, base_h, corner_r);
        translate([wall, wall, floor_t]) rbox(inner_l, inner_w, inner_h + e, max(0.5, corner_r - wall));
        // snap groove inside the top of the long walls
        for (y = [wall - e, outer_w - wall + e])
          translate([wall + 4, y, base_h - lip_h / 2]) rotate([0, 90, 0])
            cylinder(r = snap + 0.1, h = inner_l - 8, $fn = 16);
      }
      translate([wall, wall, floor_t]) cradles();
    }
    translate([wall, wall, floor_t]) port_cutouts();
    // pry notch at the top of the USB-end wall: lift the lid here with a fingernail or a coin
    translate([-e, outer_w / 2 - 6, base_h - 1.5]) cube([wall + 2 * e, 12, 1.5 + e]);
    // feet recesses (stick-on rubber feet, 8 mm)
    for (x = [8, outer_l - 8], y = [8, outer_w - 8]) translate([x, y, -e]) cylinder(d = 8.5, h = 0.6);
  }
}

// Board supports inside the cavity.
module cradles() {
  fence_h = max(teensy_top, mj_standoff + pcb_t) + 1;  // low, so the ribbon cable passes over
  // Teensy: ledges under both long edges (the end walls locate it lengthwise; no stop at the SD end)
  for (y = [teensy_y - clr, teensy_y + teensy_w - 1.2 + clr]) translate([teensy_x + 3, y, 0]) cube([teensy_l - 6, 1.2, teensy_lift]);
  // divider between the boards (holds both sideways)
  translate([max(teensy_x, mj_x) + 2, teensy_y + teensy_w + clr, 0]) cube([inner_l - max(teensy_x, mj_x) - 6, gap - 2 * clr, fence_h]);
  // Ethernet board: ledges under the four corners + fence along the back edge
  for (x = [mj_x, mj_x + mj_l - 3], y = [mj_y, mj_y + mj_w - 3]) translate([x, y, 0]) cube([3, 3, mj_standoff]);
  translate([mj_x - clr - 1.2, mj_y + 2, 0]) cube([1.2, mj_w - 4, mj_standoff + pcb_t + 1.5]);
}

// ---- Lid (modelled in assembled position, top face up) ---------------------------
module lid() {
  difference() {
    union() {
      translate([0, 0, base_h]) rbox(outer_l, outer_w, top_t, corner_r);
      // lip that drops inside the walls
      difference() {
        translate([wall + lip_clr, wall + lip_clr, base_h - lip_h]) rbox(inner_l - 2 * lip_clr, inner_w - 2 * lip_clr, lip_h + e, max(0.5, corner_r - wall));
        translate([wall + lip_clr + lip_t, wall + lip_clr + lip_t, base_h - lip_h - e]) rbox(inner_l - 2 * lip_clr - 2 * lip_t, inner_w - 2 * lip_clr - 2 * lip_t, lip_h + 3 * e, 0.5);
      }
      // snap bumps on the long sides of the lip
      for (y = [wall + lip_clr, outer_w - wall - lip_clr])
        translate([wall + 8, y, base_h - lip_h / 2]) rotate([0, 90, 0]) cylinder(r = snap, h = inner_l - 16, $fn = 16);
      // hold-down ribs: Teensy edges near both ends, top of the RJ45 jack
      for (x = [teensy_x + 5, teensy_x + teensy_l - 8], y = [teensy_y + 0.3, teensy_y + teensy_w - 1.5])
        translate([wall + x, wall + y, floor_t + teensy_top + 0.2]) cube([3, 1.2, base_h - floor_t - teensy_top - 0.2 + e]);
      translate([wall + mj_x + mj_l - 12, wall + jack_cy - 5, floor_t + jack_z0 + jack_h + 0.2]) cube([8, 10, inner_h - jack_z0 - jack_h - 0.2 + e]);
    }
    translate([wall, wall, floor_t]) port_cutouts();
    // vents over the Teensy
    if (vents) for (i = [0 : 4]) translate([wall + teensy_x + 14 + i * 7, wall + teensy_y + 4, base_h - e]) rbox(2.2, teensy_w - 8, top_t + 2 * e, 1);
    // engraved label over the Ethernet board
    translate([wall + mj_x + mj_l / 2 - 4, wall + mj_y + mj_w / 2, base_h + top_t - 0.6])
      linear_extrude(0.6 + e) text(label, size = 4.2, font = "Liberation Sans:style=Bold", halign = "center", valign = "center");
  }
}

// ---- Ghost boards for the assembly view ---------------------------------------------
module boards() {
  translate([wall, wall, floor_t]) {
    color("forestgreen") translate([teensy_x, teensy_y, teensy_lift]) cube([teensy_l, teensy_w, pcb_t]);
    color("silver") translate([teensy_x - usb_overhang, teensy_y + teensy_w / 2 - 4, teensy_top]) cube([5, 8, 3]);
    color("dimgray") translate([teensy_x + teensy_l - 11, teensy_y + teensy_w / 2 - 6, teensy_top]) cube([11, 12, 1.6]);
    color("forestgreen") translate([mj_x, mj_y, mj_standoff]) cube([mj_l, mj_w, pcb_t]);
    color("silver") translate([mj_x + mj_l + jack_overhang - 21, jack_cy - jack_w / 2, jack_z0]) cube([21, jack_w, jack_h]);
  }
}

// ---- Output ---------------------------------------------------------------------
if (part == "base") {
  base();
} else if (part == "lid") {
  // flipped for printing: top face on the bed
  translate([0, outer_w, base_h + top_t]) rotate([180, 0, 0]) lid();
} else if (part == "fittest") {
  // both end walls with their openings + a strip of floor: checks USB, SD and RJ45 positions
  intersection() {
    base();
    union() {
      translate([-1, -1, -1]) cube([wall + 6, outer_w + 2, base_h + 2]);
      translate([outer_l - wall - 6, -1, -1]) cube([wall + 7, outer_w + 2, base_h + 2]);
    }
  }
} else if (part == "section") {
  // cut across the middle to show how the lid lip and snap bumps sit in the walls
  intersection() {
    union() {
      color("steelblue") base();
      color("orange") translate([0, 0, 6]) lid();  // lifted 6 mm to show the parts apart
    }
    translate([outer_l / 2 - 1, -1, -1]) cube([2, outer_w + 2, base_h + top_t + 10]);
  }
} else {
  base();
  boards();
  %lid();
}
