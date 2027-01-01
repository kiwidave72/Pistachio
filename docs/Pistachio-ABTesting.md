# Pistachio A/B Testing

How Pistachio slices the same build plate with two slicers, compares the results, and gives them to whatever wants to show them.

**From Dave:** a plugin manages the A/B tests and returns the results, for visualization and comparison. PrusaSlicer is run from its command line.

**Built:** the plugin, the G-code reader, the comparison, matched settings, testing a folder of models, and the command line. **Proposed:** showing the results in the app, and everything under [Next](#next).

## How it fits together

```text
  pistachio_cli        the app (proposed)
        |                    |
        +---------+----------+
                  v
   ports::IAbTestService, in pistachio_abtest
        |                             |
        v                             v
A: ports::ISliceService      B: ports::IExternalSlicer, in pistachio_prusa
   (Kinetica)                         |
        |                             v
        |                          G-code --> GcodeToolpathLoader
        v                             v
     Toolpath  ---> comparison <--- Toolpath
                        |
                        v
          AbTestResult and the files of the test
```

- `pistachio_abtest` is a service plugin, so it has no ImGui or OpenGL and also works from the command line.
- It knows the other slicer only by its interface. Prusa's settings stay in `pistachio_prusa`.
- The G-code reader is in `src/adapters/loaders`, so that other parts of Pistachio can use it too.
- A test does not change the toolpath that the app is showing. `ISliceService::start()` can now give its result to the caller, instead of to the toolpath store.

## Running a test

From the Pistachio folder:

```text
pistachio_cli workspace.json --plate "Plate 1" --prusaslicer <PrusaSlicer.exe> --ab my-test
pistachio_cli workspace.json --plate "Plate 1" --ab my-test --ab-gcode saved.gcode
```

The second form compares with G-code that was saved earlier, and does not run PrusaSlicer.

**Only PrusaSlicer 3.0 or later** is used for A/B tests (**from Dave**), because older versions store their profiles in another way.

### The same settings on both sides

By default PrusaSlicer gets Pistachio's layer height, line width, number of walls, infill and number of solid layers, and prints nothing that Kinetica can't make yet, such as supports and gap fill. Everything else comes from the Prusa profile. The overrides are in `PrusaSettings.cpp`.

- Pistachio's settings are those of [the profile of the plate's project](Pistachio-Profiles.md#the-profile-of-a-project), with its overrides.
- `--nozzle 0.4` and `--layer-height 0.2` change our settings for one run. The line width follows from the nozzle size.
- The nozzle of the Prusa profile is a part of the preset name, and is not changed. Use the same size.
- `--ab-own-settings` uses the Prusa profile as it is.

### Many models

```text
pistachio_cli --ab-models <STL folder> --ab my-test --nozzle 0.4 --prusaslicer <PrusaSlicer.exe>
```

This tests every STL in the folder and the folders in it, each on a plate of its own, and prints one line for each model. Each model gets a folder with the files above, and `summary.json` has the numbers of them all. A model that can't be tested does not stop the others, but the exit code is then 1. The bed size has to be that of the Prusa printer, or PrusaSlicer refuses parts that are off its bed.

| File in the folder | Holds |
| --- | --- |
| `result.json` | Every number of the comparison, layer by layer, and Pistachio's own profile settings |
| `a.toolpath` | Pistachio's toolpath, in its binary format |
| `b.gcode` | PrusaSlicer's G-code. Not there with `--ab-gcode` |
| `b.settings.json` | Every setting that PrusaSlicer used. Not there with `--ab-gcode` |

Slicers that disagree are a result, not an error, so the exit code is still 0.

From code, call `IAbTestService::start()` and wait for the event `abtest.finished`. `latest()` then has the result, with both toolpaths, or the reason why the test failed.

## What is compared

| Compared | How |
| --- | --- |
| Layers | Matched by height, not by number. A missing layer does not shift the rest |
| Lengths | How far the nozzle moves for outer walls, inner walls, infill, solid layers, support and travel. For the whole print and for each layer |
| Number of loops | Outlines and holes in each layer. A loop inside another one is a hole |
| Outlines, holes and inner walls | Each on its own: the distance between the walls of both slicers, every 0.5 mm along the wall and in both directions. The average, the biggest and where that is, and the part that is **the same**, which means less than 0.05 mm apart |
| Solid layers | If the same area is filled: the part of the solid lines with a solid line of the other slicer within 0.5 mm. Bridges and top layers count as solid. The lines themselves don't start at the same place, so they are not expected to line up |
| Slicing time | Of each slicer |
| Speeds | The average speed asked for in outer walls, inner walls, infill and solid layers, without speeding up and slowing down |
| Filament in the lines | In mm of filament, added up over the printed lines of both toolpaths. Without what the start G-code uses |
| Print time and all filament | Only from PrusaSlicer. Ours need travel moves and acceleration first. PrusaSlicer's filament number is lower than its lines, because this profile has `used_filament_compensation` 0.95 |

**Reading the wall distance:** it is measured between the middles of the lines. If the slicers use different line widths, half of the difference is expected. With 0.224 and 0.45 mm lines that is 0.11 mm. Distances over 2 mm count as 2 mm, for example where a wall is missing.

## What the first test showed

This was on 27 December 2026, before the rule to use only PrusaSlicer 3.0. The body of the emblem cube, against PrusaSlicer 2.7.2 with the same nozzle, line width, layer height, wall count and infill density:

| | Pistachio | PrusaSlicer |
| --- | --- | --- |
| Layers | 149 | 150 |
| Outer walls | 27.49 m | 27.47 m |
| Inner walls | 80.25 m | 81.96 m |
| Infill | 89.25 m | 94.25 m |

The outer walls are 0.015 mm apart on average. The big differences had one cause: **Kinetica cut at the top of each layer, and PrusaSlicer in the middle.**

- On the 45 degree edges at the bottom and top, the walls were half a layer, 0.1 mm, apart.
- At 3.4 mm two slots began one layer earlier in Kinetica, so their walls were missing in PrusaSlicer.
- The last layer was lost.

This is fixed: both now [cut in the middle](Pistachio-Slicer.md#planar). The same test then gives 150 layers in both, and outer walls that are 0.002 mm apart on average.

## The first test with speeds and filament

On 2 January 2027, with PrusaSlicer 3.0.0-beta1, the [profiles for the CORE One](Pistachio-Profiles.md#profiles-for-the-core-one) and matched settings:

| | Cube, 20 mm: Pistachio | PrusaSlicer | Voron `z_drive_main_a_x2`: Pistachio | PrusaSlicer |
| --- | --- | --- | --- | --- |
| Filament in the lines | 1656 mm | 1685 mm | 25.01 m | 25.73 m |
| Wall speed | 56.1 mm/s | 58.2 mm/s | 59.8 mm/s | 59.8 mm/s |
| Infill speed | 55.9 mm/s | 58.4 mm/s | 100.0 mm/s | 100.0 mm/s |
| Solid layer speed | 75.8 mm/s | 76.1 mm/s | 80.7 mm/s | 80.5 mm/s |

- **Filament:** Pistachio pushes 1.7 % and 2.8 % less. Most of that is because PrusaSlicer's infill lines are 4 to 6 % longer, and on the Voron part its solid lines too. The rest is not explained yet. The walls are equally long.
- **Speeds on the cube:** its layers are too short, so both slow down. Pistachio is a little slower, because PrusaSlicer also counts the time for travel.

## The walls of 25 models

4 test parts and 21 Voron parts, against PrusaSlicer 3.0.0-beta1 with a 0.4 mm nozzle, 0.2 mm layers and 4 walls. Each [wall fix](Pistachio-Slicer.md#walls) was tested on top of the ones before it. The scores are the lowest and highest of the models:

| | Layers with other loops | Outlines the same | Holes the same | Inner walls the same |
| --- | --- | --- | --- | --- |
| Before | 64 | 96.6 to 100 % | 95.7 to 100 %, one part 0 % | 32 to 46 % |
| Walls join where the material is thin | 7 | 96.0 to 100 % | 94.6 to 100 %, one part 0 % | 30 to 69 % |
| Distance between walls | 7 | 96.0 to 100 % | 94.6 to 100 %, one part 0 % | 90 to 100 % |
| Sharp corners | 6 | 99.8 to 100 % | 100 %, one part 0 % | 99.6 to 100 % |
| Narrow gaps closed | 1 | at least 99.96 % | 100 % | at least 99.94 % |

Known differences that are left:

- `pulley_jig` at 3.2 mm: a hole and an outline that almost touch are one loop in PrusaSlicer and two in Kinetica. The lines are in the same place.
- `z_motor_mount_a_x2` at 10.4 mm: the part has flat faces exactly in the middle of the layer. Kinetica gets the shape below them, and PrusaSlicer another one.
- `pinda_adapter` at 9.6 mm: a slit of about 0.1 mm, right at the limit, is open in Kinetica and closed in PrusaSlicer.

## The solid layers of 25 models

The same models and settings, with 20 % infill and 4 solid layers at the top and bottom:

| | Lowest score | Solid lines without a match |
| --- | --- | --- |
| Solid near missing material | 61.6 % | 11.6 % |
| Also solid near a wall that moves sideways | 87.1 % | 3.3 % |
| Bridges | 87.5 % | 2.9 % |

Kinetica makes 130 m of bridges and PrusaSlicer 122 m. Of the 245 bridges with more than 50 mm of line, 221 have the same direction.

What is left:

- **Narrow strips**, the biggest part. The slicers don't keep the same ones when they are about one line wide.
- **One layer further:** in some places PrusaSlicer starts solid a layer earlier, or bridges a second layer.
- **Direction:** 24 small bridges, mostly over air, for example `a_drive_frame_lower` at 1.2 mm.

Our infill is 12 % longer in total. It follows the walls for longer than PrusaSlicer's.

The work on the slicer is paused here (**from Dave**). These differences are also on the list in [Left to do](Pistachio-Slicer.md#left-to-do). Only a 0.4 mm nozzle with 0.2 mm layers has been tested with this many models.

## Traps

- **Parts that touch.** PrusaSlicer gets the whole plate as one object, but Kinetica slices each part on its own and gives each its own walls. The three color parts of the emblem cube have 42.6 m of outer walls in Kinetica and 25.3 m in PrusaSlicer. Test one part, or parts that don't touch, until the adapter sends separate parts.
- **Editing during a test.** The slicers run one after the other, so don't change the plate until the test is finished.
- **Where it runs.** PrusaSlicer 3.0 is only on Dave's laptop, so the tests run there and not in the cloud.
- **G-code from other slicers.** Only text G-code with PrusaSlicer's comments can be read.
- **PrusaSlicer's overhanging walls** can be outer or inner walls, it does not say which. They are counted separately. A Pistachio wall next to one is not reported as missing.

## Next

All proposed, in this order:

1. **Show the results in the app.** An A/B Test window with a button, the numbers side by side, and a list of layers with the biggest difference first. Clicking a layer shows both toolpaths on top of each other in the 3D view, one color for each slicer, and marks where the walls are furthest apart. Each slicer can be hidden. This is a UI plugin of its own, which only uses `IAbTestService`. The 3D view needs to learn to show two toolpaths, because it has room for one today. Until then, **File > Open G-code** can show the `b.gcode` of a test, but not `a.toolpath`.
2. **Earlier tests.** Open a saved test again, and see if a change in Kinetica brought it closer.
3. **Several settings in one run.** For example to try three wall counts, or to compare Kinetica with itself before and after a change.
4. **Limits that fail a test.** For example "walls at most 0.05 mm apart", for the automatic tests in [Pistachio-Automation](Pistachio-Automation.md#automatic-tests).

## Open questions

- Which differences matter most to you: the shape of the walls, print time, or filament? Print time needs travel moves and acceleration first.
- Should A and B be free to choose, so that Kinetica can also be compared with itself? The plugin always uses Kinetica as A today.
