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

The STLs also import into SolidCraft or any slicer.

## Print settings

PLA or PETG, 0.2 mm layers, 3 walls, 20 % infill, no supports (the openings are small enough to bridge).

## Re-generate after changing parameters

```sh
cd hardware/case
for p in base lid fittest; do openscad -o stl/eos_follow_case_$p.stl -D "part=\"$p\"" eos_follow_case.scad; done
openscad -o preview/assembly.png --imgsize=1400,1000 --viewall --autocenter --colorscheme=Tomorrow \
  --camera=0,0,0,55,0,35,0 -D 'part="assembly"' eos_follow_case.scad
```
