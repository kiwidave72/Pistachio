# Pistachio Toolpath

What the G-code reader and the 3D view need for printers with 5 axes, based on the G-code that [Manifold](Pistachio-Manifold.md) writes. This is a list of what to think about, of 1 January 2027. Nothing here is built, and everything is **proposed**.

How the view works today is in [Pistachio-Core](Pistachio-Core.md#g-code-in-the-3d-view). The planned toolpath format with arcs and splines is in [Pistachio-STEP](Pistachio-STEP.md#the-new-toolpath-in-detail).

## What 5-axis G-code looks like

From a leaning block that Manifold 0.17.1 sliced for a Voron Trident with a tilting bed:

```text
; TYPE:Outer Wall
G1 X18.7590 Y2.3681 Z19.9578 A-0.280 B-18.674 E0.002690
```

- **X, Y and Z are the place on the part**, and not where the motors are. So the lines already have the right shape.
- **A and B are the tilt of the bed**, in degrees. Another printer uses B and C.

## What happens today

`GcodeToolpathLoader` was run on three files from Manifold: 3 axes, a tilting bed, and a tilting and turning bed. They all load, and the places are right. The rest is lost:

| In the file | What Pistachio does | Result |
| --- | --- | --- |
| `; TYPE:Outer Wall` | Looks for `;TYPE:`, without the space, and for PrusaSlicer's names | Every line is "Other", in grey |
| `;HEIGHT:`, and no `;WIDTH:` | Ignores the height, and finds no width | Lines are drawn only 0.1 mm wide |
| `A`, `B`, `C` | Ignored | No tilt |
| `G93`, where `F` is a time and not a speed | Reads `F` as mm/min | Wrong speeds, 958 mm/s in the test |
| `T0`, `T1` | Ignored | No way to see which toolhead prints |
| 0, 0 is the middle of the bed on Manifold's 5-axis presets | The plate has it at the front left corner | The print should show at a corner of the plate. This follows from the code and was not looked at |

The first two rows also matter for flat prints.

## What has to change

### The toolpath

`ToolpathSegment` has two points, a speed, a width and a kind. It needs:

- **The direction of the nozzle at both ends**, compared to the part. Not A, B or C, because they mean something else on every printer. The reader turns the angles into a direction.
- **The height of the line.** It changes along a curved layer.
- **The toolhead**, and later the filament.

The `toolDirection` in the new format of Pistachio-STEP is one direction for each piece. It has to be one at **each end**, because the bed turns during a line. In the test, the biggest turn between two moves was 24 degrees.

### From angles to a direction

This is how Manifold does it, read from its code. It gives the direction from the nozzle tip up into the toolhead, as seen from the part:

| Kind of printer | Direction (x, y, z) |
| --- | --- |
| Tilting bed, A and B | (-sin B, sin A · cos B, cos A · cos B) |
| Tilting and turning bed, B and C | (sin B · cos C, sin B · sin C, cos B) |

- A printer can have an axis the other way round, and C can have an offset. These are in Manifold's settings, but **not in the G-code**. They have to come from the printer profile, or from a comment that Manifold adds.
- Other slicers may write motor positions for X, Y and Z. Then the whole motion of the printer has to be known. The reader must not guess: if the profile does not say which kind it is, show the lines without the tilt and say so.
- C can go past 360 degrees. Turn through the numbers as they are, and don't shorten 350 to 370 into 10.
- With B at 0, every value of C gives the same direction. That is normal, and not an error.

### Drawing

- **Ribbons lie flat in X and Y today**, and always face up. They have to lie across the nozzle direction. A line on a steep curved layer is otherwise seen from the side and looks thin. A tube or a flattened round shape looks better, but needs more triangles.
- **A line that goes straight up** has no width in the code today, because its sideways direction is worked out from X and Y only.
- **Turning without moving:** the reader drops a move that ends where it starts. Manifold made none in the test, but others may. Keep them, because this is where the toolhead can hit something.

### Layers

- **A layer is not a height any more.** In the test, one layer went up and down by up to 5 mm, and some layers started lower than the one before.
- The slider has to count layers in the order they are printed, and not say "Z = 12.4".
- With curved layers, later ones hide the inside. A cutting plane helps, and so does a slider **along the moves** of a layer.
- With several parts, each has its own layers, and the printer switches between them. A filter for one part helps.

### New things to see

| View | What for |
| --- | --- |
| The nozzle as a small model, moving along the path | The basis for everything below |
| **Part stays still, toolhead tilts** | Looking at the print. This is how the numbers in the file are |
| **Toolhead stays upright, bed tilts** | What really happens on a tilting bed |
| Color by tilt | Where the printer leans the most, and where the tilt jumps |
| Color by layer height, speed or flow | Curved layers vary all the time |
| Small lines for the nozzle direction | A quick check, without playing it |
| Gravity | With a tilted bed, "down" changes. Overhangs have to be judged by that |
| Lines near the limit of an axis | The printer may slow down or stop there |

### Collisions

With a flat print, only what is above the layer matters. With 5 axes the toolhead can hit the bed, the part, the frame or a dock.

1. First show the **collision shape** of the toolhead, a simple cone with steps. It is in [the Manifold settings](Pistachio-Manifold.md#settings-next-to-each-other).
2. Then check it against the bed and what is already printed, and mark the lines that touch.
3. Then use the [digital twin](Pistachio-Twin.md), with docks, tophat and frame.

Until this is there, a clean picture does not mean that a print is safe. The view should say so.

## Size and speed

- Manifold writes very short lines, about 0.5 mm. A leaning block of 20 mm gave 133,000 lines and an 11 MB file. A big part will have many millions.
- A direction at both ends adds 24 bytes to the 44 that a segment uses now. Points that are shared between lines would save more than that.
- Build the shapes on the graphics card from the two points and directions, instead of storing four corners for each line.

## Order of work

1. **Read Manifold's flat prints correctly:** the kinds of line, a width worked out from `E`, the length and the height, the toolhead, and the place of 0, 0.
2. **Read the angles** and store the direction. Reading `G93` belongs here.
3. **Draw ribbons across the nozzle direction.**
4. **Play the moves** with a nozzle model, and a slider along the path.
5. **The two views:** part still, or bed tilting.
6. **Colors** by tilt, height, speed and flow.
7. **Collisions.**

Kinds of line to add: wave overhang, which Manifold prints without supports, and scarf seam, where a wall starts and ends with a slope.

Step 2 is best done together with the new toolpath format, so that the format changes only once.

## Open questions

- Is a tilting bed (A and B) the first 5-axis printer, or a tilting and turning one (B and C)?
- Which of the two views should open first?
- Can a print be sent to a real 5-axis printer before collisions are checked?
