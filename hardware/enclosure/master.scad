// KVM master bench enclosure, millimetres. Measure the actual boards first.
// X runs along the connector edge, Y points toward the antennas, Z is up.
part = "preview"; // [preview,tray,lid,assembled]
case_w = 190;
case_d = 96;
tray_h = 36;
wall = 2.4;
floor_t = 2.4;
lid_t = 2.4;
corner = 6;
pilot_d = 2.55;  // M3 thread-forming screws, tune on a coupon
clearance_d = 3.4;
post_d = 10;
post_inset = 7;
rail_h = 3.2;
rail_w = 2.4;
strap_slot = [2.4, 5]; // fits thin 2.5–3.6 mm wide cable ties
strap_gap = 2.1;       // board edge to slot center

// Per module: center X, front edge Y, PCB width, PCB depth, strap Y offsets.
// These are estimated footprints, not a dimensioned replica of any carrier.
s3      = [28,  5, 28,   66,   [14, 41]];
usb_a   = [61,  5, 23,   26,   [18]];
classic = [94,  5, 28,   55,   [14, 36]];
power   = [149,18, 57.2, 56.6, [12, 44]];

// Open-topped front exits. Each entry is [center X, width, sill Z].
// The openings pass cable plugs. Ports do not snap into the wall.
exits = [[s3[0],29,3.2], [usb_a[0],21,3.6],
         [classic[0],19,3.4], [power[0],12,4]];
button_xy = [61,58];
button_d = 12.4;
led_xy = [28,32];
led_hole_d = 5;
lcd_enabled = false;
lcd_xy = [148,47];
lcd_window = [43,27];
lcd_pitch = [49,34];  // center-to-center spacing of the four panel holes
lcd_hole_d = 2.7;

/* [Hidden] */
eps = .04;
$fn = 36;
boards = [s3, usb_a, classic, power];
assert(tray_h > 16 && corner > wall && floor_t > 0 && lid_t > 0);
assert(post_d > clearance_d + 3 && post_inset > post_d/2);
assert(part=="tray" || part=="lid" || part=="preview" || part=="assembled");
for (b=boards) {
    assert(b[0]-b[2]/2-strap_gap-strap_slot[0]/2 > wall);
    assert(b[0]+b[2]/2+strap_gap+strap_slot[0]/2 < case_w-wall);
    assert(b[1] > wall && b[1]+b[3] < case_d-wall);
    for (dy=b[4]) assert(dy>strap_slot[1]/2 && dy<b[3]-strap_slot[1]/2);
}
for (port=exits) {
    assert(port[2]>=floor_t && port[2]<tray_h);
    assert(port[0]-port[1]/2>post_inset+post_d/2);
    assert(port[0]+port[1]/2<case_w-post_inset-post_d/2);
}
module outline(height, inset=0) {
    translate([corner,corner,0]) linear_extrude(height)
        offset(r=corner-inset) square([case_w-2*corner,case_d-2*corner]);
}
module corners() {
    for (x=[post_inset,case_w-post_inset], y=[post_inset,case_d-post_inset])
        translate([x,y,0]) children();
}
module tray() {
    difference() {
        union() {
            difference() {
                outline(tray_h);
                translate([0,0,floor_t]) outline(tray_h,wall);
                for (port=exits)
                    translate([port[0]-port[1]/2,-eps,port[2]])
                        cube([port[1],wall+2*eps,tray_h]);
            }
            corners() translate([0,0,floor_t-eps]) cylinder(d=post_d,h=tray_h-floor_t+eps);
            for (b=boards, sign=[-1,1])
                translate([b[0]+sign*(b[2]/2-rail_w)-rail_w/2,b[1],floor_t-eps])
                    cube([rail_w,b[3],rail_h+eps]);
        }
        corners() translate([0,0,tray_h-13]) cylinder(d=pilot_d,h=13+eps);
        for (b=boards, sign=[-1,1], dy=b[4])
            translate([b[0]+sign*(b[2]/2+strap_gap)-strap_slot[0]/2,
                       b[1]+dy-strap_slot[1]/2,-eps])
                cube([strap_slot[0],strap_slot[1],floor_t+2*eps]);
    }
}
module lid_hole(d) { translate([0,0,-eps]) cylinder(d=d,h=lid_t+2*eps); }
module vent(x,y,length) {
    hull() for (dy=[0,length]) translate([x,y+dy,0]) lid_hole(2.6);
}
module lid() {
    difference() {
        outline(lid_t);
        corners() lid_hole(clearance_d);
        translate([button_xy[0],button_xy[1],0]) lid_hole(button_d);
        if (led_hole_d>0) translate([led_xy[0],led_xy[1],0]) lid_hole(led_hole_d);
        for (b=[s3,classic], i=[-2:2]) vent(b[0]+i*5,45,28);
        for (i=[-4:4]) {
            vent(power[0]+i*5,12,10);
            vent(power[0]+i*5,case_d-22,10);
        }
        if (lcd_enabled) translate([lcd_xy[0],lcd_xy[1],0]) {
            translate([-lcd_window[0]/2,-lcd_window[1]/2,-eps])
                cube([lcd_window[0],lcd_window[1],lid_t+2*eps]);
            if (lcd_hole_d>0) for (a=[-1,1],b=[-1,1])
                translate([a*lcd_pitch[0]/2,b*lcd_pitch[1]/2,0]) lid_hole(lcd_hole_d);
        }
    }
}
if (part=="lid") lid();
else {
    tray();
    if (part=="preview") {
        for (b=boards) %translate([b[0]-b[2]/2,b[1],floor_t+rail_h]) cube([b[2],b[3],1.6]);
        translate([0,case_d+10,0]) lid();
    }
    if (part=="assembled") translate([0,0,tray_h]) lid();
}
