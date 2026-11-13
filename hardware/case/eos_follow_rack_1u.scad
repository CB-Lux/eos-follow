// Eos Follow bridge – 19" 1U rack panel
//
// The box (base + snap-on lid) is the same as eos_follow_case.scad: its base is fused to the back of a
// 1U front panel, end B (RJ45 + microSD) facing forward through a window, micro-USB at the back.
// Board dimensions are set in eos_follow_case.scad – measure there.
//
// A 483 mm panel does not fit a printer bed, so the panel is three parts bolted together
// (4 × M3 × 10 + nuts, nut traps printed in): left wing, centre (with the box), right wing. Each is ≤ 163 mm long.
// The lid is the normal case lid (stl/eos_follow_case_lid.stl).
//
// Render:  openscad -o centre.stl -D 'part="centre"' eos_follow_rack_1u.scad

use <eos_follow_case.scad>

/* [Part] */
part = "assembly"; // [assembly, centre, wing_left, wing_right]

/* [Rack] */
rack_w = 482.6;         // 19" panel width
panel_h = 43.6;         // 1U = 44.45 minus clearance
panel_t = 4.0;          // front panel thickness
centre_w = 162.6;       // centre part width; wings get (rack_w - centre_w) / 2 each
ear_w = 16;             // flat zone at each end that sits on the rack rails (no ribs there)
hole_x = 8.75;          // hole centre from the panel end (465.1 mm hole spacing)
hole_dz = 31.75;        // vertical hole spacing (outer holes of 1U)
slot_l = 10;            // oblong mounting slots
slot_d = 6.5;
flange_d = 12;          // bottom return flange depth
flange_t = 2.0;         // = case floor, so it does not poke into the box
lip = 6;                // 45° stiffening lip along the top back edge
joint_t = 3.5;          // joint flange thickness (each side)
joint_d = 16;           // joint flange depth
m3 = 3.4;               // bolt hole
box_offset = 0;         // box position from the centre of the panel (+ = right, seen from the front)
label = "EOS FOLLOW";

$fn = 48;
e = 0.01;

co = case_outer();
outer_l = co[0]; outer_w = co[1]; base_h = co[2]; top_t = co[3];
wall = case_wall(); floor_t = case_floor();

wing_w = (rack_w - centre_w) / 2;
xc0 = wing_w;                 // centre part spans x = [xc0, xc0 + centre_w]
xc1 = wing_w + centre_w;
box_x0 = rack_w / 2 + box_offset - outer_w / 2;

// Coordinates: x along the panel (0 = left end, seen from the front), y = depth (front face at
// y = -panel_t, back face at y = 0), z = up (0 = bottom edge of the panel).

// Place something modelled in case coordinates: case end B (x = outer_l) against the panel back,
// case width along the panel.
module in_box() { translate([box_x0, outer_l, 0]) rotate([0, 0, -90]) children(); }

// ---- Panel pieces ----------------------------------------------------------------
module plate(x0, x1, ears) {
  rx0 = ears == "left" ? ear_w : x0;
  rx1 = ears == "right" ? rack_w - ear_w : x1;
  difference() {
    union() {
      translate([x0, -panel_t, 0]) cube([x1 - x0, panel_t, panel_h]);
      // bottom return flange
      translate([rx0, -e, 0]) cube([rx1 - rx0, flange_d, flange_t]);
      // 45° lip along the top (prints without support)
      translate([rx0, 0, panel_h]) rotate([0, 90, 0])
        linear_extrude(rx1 - rx0) polygon([[0, -e], [lip, -e], [0, lip]]);
    }
    // mounting slots
    for (hx = (ears == "left" ? [hole_x] : ears == "right" ? [rack_w - hole_x] : []), dz = [-1, 1])
      translate([hx, 1, panel_h / 2 + dz * hole_dz / 2]) rotate([90, 0, 0])
        hull() for (sx = [-1, 1]) translate([sx * (slot_l - slot_d) / 2, 0, 0]) cylinder(d = slot_d, h = panel_t + 2);
  }
}

// Joint flange: on the side (-1 = left of x, +1 = right of x) of the joint line x.
module joint(x, side) {
  difference() {
    translate([side > 0 ? x : x - joint_t, -e, 0]) cube([joint_t, joint_d, panel_h]);
    for (dz = [-1, 1]) translate([x - joint_t - 1, joint_d / 2 + 1, panel_h / 2 + dz * 12]) rotate([0, 90, 0]) {
      cylinder(d = m3, h = 2 * joint_t + 2);
      // nut trap on the outside of the wing flange
      if (side < 0) cylinder(d = 6.6, h = 3.5, $fn = 6);
    }
  }
}

module wing_left() { plate(0, xc0, "left"); joint(xc0, -1); }
module wing_right() { plate(xc1, rack_w, "right"); joint(xc1, 1); }

module centre() {
  difference() {
    union() {
      plate(xc0, xc1, "none");
      joint(xc0, 1);
      joint(xc1, -1);
      in_box() base();
      // gussets beside the box
      for (gx = [box_x0 - 2.5, box_x0 + outer_w])
        translate([gx, 0, 0]) rotate([90, 0, 90]) linear_extrude(2.5)
          polygon([[-e, 0], [min(40, outer_l - 2), 0], [-e, panel_h - 2]]);
    }
    // window: the box's end wall (RJ45, SD) shows through the panel
    translate([box_x0 + wall, -panel_t - 1, floor_t]) cube([outer_w - 2 * wall, panel_t + 1 + e, base_h - floor_t - 0.5]);
    // the lid needs to come off upwards: clear the top lip above the box
    translate([box_x0 - 0.5, 0, base_h]) cube([outer_w + 1, lip + 1, panel_h]);
    // engraved label
    translate([(xc0 + box_x0) / 2, -panel_t + 0.6, panel_h / 2]) rotate([90, 0, 0])
      linear_extrude(0.6 + e) text(label, size = 4.6, font = "Liberation Sans:style=Bold", halign = "center", valign = "center");
  }
}

// ---- Output ---------------------------------------------------------------------
if (part == "centre") {
  centre();
} else if (part == "wing_left") {
  wing_left();
} else if (part == "wing_right") {
  wing_right();
} else {
  color("steelblue") centre();
  color("slategray") { wing_left(); wing_right(); }
  color("orange") in_box() lid();
}
