# Pistachio STEP Files and True Curves

How STEP files get into Pistachio, and how their true curves travel to the G-code. [Opening STEP files](#opening-step-files) is built. The rest is the plan of 29 December 2026, and is **proposed**, except what is marked **from Dave**.

## The plan in short

Keep the triangles, and let every triangle remember which STEP face it came from. The triangles find and join the outline, as they do today. The face behind them then gives the true curve, which stays with the outline through walls and infill to the G-code.

- **Why not cut the STEP shape directly?** In tests, the exact cut took 1.5 to 54 ms per layer, while Kinetica cuts a whole part made of triangles in 4 ms or less. The Z-buckets and the BVH also work on triangles.
- **STL files keep working.** They have no faces, so their outlines stay straight lines.
- **The biggest change is the toolpath.** It has to hold lines, arcs and splines, where today it only holds lines.

## Where we are today

- **STEP files open as fine triangles.** The curves behind them are not used yet. See [Opening STEP files](#opening-step-files).
- **The older `StepFileLoader` is not used.** It fills the old `domain::Model`, and is only built with `USE_OPENCASCADE`.
- **Every step after loading only knows straight lines**, from the cut to the toolpath.

## Opening STEP files

This part is built. The plugin `pistachio_step` reads the file with OpenCASCADE, and needs it [installed](../README.md#step-files).

- Drop a `.step` or `.stp` file on the build plate, use one from the library folder, or add it on the command line with `--add`. A workspace finds its STEP parts again when it is opened.
- All bodies in the file become [one part](#several-bodies-in-one-file).
- **The origin is the middle of the bounding box** (**from Dave**), wherever it is in the file, so that a big file lands in the middle of the plate. Everything in the file moves together, so nested parts keep their places. The part still rests on the plate.
  - `loadPartMesh()` moves it after reading, so saved copies stay valid. `Mesh::originInFile` keeps how far.
  - A workspace from before this has the place of the old origin. `load()` converts it, so the part stays where it was, and `centeredOrigin` in the file marks the parts that are done.
  - Arrange puts a part that is bigger than the plate over the middle of the plate if it is the only part there, and beside the plate if not.
- The parts tree shows the assembly in the file, with its names, and can [hide each part of it](Pistachio-Core.md#nested-parts-of-a-step-or-3mf-file).
- A part shows the [colors saved in the file](#colors).
- The triangles are at most 0.005 mm from the true surface. A file with more than 5,000 faces is treated as an assembly and gets 0.05 mm, so that it does not fill the memory. Above 5 million triangles it is refused, with a notice.
- Dropped files are read in the background. The library does not show a preview of a STEP file over 5 MB that has not been read yet, and opening a workspace waits until its STEP parts are read.
- The rest of the app asks for `ports::IStepReader`, or uses `adapters::loadPartMesh()`, which reads STL and [3MF](Pistachio-3MF.md) files too. Neither knows OpenCASCADE.

As an example of a big file, the whole Voron 2.4 assembly (242 MB, 107,855 faces, 3.4 million triangles) took 2 min 21 s and 3.5 GB of memory on a laptop. It is one part, much bigger than the plate.

### Saved copies

The first time a STEP file is opened, Pistachio saves the finished triangles, colors, names, and nested parts with their places. Copies from before the places were added are made again once, the next time the file is opened. After that it reads this copy instead of the STEP file.

- **Where:** `%LOCALAPPDATA%\Pistachio\StepCache`, one file for each STEP file. Every copy can be deleted at any time, and the STEP file is then read again.
- **When a copy is used:** its name is the hash of the STEP file, so a changed file never gets an old copy, and a file that was moved or renamed keeps its copy. It also has to come from the same version of the reader. A damaged copy is ignored and made again.
- **After an update** of Pistachio or OpenCASCADE, a copy from the earlier version is not used. **From Dave:** the app tells the user that the cache needs regenerating. It then reads the STEP file once more in the background and replaces the copy, without asking. A big file takes as long as the first time. A workspace with such files opens when that is done.
- **Size:** 36 bytes for each triangle, about 125 MB for the whole Voron assembly. Above 5 GB in total, the copies that were not used for longest are deleted.
- **Switching it off:** Settings, Editor > Optimizations, **Keep opened STEP files ready**. Do this to debug the reader, because a breakpoint in `StepReader` is not reached for a file that has a copy.
- **After a change to the reader** that gives other triangles, colors, names or another order of parts, add 1 to `k_version` in `StepReader.cpp`. Hidden nested parts are saved by their place in that order.
- **In the code:** `adapters::StepFileCache`, used by `adapters::loadPartMesh()`. STL files are always read from the file itself.

### Colors

A STEP file can store a color for a face, a body, a part or a whole assembly. The most specific one counts, so a face with its own color keeps it on a body with another color. The colors show in the 3D view, the all-plates view, the reflection in the plate and the preview in the Parts panel.

- Faces without a color, and STL files, are drawn in the normal part color.
- A selected part is orange, as before, and shows its colors again when it is no longer selected.
- The colors are only for looking at. They are not matched to filaments, and slicing does not use them.
- `domain::v1::Mesh::colors` holds one color for each vertex, and is empty for files without colors. The simplified meshes for the all-plates view keep the borders between colors.
- The log shows how many colors were found, in the lines that start with `[Step]`.

The parts in a file can be [saved as files of their own](Pistachio-Library.md#extracting-nested-parts).

Not built: splitting an object on the plate into separate parts, and stopping a file that is being read.

## How a curve travels through the engine

1. **Load.** OpenCASCADE reads the STEP file, makes fine triangles, and lists the faces: flat, cylinder, cone, sphere, torus or free-form.
2. **Cut.** Kinetica cuts the triangles as today. Each piece of outline keeps the number of its face.
3. **Find the curve.** An upright cylinder, cone, sphere or torus gives an exact arc. A flat face gives a line. For any other face, the points are moved onto the true surface, and arcs or a spline are fitted through them.
4. **Walls.** A wall next to an arc is an arc with the same centre and another radius. Splines are fitted again after the offset.
5. **Infill.** Curved patterns and round turns use the same arcs and splines, also for STL parts.
6. **G-code.** The writer for each printer chooses fine lines or arcs.

## What changes in the data models

| Data model | Today | Change |
| --- | --- | --- |
| `Model` and `Mesh` | Triangles only | Add a list of faces (kind, position, axis, radius). Each triangle gets a face number, and each corner its position on that face. STL has no faces. |
| `ModelInstance` (saved in the workspace) | File, position, visible, hidden nested parts | No change for now: all bodies of a STEP file are [one part](#several-bodies-in-one-file). A later feature lets the user split them, and then it needs to store which body it is. |
| Mesh cache | Found by file path | Add the triangle detail to the key |
| `UnifiedGeometry` | Triangles, already moved into place | Keep the face numbers, the part, and its position on the plate |
| `SliceSegment`, `SegmentChain` | Start and end point | Add the face number and the position on the face |
| `Contour` | List of points | A loop of lines, arcs and splines, plus the same loop as fine points for Clipper |
| Wall and infill results | Points and line segments | The same curve loops |
| `ToolpathSegment` | One straight line, with a placeholder for the plastic | A path made of lines, arcs and splines. See the next section. |
| Toolpath files | Lines (`TPB1`) | A new version that also stores curves. Old files still open. |

Two rules keep this safe:

- **No OpenCASCADE types in our data models.** Only the STEP plugin knows OpenCASCADE. It fills our own plain types, so the app also builds and runs without it.
- **Every path can be turned back into short lines.** The 3D view, the A/B test and the G-code reader use that, so they don't all have to change at once.

## The new toolpath in detail

Today a layer is one long list of separate straight lines. The proposal is that a layer holds **paths**, and each path holds connected **pieces**. A path is one continuous move of the nozzle, such as one wall loop or one infill line.

```cpp
enum class PieceShape { Line, Arc, Spline };

struct PathPiece {              // starts where the previous piece ended
    PieceShape shape;
    dvec3  end;
    dvec3  center;              // Arc only
    bool   clockwise;           // Arc only
    dvec3  control1, control2;  // Spline only (cubic Bezier)
    float  width;               // mm, at the end of the piece
    float  speed;               // mm/s
    double volume;              // mm3 of plastic, 0 = travel
    vec3   toolDirection;       // straight down for CoreXY
};

struct ToolpathPath {
    ToolpathMoveType kind;      // outer wall, infill, travel, ...
    PartId part;
    int    toolhead;
    bool   closed;              // a loop, so the seam can move
    dvec3  start;
    std::vector<PathPiece> pieces;
};

struct ToolpathLayer {
    float z;
    float height;
    std::vector<ToolpathPath> paths;
};
```

| `ToolpathSegment` today | New place | Why |
| --- | --- | --- |
| `start`, `end` | `start` on the path, `end` on each piece | The pieces always join, with no gaps |
| (always straight) | `shape`, `center`, `control1`, `control2` | Holds the true curve |
| `feedRate` at both ends | `speed` on the piece | Set when the whole bed is planned |
| `extrusionDelta`, a placeholder in Kinetica | `volume` | The G-code writer turns it into filament length, using the filament diameter |
| `extrusionWidth` | `width` | Can change along a path |
| `moveType` | `kind` on the path | The same for the whole loop |
| (missing) | `closed`, `part`, `toolhead` | Needed for seams, print order and tool changes |
| (missing) | `toolDirection` | Ready for tilting later |

`ToolpathSegment` does not disappear. A function, `flatten(path, tolerance)`, turns a path into today's segments. The 3D view and the A/B test keep using those.

One choice differs from the present code. A comment in `Toolpath.h` keeps the toolhead off the segments, and gives each toolhead its own toolpath. Planning the whole bed means putting the paths of all toolheads in one order, so the proposal puts the toolhead on the path.

## What was tested

These were small test programs outside the app. Nothing was printed.

**Points moved onto the true surface.** Largest distance from the exact STEP outline, on one layer of each part:

| Part | 0.1 mm triangles | 0.005 mm triangles | 0.1 mm triangles, moved onto the surface |
| --- | --- | --- | --- |
| Cylinder, radius 5 mm | 0.034 mm | 0.0015 mm | 0.00001 mm |
| Free-form curve | 0.084 mm | 0.037 mm | 0.0004 mm |
| Non-planar test part | 0.026 mm | 0.0012 mm | 0.00001 mm |
| Caged nut | 0.064 mm | 0.0024 mm | 0.022 mm |
| Emblem cube | 0.046 mm | 0.0026 mm | 0.046 mm |

In the last two, the worst point improves little or not at all. The remaining error is probably where two faces meet, because a point there belongs to both. That is not confirmed, so step 5 has to solve it. Until then, fine triangles keep those parts within about 0.003 mm.

**Arcs through the walls.** Each point of a rounded test shape was marked with its arc, and the shape was run through the same kind of Clipper steps as our walls. After three walls, 187 of 189 points still had their mark. They were within 0.0022 mm of the expected arc, so walls can stay arcs. Clipper has a build option for these marks, which we would switch on.

## Steps

Each step works by itself, and STL results should stay the same throughout.

1. **Open STEP files with OpenCASCADE** (done), with fine triangles (0.005 mm). This already gives most of the better shape on round parts, and about half of it on the free-form curve that was tested. See [Opening STEP files](#opening-step-files).
2. **Add the faces to the model**, and keep the face numbers up to the outline. Nothing changes in the result yet.
3. **New toolpath with lines, arcs and splines**, filled with lines only at first. The viewer and the A/B test read it as short lines.
4. **Exact arcs** from upright round faces, through the outline and the walls.
5. **Free-form curves**: move points onto the surface, solve the edges between faces, and fit arcs or splines.
6. **Curved infill** with gentle turns, against noise and vibration.
7. **Arcs in the G-code** as a switch per printer, compared on a real print.

Step 3 doesn't need STEP files. It is best done before the first G-code writer, so that the writer is not built twice.

## Risks

- **Size.** The STEP reader needs 32 OpenCASCADE and helper DLLs, about 64 MB. As a plugin, it can be left out.
- **More triangles.** Fine triangles make parts heavier to draw. The simplified meshes we already have should help.
- **Stretched parts.** Scaling a part differently in X and Y turns circles into ovals. Those parts then use the free-form method.
- **Better curves do not always mean better prints.** The Core One firmware cuts arcs back into short lines. The gain there is a more exact outline and smoother motion from well-placed points, and arcs mainly make the file smaller.

## Several bodies in one file

**From Dave:** a STEP file with several bodies is a single part for now. Later, the user can split it into separate parts. That will be a feature the user starts, and never happens by itself.

**Proposed:** the loader already notes which body each face belongs to, so that splitting is easier to add.
