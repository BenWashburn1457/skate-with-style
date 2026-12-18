// Battery sleeve: the power bank slides in from the open end and a flexing latch locks it.
//
// Mounts to the underside of the deck with double-sided foam tape (3M VHB) on the flat plate.
// The ground side is open between two lips, so the pack's cable can leave anywhere.
//
// LATCH: one lip is cut free as a flexible beam. A small hook at its tip clicks behind the
// pack's rear edge. To release, press the tab that sticks out past the open end toward the
// ground, then slide the pack out.
//
// PRINTING (PETG recommended): leave lay_flat = true. The part lies on a side wall.
// The roof over the cavity needs supports (they come out from the open end).
// Export:  openscad -o battery_sleeve.stl battery_sleeve.scad
//
// Coordinates: x along the sleeve (closed end at x=0), y across, z=0 is the deck-side face.

lay_flat = true;

/* ---- Power bank (mm) ---- */
bat_l = 153;  bat_w = 72;  bat_t = 27.5;

/* ---- Fit ---- */
side_clr  = 0.7;    // clearance each side
thick_clr = 0.8;    // clearance in thickness
end_clr   = 0.5;    // clearance at the rear edge

/* ---- Structure ---- */
wall = 2.4;  plate = 2.4;  lip_t = 2.4;  lip_w = 8;  end_t = 2.4;
cable_hole_w = 24;  cable_hole_h = 12;     // opening in the closed end wall for the cable

/* ---- Latch ---- */
hook_h = 2;        // how far the hook sticks into the cavity
hook_l = 5;        // length of the hook's ramp
slot = 1.0;        // gap that frees the beam from the side wall
beam_back = 24;    // how far behind the hook the beam starts to flex
tab_l = 14;        // release tab length past the open end

// ---- Derived ----
cav_w = bat_w + 2 * side_clr;
cav_t = bat_t + thick_clr;
ow = cav_w + 2 * wall;
H  = plate + cav_t + lip_t;
zc = plate + cav_t;                  // lip face that touches the pack
x_h = end_t + bat_l + end_clr;       // hook's retaining face
L = x_h + hook_l + 3;
beam_y0 = cav_w / 2 - lip_w;
beam_y1 = cav_w / 2 - slot;

module bx(x1, x2, y1, y2, z1, z2) {
  translate([min(x1, x2), min(y1, y2), z1]) cube([abs(x2 - x1), abs(y2 - y1), z2 - z1]);
}

// Cross-section in (y, z): plate on top, side walls, lips at the bottom, open between the lips
module profile() {
  difference() {
    translate([-ow / 2, 0]) square([ow, H]);
    translate([-cav_w / 2, plate]) square([cav_w, cav_t]);
    translate([-(cav_w / 2 - lip_w), zc - 0.01]) square([cav_w - 2 * lip_w, lip_t + 0.02]);
  }
}

module hook() {
  w = beam_y1 - beam_y0;
  translate([0, beam_y0 + w, 0]) rotate([90, 0, 0]) linear_extrude(w)
    polygon([[x_h, zc + 0.2], [x_h, zc - hook_h], [x_h + hook_l, zc + 0.2]]);
}

module sleeve() {
  difference() {
    union() {
      rotate([90, 0, 90]) linear_extrude(L) profile();
      bx(0, end_t, -ow / 2, ow / 2, 0, H);                                    // closed end wall
      bx(L - 0.01, L + tab_l, beam_y0, beam_y1, zc, H);                       // release tab
      bx(L + tab_l - 6, L + tab_l - 4, beam_y0, beam_y1, zc - 1.5, zc + 0.1); // grip ridge on the tab
      hook();
    }
    // cable opening in the closed end wall
    bx(-0.1, end_t + 0.1, -cable_hole_w / 2, cable_hole_w / 2,
       plate + (cav_t - cable_hole_h) / 2, plate + (cav_t + cable_hole_h) / 2);
    // slot that frees the latch beam from the side wall
    bx(x_h - beam_back, L + tab_l + 0.1, cav_w / 2 - slot, cav_w / 2, zc - 0.1, H + 0.1);
  }
}

if (lay_flat) translate([0, 0, ow / 2]) rotate([90, 0, 0]) sleeve();
else sleeve();
