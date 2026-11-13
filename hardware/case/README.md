# Case – Teensy 4.1 + Ethernet kit

Parametric OpenSCAD case, 67 × 48 × 25 mm, two parts: **base** and a snap-on **lid**. No screws: the boards
sit in cradles and are held down by ribs under the lid.

## How the lid holds

The lid has a 4 mm **lip** that drops inside the walls. On the two long sides the lip has a small half-round
**bump** (0.45 mm), and the walls have a matching **groove**. Press the lid down until it clicks. To open, put a
fingernail or a coin in the **notch** at the top of the USB end and lift. If it is too tight or too loose for
your printer, change `snap` (bump size) or `lip_clr` (gap) in the `.scad` file.

![section, lid lifted](preview/section_lid_lifted.png)

## Fit test

`stl/eos_follow_case_fittest.stl` is just the **two end walls** with their openings (USB at one end, RJ45 + SD at
the other), plus a strip of floor. It prints in about 15 minutes. Hold each piece against the boards: if the
connectors line up with the holes, print the real case. If not, adjust the values and print the test again.
This avoids wasting a 2-hour print on a wrong measurement.

![fit test](preview/fittest.png)

## Layout

- End A: micro-USB (power)
- End B: RJ45 Ethernet + microSD slot (with finger notch)
- Lid: vents over the Teensy, engraved "EOS FOLLOW"; four stick-on 8 mm rubber feet fit the recesses underneath

![assembly](preview/assembly.png)

## Before printing: measure

The board dimensions in `eos_follow_case.scad` are nominal values from memory, **not measured**. Check
them with calipers, especially the Ethernet board (`mj_l`, `mj_w`, `jack_w`, `jack_h`, `jack_overhang`,
`mj_standoff`) and `teensy_lift` if your Teensy has pins soldered underneath.

Then print `stl/eos_follow_case_fittest.stl` first (only the two end walls, ~15 min) and hold it against the
boards to check the USB, SD and RJ45 openings.

## Files

| file | |
|---|---|
| `eos_follow_case.scad` | source; open in OpenSCAD, change parameters in the Customizer |
| `stl/eos_follow_case_base.stl` | base, print as is |
| `stl/eos_follow_case_lid.stl` | lid, already flipped (top face on the bed) |
| `stl/eos_follow_case_fittest.stl` | quick fit test of the port openings |
| `eos_follow_rack_1u.scad` | 19" 1U rack version (uses the case file) |
| `stl/eos_follow_rack_1u_centre.stl` | rack centre part with the box; use `eos_follow_case_lid.stl` as its lid |
| `stl/eos_follow_rack_1u_wing_left.stl`, `…_wing_right.stl` | rack wings with the ears |

The STLs also import into SolidCraft or any slicer.

## Print settings

PLA or PETG, 0.2 mm layers, 3 walls, 20 % infill, no supports (the openings are small enough to bridge).

## 19" 1U rack version

`eos_follow_rack_1u.scad` puts the same box behind a 1U front panel. The base is fused to the back of the
panel with **end B (RJ45 + microSD) facing forward** through a window. Micro-USB power is at the back. The lid
is the normal case lid, and it comes off upwards once the panel is out of the rack.

A 483 mm panel does not fit a printer bed, so the panel is in **three parts, each ≤ 163 mm**: left wing, centre
(with the box), right wing. They join with flanges behind the panel: **4 × M3 × 10 screws + nuts** (the nut traps
are printed in). Slots for the rack screws are standard: 465.1 mm × 31.75 mm.

![rack panel](preview/rack_assembly.png)
![front window](preview/rack_front_window.png)
![centre from the back](preview/rack_centre_back.png)

Print all three standing up, as they are in the STL (bottom flange on the bed, panel vertical). No supports:
the top lip is 45°. Board dimensions come from `eos_follow_case.scad`, so measure and change them there, then
re-render both files. Move the box sideways with `box_offset`.

## Re-generate after changing parameters

```sh
cd hardware/case
for p in base lid fittest; do openscad -o stl/eos_follow_case_$p.stl -D "part=\"$p\"" eos_follow_case.scad; done
openscad -o preview/assembly.png --imgsize=1400,1000 --viewall --autocenter --colorscheme=Tomorrow \
  --camera=0,0,0,55,0,35,0 -D 'part="assembly"' eos_follow_case.scad
for p in centre wing_left wing_right; do openscad -o stl/eos_follow_rack_1u_$p.stl -D "part=\"$p\"" eos_follow_rack_1u.scad; done
openscad -o preview/rack_assembly.png --imgsize=1600,700 --colorscheme=Tomorrow \
  --camera=241,-520,330,241,30,0 eos_follow_rack_1u.scad
```
