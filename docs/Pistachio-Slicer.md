# Kinetica Architecture

## Overview

Kinetica is a Spatial Motion Engine.

Unlike traditional slicers, Kinetica does not treat G-code as the primary output.

Instead, Kinetica converts geometry into machine-independent motion representations which can later be compiled into:

- Planar G-code
- Non-planar toolpaths
- 5-axis toolpaths
- Streaming motion systems
- Simulation backends

The planar slicer runs today, up to walls and infill. It does not write G-code yet. [Pipeline Overview](#pipeline-overview) lists what is built and what is planned.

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

# Core Concepts

## Project

Top-level document.

Contains:

- Asset Library
- Build Plates
- Shared Profiles
- Generated Outputs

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

---

## Model

Represents imported geometry.

Supported formats:

- STL
- STEP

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
| 0 Import | Collects the geometry of every part on the plate | Built |
| 1 Validation | Counts mesh errors. Does not fix them | Built |
| 2 Acceleration | Sorts triangles by height, so each layer only checks nearby ones | Built |
| 3 Slicing | Cuts the mesh into line segments at each layer | Built, planar only |
| 4 Extraction | Joins the segments into closed loops | Built |
| 5 Topology | Works out which loops are outlines and which are holes | Built |
| 5R Topology repair | Replaces a broken layer with a copy of its neighbor | Built |
| 6a Walls | Generates the wall paths | Built |
| 6b Infill | Fills the inside, then combines all parts into one toolpath for the viewer | Built |
| 6c Solid top and bottom layers | Fills the first and last layers of a surface completely | Planned |
| 6d Supports | Holds up overhangs | Planned |
| 6e Skirt or brim | Primes the nozzle, or helps the part stick to the bed | Planned |
| 7 Motion planning | Orders the paths and adds the travel moves between them | Planned |
| 8 Motion validation | Checks that the machine can follow the paths | Planned |
| 9 Backend compilation | Writes G-code or other machine output | Planned |

So nine phases run today, 0 to 6b. The order of 6c, 6d and 6e is **proposed**.

## Which settings each phase uses

| Phase | Depends on |
| --- | --- |
| 0 Import | The mesh, and the part's position, rotation and scale |
| 1 Validation | Nothing else |
| 2 Acceleration | Layer height |
| 3 Slicing | Layer height, first layer height |
| 4, 5, 5R | Nothing else |
| 6a Walls | Wall count, nozzle size, extrusion width |
| 6b Infill | The walls, nozzle size, extrusion width, infill density, infill angle |

Phases 0 to 5R never look at the nozzle. [Preparing parts early](#preparing-parts-early) builds on this.

## Nozzle size

- Line width is nozzle size × extrusion width %. The defaults are 0.2 mm and 112%, which gives 0.224 mm.
- Walls and infill both use that width for their spacing.
- Only the first toolhead's nozzle and extrusion width are used, although each toolhead has its own settings. Nothing records which toolhead prints a part.

## Known gaps in the built phases

- **Top and bottom layers:** the settings exist, but no phase reads them.
- **Infill direction:** the angle setting says it turns by 90° on each layer. The code uses the same angle on every layer.
- **Infill choice:** the setting for the infill type is not read. Rectilinear is always used.
- **Nozzle size description:** it says cm (0.2cm, 0.4cm, 0.5cm) and should say mm.
- **Zero layer height:** nothing rejects it, and phase 3 would then never finish.

---

# Phase 0 — Import

## Goal

Load external CAD files.

## Inputs

- STL
- STEP

## Output

```text
Model
 └── Geometry
```

## Tasks

### STL

- Load triangles
- Create Geometry

### STEP

- Load OCCT shape
- Tessellate surfaces
- Create Geometry

## Deliverables

- ImportService
- STLImporter
- STEPImporter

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

## Initial Implementation

### Z-Buckets

Each bucket contains:

```cpp
Bucket
{
    zMin
    zMax

    Triangles[]
}
```

## Future

### BVH

Bounding Volume Hierarchy.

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

Close small gaps. Chains that still do not close are reported, and later phases skip them.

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
| 6b Infill: fill the space inside the innermost wall with straight lines | Built |
| 6c Solid top and bottom layers: compare each layer with the ones above and below to find surfaces, and fill those completely | Planned |
| 6d Supports: find overhangs and build removable material under them | Planned |
| 6e Skirt or brim: draw loops around the first layer | Planned |

The toolpath format already has move types for skin, support, skirt and travel. Nothing produces them yet.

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

This is the goal. Today's `Toolpath` stores segments grouped by layer, with no nozzle direction. The extrusion amount is a placeholder, and feed rates are not set.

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

Planned:

- ToolpathBuilder
- ToolpathIR

---

# Phase 7 — Motion Planning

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

into smoother motion.

### Extrusion Planning

Adjust:

```text
Flow
Speed
```

## Deliverables

- MotionPlanner

---

# Phase 8 — Motion Validation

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
  Prepare part (0 to 5R)   ---->   Slice plate (6a, 6b)
  in the background                walls, infill, combine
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
| Turn a part flat on the plate | Infill, because its lines keep a fixed angle to the plate. Contours and walls are turned |
| Tip a part over, or scale it | All phases, for that part |
| Change the file | All phases, for the parts that use it |
| Layer height or first layer height | All phases, for every part |
| Nozzle size, extrusion width or wall count | Walls and infill |
| Infill density or angle | Infill |

Reusing walls and infill needs each part's finished paths to be saved before they are combined into one toolpath. Today they are not.

Layer height is the awkward one. People often change it together with the nozzle, and then every part has to be prepared again. We start with the current setting and redo the work in the background when it changes.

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
- **A check on layer height**, so that zero is refused. Otherwise typing a zero could start background work that never ends.
- **An interface for the prepared result.** Arrange and the build plate view are in other plugins, and plugins do not depend on each other.
- **A limit on memory.** Release a result when no open workspace uses it, perhaps after a delay.

## Order of work

1. Split the slicing run into "prepare part" and "slice plate", and save the prepared result for each part.
2. Prepare parts in the background when they are added, and share the result between copies.
3. Save each part's walls and infill, so that only changed parts run again. Add the shortcuts for sliding and turning after that.
4. Show outlines and warnings on the build plate.
5. Write the tighter packing method.

## Open questions

- Which nozzle applies when there are several toolheads? A part does not say which toolhead prints it.
- Should prepared results be saved to disk, so that opening a workspace is fast too? The proposal is to start in memory only.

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

Kinetica is a Spatial Motion Engine that converts geometry into executable motion.
