/*
 * Signal Vault enclosure
 * Generated from the current EasyEDA PCB geometry.
 * Units: millimetres.
 *
 * Export examples:
 *   openscad -D 'part="base"' -o signal-vault-base.stl signal-vault-case.scad
 *   openscad -D 'part="lid"'  -o signal-vault-lid.stl  signal-vault-case.scad
 */

$fn = 64;
part = "both";                  // "base", "lid", or "both"

// PCB measured from EasyEDA board outline (-5,-5) .. (3155,2170) mil.
pcb_x = 80.264;
pcb_y = 55.245;
pcb_thickness = 1.6;

wall = 2.0;
floor_t = 2.0;
pcb_clearance = 0.6;
right_module_clearance = 8.0;   // F115 body extends about 6 mm past PCB edge.
standoff_h = 4.0;
component_clearance = 18.0;     // Increase if tall pin headers are fitted.
corner_r = 4.0;

case_x = pcb_x + 2 * wall + pcb_clearance + right_module_clearance;
case_y = pcb_y + 2 * (wall + pcb_clearance);
base_h = floor_t + standoff_h + pcb_thickness + component_clearance;
pcb_z = floor_t + standoff_h;
pcb_origin = [wall + pcb_clearance, wall + pcb_clearance];

// M3 PCB holes placed in EasyEDA at (192,192) and (2958,1973) mil.
pcb_holes = [
    [5.004, 5.004],
    [75.260, 50.241]
];

// Non-fastened corner supports prevent the two-screw PCB from rocking.
pcb_supports = [
    [5.004, 50.241],
    [75.260, 5.004]
];

// Connector/control centres relative to the PCB lower-left corner.
usb_x = 40.132;
boot_xy = [62.357, 5.715];
reset_xy = [71.247, 5.715];
antenna_y = [28.067, 45.847];

usb_opening = [13.0, 7.0];
antenna_hole_d = 4.2;
service_hole_d = 4.5;

boss_d = 7.5;
boss_pilot_d = 2.7;             // M3 self-tapping pilot; use 3.2 for through bolts.
support_d = 5.0;

lid_t = 2.0;
lid_skirt_h = 3.0;
lid_fit = 0.30;                 // Diametral/side fit allowance for FDM printers.
lid_skirt_t = 1.2;

ear_r = 5.0;
ear_hole_d = 4.2;
ear_centres_x = [case_x * 0.30, case_x * 0.70];

module rounded_box(size, r) {
    linear_extrude(height = size[2])
        offset(r = r)
            offset(delta = -r)
                square([size[0], size[1]]);
}

module ring(outer_xy, inner_xy, h, r) {
    difference() {
        rounded_box([outer_xy[0], outer_xy[1], h], r);
        translate([(outer_xy[0] - inner_xy[0]) / 2,
                   (outer_xy[1] - inner_xy[1]) / 2, -0.1])
            rounded_box([inner_xy[0], inner_xy[1], h + 0.2],
                        max(0.5, r - lid_skirt_t));
    }
}

module mounting_ears() {
    for (x = ear_centres_x) {
        difference() {
            hull() {
                translate([x, case_y - ear_r, 0])
                    cylinder(h = floor_t, r = ear_r);
                translate([x, case_y + ear_r, 0])
                    cylinder(h = floor_t, r = ear_r);
            }
            translate([x, case_y + ear_r, -0.1])
                cylinder(h = floor_t + 0.2, d = ear_hole_d);
        }
    }
}

module pcb_bosses() {
    for (p = pcb_holes) {
        translate([pcb_origin[0] + p[0], pcb_origin[1] + p[1], floor_t])
            difference() {
                cylinder(h = standoff_h, d = boss_d);
                translate([0, 0, -0.1])
                    cylinder(h = standoff_h + 0.2, d = boss_pilot_d);
            }
    }

    for (p = pcb_supports)
        translate([pcb_origin[0] + p[0], pcb_origin[1] + p[1], floor_t])
            cylinder(h = standoff_h, d = support_d);
}

module base() {
    union() {
        difference() {
            rounded_box([case_x, case_y, base_h], corner_r);

            // Main cavity, open at the top.
            translate([wall, wall, floor_t])
                rounded_box([case_x - 2 * wall,
                             case_y - 2 * wall,
                             base_h - floor_t + 0.2],
                            max(1, corner_r - wall));

            // Front USB-C opening.
            translate([pcb_origin[0] + usb_x - usb_opening[0] / 2,
                       -0.1,
                       pcb_z - 0.8])
                cube([usb_opening[0], wall + 0.2, usb_opening[1]]);

            // Right-side exits for the two 433 MHz wire/coax antennas.
            for (y = antenna_y)
                translate([case_x - wall - 0.1,
                           pcb_origin[1] + y,
                           pcb_z + 3.0])
                    rotate([0, 90, 0])
                        cylinder(h = wall + 0.3, d = antenna_hole_d);
        }

        pcb_bosses();
        mounting_ears();
    }
}

module lid() {
    skirt_outer = [case_x - 2 * wall - lid_fit,
                   case_y - 2 * wall - lid_fit];
    skirt_inner = [skirt_outer[0] - 2 * lid_skirt_t,
                   skirt_outer[1] - 2 * lid_skirt_t];

    difference() {
        union() {
            rounded_box([case_x, case_y, lid_t], corner_r);
            translate([(case_x - skirt_outer[0]) / 2,
                       (case_y - skirt_outer[1]) / 2,
                       lid_t])
                ring(skirt_outer, skirt_inner, lid_skirt_h,
                     max(1, corner_r - wall));
        }

        // Maintenance access to BOOT and RESET. The lid is exported top-face-down
        // for printing, so Y is mirrored; flip it toward the USB side to install.
        for (p = [boot_xy, reset_xy])
            translate([pcb_origin[0] + p[0],
                       case_y - (pcb_origin[1] + p[1]), -0.1])
                cylinder(h = lid_t + lid_skirt_h + 0.2,
                         d = service_hole_d);
    }
}

if (part == "base") {
    base();
} else if (part == "lid") {
    lid();
} else {
    base();
    translate([case_x + 15, 0, 0]) lid();
}
