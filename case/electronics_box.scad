// Electronics box for the 5 x 7 cm double-sided PCB (ESP32 + LIS3DH already mounted on it)
//
// The PCB is clamped between 4 posts on the body (deck side) and 4 spacer tubes on the lid
// (ground side). One M3 screw per corner goes lid -> spacer -> PCB hole -> body post, so
// 4 screws hold the lid AND the board. Mount the box to the deck with foam tape (3M VHB)
// on the flat deck-side face.
//
// PRINTING (PETG recommended):
//   body: print as modeled, flat deck-side face on the bed, no supports
//   lid : print as modeled, flat on the bed, outer face down
// Export:  openscad -o electronics_box_body.stl -D 'part="body"' electronics_box.scad
//          openscad -o electronics_box_lid.stl  -D 'part="lid"'  electronics_box.scad
//
// Coordinates: x along the box (cable end at x=0), y across, z=0 is the deck-side face.

part = "both";   // "body", "lid", or "both" (preview)

/* ---- PCB (mm) - MEASURE YOURS ---- */
pcb_l = 70;  pcb_w = 50;  pcb_t = 1.6;
hole_d = 3.0;          // mounting hole diameter
hole_inset = 2.5;      // hole CENTER to the nearest PCB edge (1 mm edge gap + 1.5 mm hole radius)

/* ---- Component heights above/below the PCB ---- */
top_clear = 10;        // deck-side: space between the PCB and the box ceiling for components
bot_clear = 10;        // ground-side: space between the PCB and the lid for components

/* ---- Box ---- */
wall = 2.4;  top_t = 2.4;  lid_t = 2.4;
clr = 1.0;             // gap between the PCB edge and the wall
post_d = 7.4;  screw_d = 3.4;  screw_head_d = 6.2;
pilot_d = 2.6;  pilot_depth = 10;     // screw bites this far into the body post

/* ---- Cable openings ---- */
usb_cable_d = 6;                       // hole for the ~4 mm USB cable (cable end, x=0)
strip_w = 12;  strip_h = 6;            // slot for the LED strip wires (far end)

/* ---- Lid fit ---- */
lip_t = 1.6;  lip_h = 2;  fit = 0.3;

// ---- Derived ----
inner_l = pcb_l + 2 * clr;
inner_w = pcb_w + 2 * clr;
H  = top_t + top_clear + pcb_t + bot_clear;     // z of the open (lid) face
ow = inner_w + 2 * wall;
pcb_top_z = top_t + top_clear;                  // z of the PCB face against the body posts

hx = clr + hole_inset;
hy = pcb_w / 2 - hole_inset;
posts = [[hx, hy], [hx, -hy], [inner_l - hx, hy], [inner_l - hx, -hy]];

screw_len = lid_t + bot_clear + pcb_t + pilot_depth;
echo(str("Use M3 screws about ", screw_len, " mm long (round up to the next size, e.g. M3x25)"));

module bx(x1, x2, y1, y2, z1, z2) {
  translate([min(x1, x2), min(y1, y2), z1]) cube([abs(x2 - x1), abs(y2 - y1), z2 - z1]);
}

module body() {
  difference() {
    union() {
      difference() {
        bx(-wall, inner_l + wall, -ow / 2, ow / 2, 0, H);
        bx(0, inner_l, -inner_w / 2, inner_w / 2, top_t, H + 0.1);
      }
      for (p = posts) translate([p[0], p[1], top_t - 0.1]) cylinder(d = post_d, h = top_clear + 0.1, $fn = 40);
    }
    // screw pilot holes, drilled up from the post's free end
    for (p = posts) translate([p[0], p[1], pcb_top_z - min(pilot_depth, top_clear)])
      cylinder(d = pilot_d, h = min(pilot_depth, top_clear) + 0.1, $fn = 24);
    // USB cable hole, centered between the PCB's underside and the lid
    translate([-wall - 0.1, 0, H - bot_clear / 2]) rotate([0, 90, 0]) cylinder(d = usb_cable_d, h = wall + 0.6, $fn = 32);
    // LED strip wire slot (far end)
    bx(inner_l - 0.5, inner_l + wall + 0.1, -strip_w / 2, strip_w / 2,
       H - bot_clear / 2 - strip_h / 2, H - bot_clear / 2 + strip_h / 2);
  }
}

module lid() {
  difference() {
    union() {
      bx(-wall, inner_l + wall, -ow / 2, ow / 2, 0, lid_t);      // plate
      // locating lip that sits inside the body, notched around the spacer tubes
      difference() {
        bx(fit, inner_l - fit, -(inner_w / 2 - fit), inner_w / 2 - fit, lid_t, lid_t + lip_h);
        bx(fit + lip_t, inner_l - fit - lip_t, -(inner_w / 2 - fit - lip_t), inner_w / 2 - fit - lip_t,
           lid_t - 0.1, lid_t + lip_h + 0.1);
        for (p = posts) translate([p[0], p[1], lid_t - 0.1]) cylinder(d = post_d + 1, h = lip_h + 0.2, $fn = 32);
      }
      // spacer tubes the PCB rests on
      for (p = posts) translate([p[0], p[1], lid_t - 0.1]) cylinder(d = post_d, h = bot_clear + 0.1, $fn = 40);
    }
    // countersunk screw holes, straight through plate and spacer
    for (p = posts) {
      translate([p[0], p[1], -0.1]) cylinder(d = screw_d, h = lid_t + bot_clear + 0.2, $fn = 24);
      translate([p[0], p[1], -0.01]) cylinder(h = 1.8, d1 = screw_head_d, d2 = screw_d, $fn = 24);
    }
  }
}

if (part == "body") body();
else if (part == "lid") lid();
else {
  body();
  translate([0, ow + 10, 0]) lid();
}
