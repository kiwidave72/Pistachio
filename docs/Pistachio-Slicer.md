# Kinetica Architecture

## Overview

**Kinetica is a Spatial Motion Engine, not a slicer** (**from Dave**). It turns the shape of an object into a toolpath with every detail of the print, and that toolpath can then be used to print with filament.

Slicing has three steps (**from Dave**): each part, then the whole bed, then the G-code. This document covers all three, see [Kinetica and the slicer engine](#kinetica-and-the-slicer-engine).

A toolpath can be used for:

- Planar G-code
- Non-planar toolpaths
- 5-axis toolpaths
- Streaming motion systems
- Simulation backends

Kinetica makes flat toolpaths today, with walls, infill, solid layers and bridges. That is most of step 1. Of step 2 it sets the extrusion amounts, speeds, temperatures and fan, but plans no travel. Step 3 is not built, so there is no G-code yet. [Pipeline Overview](#pipeline-overview) lists what is built, and [Left to do](#left-to-do) what is not.

It is for CoreXY printers with a single toolhead. Another type of printer gets a plugin of its own (**from Dave**), see [One plugin for each type of printer](#one-plugin-for-each-type-of-printer).

Sections marked **Proposed** are not decided yet.

The architecture follows a compiler-style pipeline:

```text
CAD
 ↓
Geometry
 ↓
Topology
 ↓
Motion
 ↓
Backend
```

---

# Kinetica and the Slicer Engine

**Slicing has three steps (from Dave, 28 December 2026):**

| Step | What it does | Status |
| --- | --- | --- |
| 1. Each part | Goes over each part on its own, and looks at repairing it for further processing | Layers, walls, infill, solid layers and bridges are built. So are small repairs of layers, but not of the mesh |
| 2. The whole bed | Looks at all parts together, to print them in an optimised way: speeds, travel distance, seam locations, and when to change tools | [Flow, speed and cooling](#flow-speed-and-cooling) are built. The rest is not |
| 3. G-code | Turns all that into G-code | Not built |

```text
STL (STEP later)
      |
      v
1. each part:       repair, layers, walls, infill, supports
      |
      v
2. the whole bed:   order, travel, seams, tool changes, speeds   <--- the chosen printer
      |
      v
3. G-code
```

**CoreXY comes first (from Dave).** Printers that can tilt the bed or the toolhead are needed too, but [later](#later-tilting-the-bed-or-toolhead).

**Also from Dave, about Kinetica:**

- It is the Spatial Motion Engine, and only comes up with the toolpath. That needs all the details of a printed object, including supports and the interfaces of the supports if they are needed.
- Its input is STL files and STEP files. Both reach it as triangles today.
- It might need to look at how stable an object is while it is printed, and if it needs extra supports so that it does not fall over. Purge towers are a great example of structures that can fall over and fail a print.
- One part of it does not need to know much about the printer's profile, and the other does: how many toolheads there are, and how they are docked or changed. Steps 1 and 2 follow the same line.

**Who does step 2 is open.** Dave first gave speeds, start and end locations, flow and tool changes to a separate **slicer engine**, which works from Kinetica's toolpath. In the three steps they come before the G-code, as a part of planning the bed. **Proposed:** Kinetica does steps 1 and 2, because planning motion is its job, and step 3 is a small G-code writer for each type of printer.

## What each step does (Proposed)

| Step | Work | Phases |
| --- | --- | --- |
| 1. Each part | Check and repair the mesh. Find overhangs and spots that are not stable. Make the layers, walls, infill, supports and brim | 0 to 6 |
| 2. The whole bed | Put the parts together by height. Choose the print order, travel, seams, tool changes, the purge tower and the skirt. Set speeds, acceleration, flow, temperatures and fan. Check that everything fits and nothing collides | 7 and 8 |
| 3. G-code | Write it out for the printer, with its start and end code. No choices are made here | 9 |

- **Speeds belong in step 2**, because the best order and the cooling time of a layer both depend on them. The flow limit does too, because it caps the speed.
- **Step 1 does not read the printer profile.** It needs a few print settings, such as layer height, line width and number of walls.
- **One exception to the order:** supports that would run into a neighbouring part can only be found in step 2. They then have to be made again.
- **Stability starts as a check of the shape.** At each height, look at the area that touches the plate, where the centre of mass is, and how tall the print is by then. The answer can be a brim or extra supports. A purge tower is placed in step 2, so it is checked there. Fast moves push on a tall print too, so step 1 may have to pass on a limit, such as "slower above 80 mm".

## What this asks of the code

- **Putting parts together** happens at the end of phase 6b today, by layer number. Step 2 has to do it by height, see [Known gaps](#known-gaps-in-the-built-phases).
- **Loops are not marked.** A layer is a flat list of lines. To choose a seam, step 2 must know which lines form one loop, and which part they belong to.
- **Step 1 gives every line the amount 1**, because a line with 0 counts as travel. Step 2 fills in the real amount and the speed, see [Flow, speed and cooling](#flow-speed-and-cooling).
- **Order between toolheads has no place.** `ToolheadToolpath` holds one toolpath for each toolhead, but nothing uses it, and it does not say when to change.
- **Kinds of line are ready.** The format already has support, support interface, skirt and wipe tower.

## Later: tilting the bed or toolhead

**From Dave:** this needs to be done, but not now. CoreXY has to work first. It might take several passes of generating layers to get an optimised toolpath for tilting beds and toolheads.

**Proposed**, to be worked out then:

- The tilt changes the direction of the layers, so it has to be chosen before step 1 makes them. The plugin for that type of printer would say how far it can tilt.
- With several passes, step 1 makes layers for a first choice of tilt, step 2 judges the result, and step 1 runs again with a better choice.
- Tilting can replace supports. Overhangs can be found before there are layers, from the slope of the triangles.

See also [Non-Planar and Multi-Axis](#non-planar-and-multi-axis).

---

# Core Concepts

## Project

One of the projects in a workspace.

Contains:

- Asset Library
- Build Plates
- Shared Profiles
- Generated Outputs

Today a project has its build plates and [its profile](Pistachio-Profiles.md#the-profile-of-a-project), which is a choice of shared profiles with overrides. The STL library is shared by the whole app, and generated outputs are not kept.

```text
Project
├── Assets
├── Build Plates
├── Profiles
└── Outputs
```

---

## Build Plate

Primary unit of work.

Every Kinetica operation runs against a single build plate.

```text
Build Plate
├── Model A
├── Model B
└── Model C
```

A project may contain multiple build plates.

Each build plate can generate independent output.

Its size comes from the settings, see [Pistachio-Core](Pistachio-Core.md#build-plate-size-and-grid).

Hidden plates and hidden parts are not sliced: the import phase leaves them out. See [Hiding parts and plates](Pistachio-Core.md#hiding-parts-and-plates).

---

## Model

Represents imported geometry.

Supported formats:

- STL
- STEP, planned. See [Phase 0](#phase-0--import)

A model may contain one or more geometries.

---

## Geometry

Triangulated mesh data.

```cpp
Geometry
{
    Vertices
    Triangles
}
```

All slicing operations ultimately work against geometry.

---

# Pipeline Overview

The phase numbers match the ones in the code (`src/adapters/plugins/ToolpathEnginePlugin`).

| Phase | What it does | Status |
| --- | --- | --- |
| 0 Import | Collects the geometry of every part on the plate | Built for STL, and for STEP files as fine triangles. **Needed soon (from Dave):** the true curves of a STEP file |
| 1 Validation | Counts mesh errors. Does not fix them | Built |
| 2 Acceleration | Sorts triangles by height, so each layer only checks nearby ones | Built with Z-buckets. **Needed soon (from Dave): a BVH as well** |
| 3 Slicing | Cuts the mesh into line segments at each layer | Built, planar only |
| 4 Extraction | Joins the segments into closed loops | Built |
| 5 Topology | Works out which loops are outlines and which are holes | Built |
| 5R Topology repair | Replaces a broken layer with a copy of its neighbor | Built |
| 6a Walls | Generates the wall paths | Built |
| 6b Infill | Fills the inside, then combines all parts into one toolpath for the viewer | Built |
| 6c Solid top and bottom layers | Fills the first and last layers of a surface completely, as bridges where nothing holds them | Built |
| 6d Supports | Holds up overhangs | Planned |
| 6e Skirt or brim | Primes the nozzle, or helps the part stick to the bed | Planned |
| 7 Motion planning | Orders the paths, adds the travel moves between them, and sets speeds and flow | Flow, speeds, temperatures and fan are built. Order and travel are planned |
| 8 Motion validation | Checks that the machine can follow the paths | Planned |
| 9 Backend compilation | Writes G-code or other machine output | Planned |

**Needed soon:** the true curves of STEP files and a BVH, for better curves. See [Better curves](#better-curves-needed-soon).

So phases 0 to 6c run today, all for step 1, and a part of phase 7. Phases 7 and 8 are step 2 and phase 9 is step 3, see [What each step does](#what-each-step-does-proposed). The order of 6d and 6e is **proposed**.

## Which settings each phase uses

| Phase | Depends on |
| --- | --- |
| 0 Import | The mesh, and the part's position, rotation and scale |
| 1 Validation | Nothing else |
| 2 Acceleration | Layer height |
| 3 Slicing | Layer height, first layer height. Both must be at least 0.01 mm, or slicing stops with a message |
| 4, 5, 5R | Nothing else |
| 6a Walls | Wall count, nozzle size, extrusion width |
| 6b Infill | The walls, nozzle size, extrusion width, infill density, infill angle |
| 6c Solid layers and bridges | The walls and infill of the layers around it, number of top and bottom layers, layer heights, and all settings of 6b |
| 7 Flow and speed | The finished toolpath, and the settings in [Flow, speed and cooling](#flow-speed-and-cooling) |

Phases 0 to 5R never look at the nozzle. 6c runs inside the same step as 6b in the code. [Preparing parts early](#preparing-parts-early) builds on this.

## Nozzle size

- Line width is nozzle size × extrusion width %. The defaults are 0.2 mm and 112%, which gives 0.224 mm.
- Infill uses that width for its spacing. Walls are [a little closer together](#walls).
- They come from the toolhead of the plate's project, see [The profile of a project](Pistachio-Profiles.md#the-profile-of-a-project).
- Only the first toolhead's nozzle and extrusion width are used, although each toolhead has its own settings. Nothing records which toolhead prints a part.

## Known gaps in the built phases

- **Infill choice:** the infill type setting is read, but only rectilinear exists. Any other name is refused with a message.
- **Parts that start above the plate:** each part's layers are counted from its own lowest point, and parts are combined by layer number and not by height. So a part that starts at 5 mm lands in the first layers. This also stands in the way of printing one object made of several parts, such as the [Pistachio cubes](../Assets/TestParts/README.md#pistachio-cube).
- **Meshes are not repaired:** see [Phase 1](#phase-1--validation).

## Left to do

**From Dave, 2026-12-27:** stop after bridges for now. This is what is left before Pistachio can make a print like PrusaSlicer's. The order, and what a first print needs, are **proposed**.

### Better curves, needed soon

**From Dave, 28 December 2026:** we need these soon. The goal is better looking parts, with better toolpaths for curves, and better support for modern G-code for curves.

| What | Status |
| --- | --- |
| [Z-buckets](#built-z-buckets) and a [BVH](#planned-bvh), both | Z-buckets are built, the BVH is not |
| [STEP files](#planned-step-files) | They open as fine triangles. Their true curves are [planned](Pistachio-STEP.md#steps), not built |

**Also from Dave:** a STEP file holds a true mathematical object, and curves can be derived from it.

**What the research found** ([Smoother curves from STEP files](https://claude.ai/artifact/Ua2ZsZqZuCdKMGchXe8NEj), calculated and run through Kinetica's own code, nothing was printed):

- **STEP files help most, already with finer triangles.** Our first loader allowed triangles that are 0.1 mm off the real curve, and PrusaSlicer 0.005 mm. The STEP plugin now uses 0.005 mm too, and 0.05 mm for very large files. With 0.005 mm, the wall of a cylinder with a radius of 5 mm went from 0.036 mm off to 0.006 mm.
- **A BVH does not make flat layers smoother.** It finds the same triangles as the Z-buckets. It is needed for tilted and curved layers, and for collisions.
- **Arcs in the G-code** mostly make the file smaller on the CORE One, see [Curves in the G-code](#curves-in-the-g-code).

**Proposed:**

1. **The toolpath can hold lines, arcs and splines** from the start, so that curves are not lost on the way. Today it only holds straight lines, and so do the walls.
2. **The G-code writer turns them into what the printer handles best:** fine lines or arcs today, and splines if a printer has them.
3. **Keep the triangles, and add the curves.** Fine triangles are built. Next, each triangle remembers its STEP face, and the true curve comes from that face. Cutting the exact surfaces directly was much slower in the tests. The plan is in [Pistachio-STEP](Pistachio-STEP.md#the-plan-in-short).

**Proposed order of work:** STEP files with fine triangles (done), the first print with fine lines, arcs as an option, then the BVH. The steps for the true curves are in [Pistachio-STEP](Pistachio-STEP.md#steps), and the new toolpath is best done before the first G-code writer. This puts the BVH later than the "soon" Dave asked for, and Dave has not answered yet. The first print does not need any of this.

Curves also matter for [smooth and quiet motion](#smooth-and-quiet-motion), and for [infill](#infill-made-from-curves).

### The three steps

The lists follow the [three steps](#kinetica-and-the-slicer-engine), for a CoreXY printer with a single toolhead.

**Step 1: each part**

| What | First print? | Why |
| --- | --- | --- |
| Repair of the mesh | Open | **From Dave:** step 1 looks at repairing the part. Today only layers are repaired, in phases 4 and 5R. A clean STL prints without it |
| Brim (6e) | Yes, or a skirt | Helps parts stick |
| Supports and their interfaces (6d) | No | Overhangs are printed in the air |
| Stability check | No | Tall or narrow prints can fall over (**from Dave**) |
| Gap fill | No | Nothing is printed where less than one line fits between the innermost walls |
| Overhanging walls | No | They are not marked, so they can't be printed slower |
| Walls of variable width | No | PrusaSlicer's profile uses them by default (Arachne). The A/B test turns them off |
| More infill types | No | Only straight lines exist. **From Dave:** patterns [made from splines](#infill-made-from-curves) would be a big win against vibration |

**Step 2: the whole bed**

| What | First print? | Why |
| --- | --- | --- |
| Print order, travel moves and retraction (phase 7) | Yes | Paths are not connected yet, and their order is not planned |
| Seams | Yes | Every wall starts wherever its outline starts |
| Acceleration | Yes | There is no setting yet. See [Acceleration and smooth motion](#acceleration-and-smooth-motion) |
| Skirt (6e) | Yes, or a brim | Primes the nozzle |
| Layers matched by height | Only for parts that start above the plate | They are matched by number, see [Known gaps](#known-gaps-in-the-built-phases) |
| Bridge flow, speed and cooling | No | Bridges are printed like other solid lines |

**Step 3: G-code**

| What | First print? | Why |
| --- | --- | --- |
| G-code output (phase 9) | Yes | With the start and end code of the printer |

Extrusion amounts, speeds, temperatures and fan were the first of these to be built, see [Flow, speed and cooling](#flow-speed-and-cooling).

A file that can be printed also needs travel moves with retraction, start and end G-code, and the G-code output. None of this is built.

**To print with several tools or colors**, which is another type of printer than the CoreXY plugin is for

| What | Why |
| --- | --- |
| A toolhead for each part | A part does not say which toolhead prints it |
| Layers matched by height | See step 2 above |
| Tool changes and a purge tower | Step 2 has to choose when to change (**from Dave**), and a purge tower must not fall over |

**Small differences from PrusaSlicer**, found with the [A/B tests](Pistachio-ABTesting.md#the-solid-layers-of-25-models)

- Narrow solid strips: the slicers keep different ones when they are about one line wide.
- In some places PrusaSlicer goes one layer further with solid, or bridges a second layer.
- Some small bridges over air have another direction.
- Bridges over infill: PrusaSlicer seems to end each line on an infill line. Kinetica reaches the same distance everywhere.
- Infill follows the walls for longer. PrusaSlicer stops after 12 mm (`infill_anchor_max`), which may be the reason.
- Flat faces exactly in the middle of a layer: the slicers pick different sides.

---

# Phase 0 — Import

## Goal

Collect the geometry of every visible part on the plate, moved, turned and scaled to its place.

## Input

```text
Build Plate
Loaded meshes
```

## Output

```text
Geometry, one for each part
```

## Built

- Skip hidden parts, and parts whose mesh is not loaded
- Move every vertex to its place on the plate

The STL files themselves are loaded earlier, by the STL library. See [Pistachio-Core](Pistachio-Core.md#mesh-cache-and-folder-scanner).

## Planned: STEP files

**Needed soon (from Dave)**, to get [better curves](#better-curves-needed-soon). The first step is built.

**From Dave:** we also need to look at STEP files, because they have better resolution than STL files. A STEP file holds the exact curves, so we can choose how finely to turn it into triangles, or later derive curves from it without triangles.

**Built so far:** STEP files open as fine triangles, from the library folder or dropped, when the STEP plugin is installed. See [Opening STEP files](Pistachio-STEP.md#opening-step-files). Keeping the exact curves is planned in [Pistachio-STEP](Pistachio-STEP.md#steps). The [test parts](../Assets/TestParts/README.md) come in both formats, for trying this out.

## Deliverables

- ImportPhase

---

# Phase 1 — Validation

## Goal

Find out whether the geometry is clean, before slicing it.

## Input

```text
Geometry
```

## Output

```text
Geometry (unchanged)
Validation Report
```

## Built

- Count degenerate triangles (zero area)
- Count edges that are not shared by exactly two triangles

The report is only printed to the console.

## Planned

- Remove degenerate triangles
- Ensure `triangle[i] < vertexCount`
- Optional: weld duplicate vertices, repair winding

**From Dave:** repairing STL files is for later. Today broken meshes are only handled after slicing: phase 4 closes small gaps, and phase 5R replaces a broken layer.

## Deliverables

- ValidationPhase

---

# Phase 2 — Acceleration

## Goal

Provide fast geometry lookup.

## Input

```text
Geometry
Validation Report
```

## Output

```text
Acceleration Structure
```

## Built: Z-Buckets

Triangles are filed by height, in buckets one layer height tall. A flat layer only looks in one bucket.

Each bucket contains:

```cpp
Bucket
{
    zMin
    zMax

    Triangles[]
}
```

## Planned: BVH

**Needed soon (from Dave):** a bounding volume hierarchy (BVH), and the Z-buckets too. An earlier version of this document said that the BVH replaces them. They are built already, so this was read as adding a BVH next to them. When each one is used is open. The goal is [better curves](#better-curves-needed-soon). The details below are **proposed**.

A BVH is a tree of boxes inside boxes. The outer box holds the whole model, and each box is split into two smaller ones until only a few triangles are left. A search skips every box that the layer does not touch.

| | Z-buckets | BVH |
| --- | --- | --- |
| Works for | Flat layers | Flat, tilted and curved layers |
| Depends on | Layer height, and the part's rotation and scale | The shape of the model only |
| Built | For every part, on every slice | Once for each file |
| Speed for flat layers | Very fast, one lookup | Probably a little slower. To be measured |

It can also help with checking whether the nozzle or toolhead hits a part, clicking on parts in the 3D view, and finding overhangs that need support.

### Sharing it between copies

The BVH is built from the model as it is in the file, before it is moved, turned or scaled. For each part, the layer plane is moved into the model's own space to find the triangles it might cut. This works for any rotation, and for scaling, because a flat plane stays flat.

The cut itself should still use the part's real position on the plate, as it does today. The numbers then come out the same as with the Z-buckets.

Today phase 0 moves every vertex to its place on the plate before phase 2 runs, so phase 2 never sees the original model. It has to be built from the mesh in the mesh cache instead. The triangle numbers are the same in both.

### Adding it next to the Z-buckets

1. Build the BVH inside the acceleration phase, next to the Z-buckets.
2. Slice the Voron parts with both, and check that the segments are identical. Sort the triangles found into file order first: phase 4 starts each loop from the first segment in the list, so a different order can give different loops.
3. Compare the speed. This also helps to decide when to use which.

## Deliverables

- AccelerationPhase

---

# Phase 3 — Slicing

## Goal

Cut the geometry with a sampling field and produce the line segments where they meet. Today the field is a flat plane for each layer.

## Input

```text
Acceleration Structure
Slice Strategy
```

## Output

```text
Segment[] per layer (not joined, in no order)
```

## Slice Strategies

Only planar is built. It is part of `SlicingPhase`, without a strategy interface yet.

### Planar

```text
Z = Constant
```

A layer is printed at its top, but its outline is cut in the middle: the layer from 0.2 to 0.4 mm is cut at 0.3 mm. PrusaSlicer does the same. Cutting at the top, as Kinetica did before, lost the last layer of most parts and put 45 degree walls half a layer off.

- The cut is really 0.001 mm below the middle, because flat faces are often exactly there. The layer then gets the outline below the face.
- A layer is printed if the part reaches its middle. So the print can be up to half a layer taller or shorter than the part.

### Non-Planar

```text
Surface Following
```

### 5-Axis

```text
Position + Orientation Field
```

## Deliverables

- SlicingPhase

Future:

- ISliceStrategy
- PlanarSliceStrategy
- NonPlanarSliceStrategy
- FiveAxisSliceStrategy

---

# Phase 4 — Extraction

## Goal

Join the loose segments of each layer into closed loops.

## Input

```text
Segment[] per layer
```

## Output

```text
Chains per layer (closed loops, and any that stay open)
```

## Tasks

### Endpoint Matching

```text
Segment A end
==
Segment B start
```

### Gap Repair

A loop is closed when it is back at its start, within 0.05 mm. Segments can be shorter than that, so a segment that continues nearer than the start comes first. Otherwise a speck is cut out of the outline, and the rest of it stays open and gets no walls.

Close gaps of up to 0.1 mm. Chains that still do not close are reported, and later phases skip them.

## Deliverables

- ExtractionPhase

---

# Phase 5 — Topology

## Goal

Work out what each closed loop means.

## Input

```text
Closed loops per layer
```

## Output

```text
Contours, each marked as an outline or a hole
```

## Tasks

### Classification

Count how many other loops each loop is inside:

- Even: outer contour, or an island inside a hole
- Odd: hole

## Deliverables

- TopologyPhase

---

# Phase 5R — Topology Repair

## Goal

Catch layers that went wrong in an earlier phase.

## How It Works

Compare the solid area of each layer with the layers directly above and below.

- If the area is less than half, or more than double, the average of the two, the layer is flagged.
- If the two neighbors agree with each other, the layer is replaced with a copy of the closer one.
- If they do not agree, the shape is probably changing for real. The layer is left alone, with a warning.

## Deliverables

- TopologyRepairPhase

---

# Phase 6 — Toolpath IR Generation

## Goal

Convert geometry into machine-independent motion.

## Steps

| Step | Status |
| --- | --- |
| 6a Walls: draw lines inside each outline and around each hole, once for each wall | Built |
| 6b Infill: fill the space inside the innermost wall with straight lines, turned 90° on every other layer | Built |
| 6c Solid top and bottom layers: compare each layer with the ones above and below to find surfaces, and fill those completely | Built |
| 6d Supports: find overhangs and build removable material under them | Planned |
| 6e Skirt or brim: draw loops around the first layer | Planned |

The toolpath format already has move types for skin, support, skirt and travel. Only skin and bridges are produced so far.

## Walls

`WallGenerationPhase` first finds the islands of a layer: each piece of material, with its holes. It then shrinks an island once for each wall, and draws a loop along every edge. The rules are the same as PrusaSlicer's with its classic wall generator:

- **An outline and its holes shrink together.** Where the material between them is too thin for all walls, the loops join instead of crossing. Where not all walls fit, there is no infill either.
- **Distance:** the first wall is half a line width inside the edge. The next ones are `width - layer height x (1 - pi/4)` further in. A line has round sides, so this presses the lines together instead of leaving gaps.
- **Corners stay sharp,** unless the point would stick out more than 3 times the distance.
- **Gaps up to 0.098 mm wide are closed** first, because they are too narrow to print.
- **Outlines are cleaned up** first: points that bend them by less than 0.005 mm are left out. STL slices have many points that almost touch, and moving those gives spikes.

## Infill made from curves

**From Dave, 28 December 2026:** infill patterns made from splines would be a big win. A bed full of parts that all have 40 % infill can vibrate a lot.

Infill is a good place for it: it is hidden, so its shape can be chosen for the motion. Today it has straight lines with a sharp turn at every wall, and many small parts mean many of those turns.

**The trap: tight waves are worse than straight lines.** At 40 % infill and a line width of 0.45 mm, the lines are only about 1.1 mm apart, so a tight wave looks natural there. For a wave that goes 1.25 mm to each side, at a forward speed of 150 mm/s and with an acceleration limit of 3000 mm/s²:

| Length of the wave | Shakes the head at | Acceleration it needs | Fastest speed within the limit |
| --- | --- | --- | --- |
| 5 mm | 30 Hz | 44,000 mm/s² | 39 mm/s |
| 20 mm | 7.5 Hz | 2,800 mm/s² | 156 mm/s |

These are sums for an ideal wave, not measurements. Printers often resonate somewhere from 30 to 100 Hz, so the short wave is slow and also close to that.

**Proposed:**

1. **Long, gentle curves** that flow through the part, side by side. Lines that are only shifted copies come closer together where the curve is steep, which is one more reason to keep it gentle.
2. **Rounded turns** at the walls.
3. **Speed that fits the pattern**, so that wave length and speed together stay away from the frequency where the printer resonates. That frequency would be in the printer profile.
4. **Infill on every second layer, twice as thick**, where the nozzle allows it. That halves the moves. With layers of 0.2 mm it gives lines 0.4 mm thick, which is the most that PrusaSlicer combines by default with a 0.4 mm nozzle. It needs twice the flow, so the flow limit counts.

None of these needs new firmware. They can be compared with straight and gyroid infill from PrusaSlicer, for vibration, print time and strength.

## Solid top and bottom layers

`SolidLayersPhase` splits the space inside the walls into solid parts and a rest for infill. A part is solid if one of the next layers above (`slicer.topLayerCount`) or below (`slicer.bottomLayerCount`) has no material there. It is also solid if a wall of one of those layers runs there, which keeps slopes closed. PrusaSlicer does the same with `ensure_vertical_shell_thickness`.

- The part with nothing in the layer right above it is the top surface. It has its own move type, `TopSkin`.
- Solid lines are as far apart as walls, and turn 90° on every other layer. They press into the innermost wall by a quarter of that distance, and so does infill.
- Parts narrower than one line get infill instead.
- There is no gap fill yet, so nothing is printed where the innermost walls leave less than a line of space.

## Bridges

`BridgePhase` finds the solid parts with nothing or only infill below them, and gives those lines the move type `Bridge`. The layers are done from the bottom up, because a bridge holds the layer above it.

- **Over air:** it tries a direction every 5°, and takes the one where the most lines rest on something at both ends. If directions are equally good, the one with the shortest way across wins. The bridge reaches 2 mm onto what holds it.
- **Over infill:** the lines cross the infill lines below. The bridge reaches 1.5 mm further than the gap. Gaps narrower than 3 lines are left as they are.
- An overhang that is held on one side only is no bridge, and is printed as a normal solid layer.
- Bridges have no flow or cooling of their own yet. They go as fast as walls.

## Input

```text
Contours
```

## Output

```text
Toolpath IR
```

## Why IR Exists

IR = Intermediate Representation.

It separates:

```text
Geometry
```

from

```text
Machine Output
```

This allows:

- G-code generation
- Non-planar execution
- 5-axis execution
- Streaming motion

using the same motion model.

## Core Structures

**Proposed:** next to straight lines, a path can also have arcs and splines, see [Better curves](#better-curves-needed-soon). The structures below do not show that yet.

This is the goal. Today's `Toolpath` stores segments grouped by layer, with no nozzle direction. Each has its extrusion amount in mm of filament and its feed rate in mm/s, and each layer its temperatures, fan and time.

```cpp
struct ToolpathPoint
{
    Vec3 position;

    Vec3 normal;

    Vec3 direction;

    float extrusion;

    float feedrate;
};
```

```cpp
struct Toolpath
{
    std::vector<ToolpathPoint> points;
};
```

## Deliverables

- WallGenerationPhase
- InfillRegionPhase
- RectilinearInfillStrategy
- SolidLayersPhase
- BridgePhase

Planned:

- ToolpathBuilder
- ToolpathIR

---

# Phase 7 — Motion Planning

This is step 2 of the [three steps](#kinetica-and-the-slicer-engine), the whole bed. Only [flow, speed and cooling](#flow-speed-and-cooling) are built.

## Goal

Optimize motion.

## Input

```text
Toolpath IR
```

## Output

```text
Optimized Toolpath IR
```

## Tasks

### Travel Moves

Add the moves between paths, then reduce:

```text
Non-print moves
```

### Island Ordering

Determine:

```text
Print order
```

### Path Smoothing

Convert:

```text
Sharp corners
```

into smoother motion. See [Acceleration and smooth motion](#acceleration-and-smooth-motion).

### Flow, speed and cooling

**Built**, for the toolhead in T0 (**from Dave, 2 January 2027:** "build it"). `FlowAndSpeedPhase` runs after all parts are put together, because a layer cools as a whole. It works on the toolpath only, and not on the parts.

| What | How |
| --- | --- |
| Amount of filament | Length × (line width - layer height × (1 - pi/4)) × layer height × flow multiplier, divided by the cross-section of the filament. This is the same formula as PrusaSlicer's |
| Speed | Walls, top layers and bridges have the perimeter speed, infill and solid layers the infill speed. In the first layer no line is faster than the first layer speed |
| Flow limit | A line that needs more plastic per second than the hot end can melt is slowed down |
| Minimum layer time | A layer that is too short gets one top speed, but not below 20 mm/s. So infill slows down first, and walls keep their speed for as long as possible. PrusaSlicer can do the same (`uniform_cooling`) |
| Temperatures | Of the filament, with an own nozzle temperature for the first layer |
| Fan | Off in the first layer, then the speed of the filament |

**Layer time** counts the printed lines at their speeds. Travel, and speeding up and slowing down, are not in it, because they are not planned yet. A real layer takes longer, so it gets at least the time that was asked for.

**Values that can't work are refused** before slicing starts, with the reason: a filament that is hotter than the hot end allows, a layer that is higher than the nozzle is wide, or a number that makes no sense, such as a fan at 250 %. `readMotionSettings()` has the checks. The bed temperature is only checked against 200 °C, because the printer profile has no limit for it.

**Which profile to use:** the first profiles do not fit a real printer. Pick **Prusa CORE One**, **CORE One 0.4 HF** and **Generic PLA** for that one, see [Profiles for the CORE One](Pistachio-Profiles.md#profiles-for-the-core-one).

### Acceleration and smooth motion

**From Dave, 28 December 2026:** when we start on extruding filament, we need to look at the physics of moving a toolhead: accelerating, slowing down, and making these changes smooth.

**How printers and slicers do it today.** The slicer sets the limits, and the firmware of the printer plans the real motion:

| Who | What it does |
| --- | --- |
| Firmware | Ramps each move up to its speed and down again at a constant acceleration, and looks ahead to choose the speed for each corner: gentle ones stay fast, sharp ones slow down. [Klipper describes it well](https://www.klipper3d.org/Kinematics.html). Prusa's [settings for the CORE One firmware](https://github.com/prusa3d/Prusa-Firmware-Buddy/blob/master/include/marlin/Configuration_COREONE.h) are of the same kind: a maximum acceleration, a corner limit (junction deviation), and S-curve acceleration turned off |
| Firmware | **Input shaping** cancels the vibration that these changes cause. [Prusa has it for the CORE One](https://help.prusa3d.com/article/input-shaper-core-one-mk4-s-mk3-9-s-mk3-5-s-xl-mini_451816) |
| Firmware | **Pressure advance** changes how the filament is pushed while the head speeds up and slows down, so that corners don't bulge. In Prusa's firmware it is set with [`M572`](https://help.prusa3d.com/article/pressure-advance_814986) |
| PrusaSlicer | Sets a speed and an acceleration for each kind of line, such as outer walls, infill, bridges and the first layer. It writes the acceleration to the G-code when it changes (`M204`) |
| PrusaSlicer | Knows the limits of the printer. It uses them to estimate the print time, and can also write them to the G-code |
| PrusaSlicer | Has a [pressure equalizer](https://help.prusa3d.com/article/pressure-equalizer_331504), which changes the speed to soften sudden changes in flow between lines |

So G-code only has a target speed for each move. How the head gets there is up to the printer.

**Proposed for Pistachio**, in this order:

1. **Do the same.** Step 2 gives each line of the toolpath a speed and an acceleration, within the limits of the printer, toolhead and filament. The firmware does the smoothing.
2. **A motion model of our own**, which works out the real speed along the path as the firmware would. The print time and the minimum layer time need it: on a small part the head often does not reach the speed that was asked for. It can be checked against PrusaSlicer's time estimate.
3. **Plan with the model.** Round corners a little within a set tolerance, order lines so that the head stops less, and keep the flow even. This is where Pistachio can do better than PrusaSlicer. Non-planar and multi-axis printing need it more, because limits for each axis alone don't say how fast the nozzle can follow a curve while it tilts.

**On a CoreXY printer** two motors move the head together: one follows X + Y and the other X - Y. On a diagonal move, one motor does all the work and turns 1.4 times as fast as on a straight move at the same speed. The model has to know this if it checks the motors and not only the head.

All of this is in step 2, the whole bed.

### Smooth and quiet motion

**From Dave, 28 December 2026:** an exact shape is not the only goal. The noise of the motors and the effects of vibration matter too.

A curve made of straight lines has a small change of direction at every joint. For a circle with a radius of 5 mm at 100 mm/s, before the firmware smooths anything:

| Path | Sideways change of speed at each joint | Joints per second |
| --- | --- | --- |
| Lines within 0.005 mm of the curve (0.45 mm long) | About 9 mm/s | About 220 |
| Lines of 0.1 mm | About 2 mm/s | About 1,000 |
| A true arc or spline | None, only the steady pull of the curve | None |

So lines that are exact enough for the shape can still be too coarse for smooth motion.

**Proposed, without new firmware:**

1. Choose the length of lines by how smooth the motion is, and not only by the shape. Very short lines have a limit too: the printer has to keep up with them.
2. Slow down gradually into tight curves.
3. Round the sharp turns in infill and travel moves.
4. Avoid speeds that make a printer resonate, with a setting in the printer profile.

**What curves don't solve:** starts, stops and sharp corners are usually the biggest shakes, and need gentler changes of acceleration (S-curves). Motor noise also comes from the motor drivers, and from speeds at which the motors themselves resonate.

**Measure first:** print the same circle with coarse lines, fine lines and arcs, with an accelerometer on the toolhead. That shows how much there is to win before anybody changes firmware.

### Settings for motion

Ask for a few accelerations and work out the rest, see [Pistachio-Settings](Pistachio-Settings.md#speed-and-acceleration-40). Where each limit is kept is in [the profile model](Pistachio-Profiles.md#the-profile-model).

## Deliverables

- MotionPlanner

---

# Phase 8 — Motion Validation

This is the end of step 2 of the [three steps](#kinetica-and-the-slicer-engine), the whole bed. It is not built.

## Goal

Verify the machine can execute the path.

## Input

```text
Optimized Toolpath IR
Machine Profile
```

## Output

```text
Validated Toolpath IR
Warnings
Errors
```

## Checks

### Build Volume

Ensure:

```text
Inside printable area
```

### Collision Detection

Future:

```text
Toolhead
Nozzle
Fan Shroud
```

### Non-Planar Validation

Ensure:

```text
Safe clearances
```

### 5-Axis Validation

Ensure:

```text
Reachability
Orientation limits
```

## Deliverables

- MotionValidator

---

# Phase 9 — Backend Compilation

This is step 3 of the [three steps](#kinetica-and-the-slicer-engine). It is not built.

## Goal

Generate machine-specific output.

## Input

```text
Validated Toolpath IR
```

## Output

Backend-specific representation.

---

## Backend A — Planar G-code

Current target.

### Output

```text
G0
G1
```

### Curves in the G-code

What free firmware does with arcs and splines, read from its source code:

| Firmware | Arcs (`G2`, `G3`) | Splines (`G5`) |
| --- | --- | --- |
| [LinuxCNC](https://linuxcnc.org/docs/html/gcode/g-code.html) | **True arcs**, planned as one curved move | Turned into [small arcs](https://github.com/LinuxCNC/linuxcnc/blob/master/src/emc/task/emccanon.cc) that join smoothly |
| [Marlin](https://github.com/MarlinFirmware/Marlin/blob/bugfix-2.1.x/Marlin/src/module/planner_bezier.cpp) | Short lines | Optional, short lines |
| [Prusa, CORE One](https://github.com/prusa3d/Prusa-Firmware-Buddy/blob/master/include/marlin/Configuration_COREONE_adv.h) | Short lines, up to 0.02 mm off | Switched off |
| [Klipper](https://github.com/Klipper3d/klipper/blob/master/klippy/extras/gcode_arcs.py) | Short lines, 1 mm long unless set finer. Has to be turned on | None found |
| [RepRapFirmware (Duet)](https://github.com/Duet3D/RepRapFirmware) | Short lines, up to 0.005 mm off | Not checked |
| [grblHAL](https://github.com/grblHAL/core/blob/master/motion_control.c), for CNC | Short lines | Has code for splines, short lines |

- **On the CORE One, fine lines are as good as arcs or better** for the shape. Arcs make the file smaller.
- **Proposed:** each printer's G-code writer chooses: fine lines or arcs for most, true arcs for LinuxCNC.

**Later: true splines.** **From Dave:** for splines we would need to write our own firmware, or branch off Klipper. That is an observation and not a decision to do it. **Proposed:** leave firmware out of the plan until the [measurement](#smooth-and-quiet-motion) shows that it is worth it. The options, smallest first:

1. Fine lines from Pistachio. Works on every printer.
2. A Klipper add-on for `G5`, like the one for arcs. It still makes short lines, but the files are smaller.
3. A Klipper branch with true splines and S-curves. The work is in its motion planner, and the branch has to be kept up to date.
4. LinuxCNC, which has true arcs already, and is made for machines with more axes too. It needs a custom-built printer.
5. Our own firmware. This also means heater safety, homing and motor drivers for every board, so it is best avoided.

Options 2 and 3 need a printer that runs Klipper. The CORE One comes with Prusa's firmware. If the toolpath keeps real curves, any of these can be chosen later.

### Deliverables

- GCodeWriter

---

## Backend B — Non-Planar

Future.

### Output

```text
3D Motion Trajectories
```

---

## Backend C — 5-Axis

Future.

### Output

```text
Position
Orientation
```

---

## Backend D — Streaming

Future.

### Output

```text
Continuous Motion Stream
```

Example:

```text
X,Y,Z,E,F,T
```

---

# One plugin for each type of printer

**From Dave, 28 December 2026:** the slicer and profile for a single toolhead are for a **CoreXY** style printer, and our plugin only supports that. Another type of printer gets another plugin. The Prusa CORE One of the [A/B tests](Pistachio-Profiles.md#the-ab-test-profile) is a CoreXY printer.

Which part of the work such a plugin covers is not decided. **Proposed:** step 1 is shared. The plugin has the G-code writer of step 3, and tells step 2 what the printer can do: its limits, its toolheads and how they change. See [Kinetica and the slicer engine](#kinetica-and-the-slicer-engine).

What the code says about this:

- **No built phase knows the type of printer.** Phases 0 to 6c only read layer, wall and infill settings, and the nozzle and line width. Steps 2 and 3 are not built, so nothing has to be taken apart.
- **It needs new interfaces.** `ports::ISlicingEngine` covers the whole way from plate to toolpath, and all phases are in one plugin, `pistachio_kinetica`. Plugins can't link to each other, so the steps have to talk through interfaces in `src/ports`.
- **Something has to choose the plugin.** Today [the last engine that registers itself is used](Pistachio-Core.md#calls-and-events-proposed). The printer profile would need a printer type.
- **The shared part only holds for flat layers.** Phases 3 to 6c assume them, see [Non-Planar and Multi-Axis](#non-planar-and-multi-axis). A 5-axis printer needs other versions of these phases, or a bend step around them.

---

# Preparing Parts Early

**The idea, from Dave:** run the phases that do not need a nozzle as soon as a part is placed on a plate, and keep the result. Duplicate parts share that one result. Walls and infill are left for later, once a nozzle size is picked.

None of this is built. The details below are **proposed**.

## How it works today

Slicing starts when the user presses Slice. It runs every phase for every part on the plate, then keeps only the finished toolpath. Ten copies of a part are sliced ten times, and changing anything reslices the whole plate.

## Two stages

```text
Part placed on a plate              Slice pressed
        |                                 |
        v                                 v
  Prepare part (0 to 5R)   ---->   Slice plate (6a to 6c)
  in the background                walls, infill, solid layers, combine
        |                                 |
        v                                 v
   prepared part                      toolpath
   (kept, shared by copies)
```

A **prepared part** holds the contours of every layer, the validation report and the list of repaired layers. The mesh stays in the mesh cache.

If Slice is pressed before a part is ready, slicing waits for that part. If a part changes while it is being prepared, the old work is dropped.

## What counts as a duplicate

Two parts share a prepared result when all of these match:

- file hash
- scale
- which way up the part is (its tilt)
- layer height and first layer height

Position is left out, because the result is saved relative to the part. Rotation flat on the plate is left out too, and is applied afterwards.

**Do not compare the rotation numbers for this.** The app applies the Z rotation first, then Y, then X. On a part that is already tipped over, changing Z therefore changes its tilt. The direction of the part that points up is a safe thing to compare instead: if it is the same, the parts only differ by a flat turn.

## What has to run again

| Change | Runs again |
| --- | --- |
| Add a copy of a part | Nothing to prepare. Its walls and infill can be copied too, if it faces the same way |
| Slide a part across the plate | Nothing. Shift its saved result and combine again |
| Turn a part flat on the plate | Infill, solid layers and bridges, because infill and solid lines keep a fixed angle to the plate. Contours and walls are turned |
| Tip a part over, or scale it | All phases, for that part |
| Change the file | All phases, for the parts that use it |
| Layer height or first layer height | All phases, for every part |
| Nozzle size, extrusion width or wall count | Walls, infill, solid layers and bridges |
| Infill density or angle | Infill, solid layers and bridges |
| Number of top or bottom layers | Infill, solid layers and bridges |

Reusing walls and infill needs each part's finished paths to be saved before they are combined into one toolpath. Today they are not.

Layer height is the awkward one. People often change it together with the nozzle, and then every part has to be prepared again. We start with the current setting and redo the work in the background when it changes. See [The spatial nozzle](#the-spatial-nozzle).

Where the [BVH](#planned-bvh) is used and not the Z-buckets, phase 2 only has to run again when the file changes.

## What we gain

- **Speed:** Slice only has to do walls and infill, copies cost almost nothing, and changing one part does not redo the others.
- **Problems show up earlier:** mesh errors and repaired layers are known before slicing.
- **Better information for arranging and for the build plate**, described below.

The cost is more memory, and background work each time a part is added.

### Tighter arranging

Arrange treats each part as an upright rectangle with a 10 mm gap, and ignores its rotation and scale. The layer contours, stacked on top of each other, give the part's real footprint. With that, arrange could:

- fit L-shaped and round parts closer together
- place small parts inside large open frames
- turn parts to make them fit

The prepared result only supplies the shapes. This also needs a new packing method.

### More on the build plate before slicing

- a layer slider that cuts through the parts
- each part's real outline on the plate, turning red when parts overlap or hang off the edge
- a warning on parts with mesh errors or repaired layers
- the layer count, and a "ready to slice" mark, on each part

It does not change how the parts themselves are drawn.

## What the code needs first

- **Safe access to plates and meshes.** Phase 0 reads the plate on a background thread through a plain pointer, and undo or load can replace the plate meanwhile. Preparing must work from its own copy of the part's details. The mesh cache needs the locking described in [Pistachio-Core](Pistachio-Core.md#mesh-cache-and-folder-scanner).
- **A signal when settings change.** Workspace changes raise `workspace.changed`, but settings changes raise nothing.
- **An interface for the prepared result.** Arrange and the build plate view are in other plugins, and plugins do not depend on each other.
- **A limit on memory.** Release a result when no open workspace uses it, perhaps after a delay.

## The spatial nozzle

**The idea, from Dave:** a stand-in nozzle, used only to build the cached result. Once the user picks a toolhead, the real settings take over for walls and infill. It was first called the compute nozzle. **From Dave:** it is really a **spatial nozzle**, and its layer heights are **spatial layer heights**. They say how finely the shape is sampled, and not how it is printed.

The details are **proposed**. Phases 0 to 5R only use the layer height and first layer height, so those are the settings of the spatial nozzle that matter.

| What happens | What runs |
| --- | --- |
| A part is placed | 0 to 5R, with the spatial layer heights |
| A toolhead is picked, with the same layer heights | Walls and infill |
| A toolhead is picked, with other layer heights | 0 to 5R again for each different part, then walls and infill |

- The spatial nozzle starts with the layer heights in the slicer settings, so a full recompute should be rare.
- It can have a nozzle size as well. The build plate could then show rough walls and infill before a toolhead is picked.
- Each toolhead gets its own layer heights, and uses the shared ones if they are not set. Today there is only one layer height, for the whole slicer.

**One result for many layer heights (Proposed).** With fine spatial layers, for example every 0.05 mm, other layer heights can pick the cuts they need, without running 0 to 5R again. Since a layer is now [cut in its middle](#planar), the middle of every real layer has to be one of the spatial cuts:

- With a cut every 0.05 mm, layers of 0.1 mm (cut at 0.05, 0.15 and so on) and 0.2 mm (0.1, 0.3) work.
- Layers of 0.25 mm don't, because the first cut is at 0.125 mm. They need a cut every 0.025 mm.
- The first layer height has to fit too.
- It costs about four times as many layers to make and keep as with 0.2 mm layers.

For non-planar printing, a spatial layer height would be the distance between two curved surfaces, which can change across the part.

**Different layer heights on one plate** need a change to how parts are combined. Today layers are matched by number: layer 10 of every part goes into one layer, with the height of the first part. With different layer heights they must be matched by height instead.

## Three stages (Proposed)

Splitting the work this way gives three stages. The first two are both part of step 1 of the [three steps](#kinetica-and-the-slicer-engine), which works on each part. The real nozzle comes in at the second stage, and the printer at the third:

| Stage | What happens | Phases |
| --- | --- | --- |
| 1. Spatial | Cut the shape into layers, and find outlines and holes. No nozzle or printer | 0 to 5R |
| 2. Toolpaths | Walls, infill, supports and the rest, with the settings of a toolhead | 6 |
| 3. Output | Steps 2 and 3: plan the whole bed, then write the G-code for one printer | 7 to 9 |

Today stages 1 and 2 run together when Slice is pressed, and stage 3 does not exist.

### A word for "slice"

**From Dave:** the command to "slice" the build plate then needs a different word, because it makes toolpaths, and no G-code yet. It is **Generate Toolpaths** for now (**from Dave**, 28 December 2026).

The app still says Slice, and so do these documents where they describe the app as it is. The flow becomes Prepare (by itself), Generate Toolpaths, Export. **Proposed:** the tooltip still says "slice", for people who come from another slicer.

Also considered: Plan, Compile (sounds like programming) and Build (easily confused with the build plate).

## Order of work

1. Split the slicing run into "prepare part" and "slice plate", and save the prepared result for each part.
2. Prepare parts in the background when they are added, with the spatial nozzle, and share the result between copies.
3. Save each part's walls and infill, so that only changed parts run again. Add the shortcuts for sliding and turning after that.
4. Show outlines and warnings on the build plate.
5. Write the tighter packing method.

The [BVH](#planned-bvh) does not depend on these steps, and is [needed soon](#better-curves-needed-soon). Giving each toolhead its own layer heights can wait until parts can be assigned to a toolhead.

## Open questions

- Does Kinetica do step 2, the whole bed, or does a separate slicer engine? How the two are separated and built is not decided either (**from Dave**). See [Kinetica and the slicer engine](#kinetica-and-the-slicer-engine).
- Does the first print need repair of the mesh?
- When are the Z-buckets used, and when the [BVH](#planned-bvh)? And can the BVH wait until after the first print, as [proposed](#better-curves-needed-soon)?
- Will we also print on a machine with Klipper? That decides if a [spline add-on](#curves-in-the-g-code) is of any use.
- Which part does the plugin for a printer type cover? See [One plugin for each type of printer](#one-plugin-for-each-type-of-printer).
- Which nozzle applies when there are several toolheads? A part does not say which toolhead prints it.
- Should prepared results be saved to disk, so that opening a workspace is fast too? The proposal is to start in memory only.

---

# Non-Planar and Multi-Axis

Do the phases we have carry over? Partly. The start of the pipeline does, but from slicing onwards most of it assumes flat layers.

| Phase | Carries over? |
| --- | --- |
| 0 Import, 1 Validation | Yes, as they are |
| 2 Acceleration | Not with Z-buckets. Yes with a [BVH](#planned-bvh) |
| 3 Slicing | No. It only cuts at a fixed height, so it needs a new version |
| 4 Extraction | Mostly. It already joins segments in 3D |
| 5 Topology, 5R Topology repair | Partly. They ignore height and look at each layer from above. That can work for gently curved layers, but not for steep or tilted ones |
| 6a Walls, 6b Infill, 6c Solid layers and bridges | No. They work in flat 2D and give the whole layer one height |
| Toolpath format | No. Each layer has one height, and points have no tool direction, which 5-axis needs |

## Ways to get there (Proposed)

**Bend, slice flat, bend back.** Bend the model so that the curved layers become flat, slice it with the flat phases, then bend the paths back. Published slicers work this way, for example [CurviSlicer](https://cims.nyu.edu/gcl/papers/2019-CurviSlicer.pdf) for curved layers, and [Neural Slicer](https://arxiv.org/html/2404.15061v2) for multi-axis.

- It reuses nearly every phase, and the prepared parts too. The bend becomes part of what makes two parts duplicates.
- It adds a bend step before slicing, and an unbend step after infill that also adjusts the flow and sets the tool direction.
- Long triangles and long path lines must be split into short pieces first, or they stay straight instead of bending.
- A bent model has a different shape, so it needs its own BVH.
- Finding a good bend is the hard part.

**Split into sections.** For multi-axis, cut the part into sections and slice each one flat, in its own direction. This is simpler, but does not give curved layers.

Both still need collision checks, in phase 8.

## Infill under curved layers (Proposed)

Non-planar prints still need infill, to save plastic and to hold up the top. There are two ways:

1. **Flat inside, curved on top.** The body gets normal flat layers and infill, and a few curved layers go over the top. This is the simplest and safest, and today's walls and infill work unchanged for the body. Try this first, on the [non-planar test part](../Assets/TestParts/README.md#non-planar-test).
2. **Curved all the way through.** Every layer follows the curve, with its infill. This can be stronger, but the flow has to follow the changing thickness.

Both need solid layers under the curved top. Kinetica makes solid layers now, for flat prints.

## Showing it in the 3D view (Proposed)

The toolpath view can be extended, so no second viewer is needed. It already draws each line between two points in 3D, and the layer sliders work by layer number and not by height. For non-planar it needs:

- **Real thickness**, drawn as round beads. **From Dave:** solid beads are harder on the graphics card. So each line should stay a flat strip of 2 triangles that turns to the camera, with a shader that makes it look round. Compare the speed on a big plate before making it the default.
- **Tilt:** strips lie level today, and would look like steps on a slope.
- **Colors by value**, such as thickness, slope or speed.
- **The nozzle on screen**, moving along the path, to see where it would hit the part.
- **Travel moves**, which are hidden today.

5-axis also needs the direction of the tool.

## What to do now (Proposed)

- Finish the flat slicer first. What is left is in [Left to do](#left-to-do).
- Give toolpath points a tool direction early, because it gets harder to change once more code uses the format.
- Add a [BVH](#planned-bvh) next to the Z-buckets.

---

# Visual Debugging

Every phase should be inspectable.

## Viewport Modes

### Import

- Mesh
- Wireframe
- Normals

### Acceleration

- Buckets
- BVH

### Slicing

- Slice Plane
- Raw Segments

### Extraction

- Closed Loops
- Open Chains

### Topology

- Outlines
- Holes
- Islands

### Toolpath IR

- Travel Moves
- Extrusion Moves

### Backend

- G-code Preview

---

# Long-Term Vision

```text
Project
 ↓
Build Plate
 ↓
Kinetica
 ↓
Toolpath IR
 ↓
Backend
```

Kinetica is not a slicer.

Kinetica is a Spatial Motion Engine that converts geometry into toolpaths.
