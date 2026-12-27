# Test Parts

## non-planar-test

A part for testing non-planar (curved layer) slicing on a 3-axis printer. It is 100 × 50 × 15 mm, with a flat bottom and no supports. The STEP and STL files come from the same shape: the STEP file holds the exact curves, the STL file stays within about 0.02 mm of them.

![Flat and curved layers on the test part](non-planar-test.png)

The picture is calculated from the shape. Pistachio cannot slice curved layers yet.

| Feature | What it tests |
| --- | --- |
| Hill, 3 mm high | Stair steps with flat layers, none with curved layers |
| Hollow, 3 mm deep | The nozzle moving down into a surface without scraping its sides |
| Flat back of the top, at 12 mm | Flat areas stay flat, and join the curved areas without a seam |
| Straight hole through the slope of the hill | Holes and inner walls on a curved layer. The hole must stay round and upright |
| Front wall cut through the hill and the hollow | The curved layers can be seen from the side |

What it asks of the slicer and the printer:

- The steepest slope is about 14 degrees.
- The surface rises at most 3 mm above the nozzle tip within 25 mm of it, and 6 mm across the whole part. Compare this with the space around your own nozzle before printing.
- If all layers bend evenly from the bed up, a 0.2 mm layer becomes 0.15 mm under the hollow and 0.25 mm under the hill. That is too thick for a 0.2 mm nozzle, so use 0.4 mm.

Sliced flat at 0.2 mm, it should give 74 layers with paths, plus an empty one exactly at the top, and 147 closed loops. The slicer also reports about 27 open chains. Those are specks shorter than 0.05 mm around the hole and the rounded corners, not gaps in the part.

To change the shape, edit and run `make_non_planar_test.py`. For example, this makes a part twice as steep (about 28 degrees), for testing collision checks:

```
python make_non_planar_test.py --height 5.9 --name non-planar-test-steep
```

## pistachio-cube

Two 30 mm cubes for testing dimensions and printing with several tools or colors. They have the size of the Voron design cube. Each has three parts, one for each color, that fit together without gaps or overlaps.

![The emblem cube and the caged nut](pistachio-cube/pistachio-cubes.png)

| Cube | Parts | What it tests |
| --- | --- | --- |
| Emblem cube | body, shell, kernel | Flat sides for measuring, a 12 mm hole through Z, colors that meet flush (front and back) and stand free (left and right) |
| Caged nut | cage, shell, kernel | Three separate shapes on one layer, 0.9 mm gaps between shell and kernel, pointed windows and a 45 degree roof inside |

An overhang check of the shapes found no need for supports. Nobody has printed them yet.

| Files, in `pistachio-cube` | |
| --- | --- |
| `emblem-cube-*.stl`, `caged-nut-*.stl` | One STL for each color. All parts of a cube share one origin, so they fit when they are at the same position |
| `*-one-color.stl` | The cube in one piece, for a printer with one tool. On this emblem cube, the emblem on the front and back is sunk 2 mm |
| `emblem-cube.3mf`, `caged-nut.3mf` | The three parts with their colors, for other slicers |
| `emblem-cube.step`, `caged-nut.step` | The exact shapes |
| `pistachio-cubes.json` | A Pistachio workspace with the emblem cube on plate 2 and the caged nut on plate 3, parts in place. Set the STL folder to `Assets/TestParts` first. Arranging a plate moves its parts apart, and opening a workspace arranges the current plate. That is why plate 1 is empty. Make it the current plate before you open the file a second time |

Pistachio cannot print these in several colors yet: it has no way to give a part a tool. It also counts layers from the bottom of each part, not from the plate. The kernel of the caged nut starts at 5 mm, but its first layer is put together with the first layer of the cage.
