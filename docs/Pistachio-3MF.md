# Pistachio 3MF Files

How 3MF files get into Pistachio. Opening them is built, in the same way as [STEP files](Pistachio-STEP.md#opening-step-files). Saving them is not.

A 3MF file is a ZIP archive with XML in it. Like an STL file it holds triangles, but it also knows their size in millimetres, and it can hold several objects with names, places and colors.

## Opening 3MF files

- Drop a `.3mf` file on the build plate, use one from the library folder, or add it on the command line with `--add`. A workspace finds its 3MF parts again when it is opened.
- **Everything in the file becomes one part**, as with STEP files. That includes a project file from a slicer with several objects, which keep the places they have to each other. Splitting it on the plate is not built, but the objects can be [saved as files of their own](Pistachio-Library.md#extracting-nested-parts).
- **The origin is the middle of the bounding box**, as with STEP files, so the place on the plate that a slicer saved doesn't matter.
- **The parts tree shows the objects** in the file with their names, and can [hide each of them](Pistachio-Core.md#nested-parts-of-a-step-or-3mf-file). If there is only one, it is the part itself.
- **Colors** of materials and color groups show in the 3D view, for each triangle or object. They are only for looking at, as [those of STEP files](Pistachio-STEP.md#colors).
- Dropped files are read in the background. A file of 1 million triangles takes about a second, so no saved copies are made.
- A file that can't be read is not added, and a notice says why. Above 5 million triangles it is refused, as for STEP files.

## What is used from the file

| In the file | What Pistachio does |
| --- | --- |
| Units | Converted to millimetres |
| Objects made of other objects, rotated, scaled or mirrored | Used, also if they are in other files in the archive, as Bambu Studio and OrcaSlicer save them |
| Objects marked as support or "other" | Left out |
| Modifiers, negative volumes, support blockers and enforcers from PrusaSlicer, Bambu Studio and OrcaSlicer | Left out. A negative volume is **not** cut out of the part |
| Names from those slicers | Used for the parts tree. The name in the 3MF standard itself is used if there are none |
| Objects that a slicer marked as not printable | Shown and sliced. Hide them in the parts tree |
| Print settings, filaments and G-code in the file | Ignored. So are colors that only follow from the filament of an object, and painted colors, seams and supports |
| Textures, mixed materials, and colors that fade between corners | Textures and mixes are ignored. A triangle gets the color of its first corner |
| Extensions that the file says are required | Production and materials are known. A file that needs another one, such as beam lattices, is refused, because it would look different from what was meant |

## In the code

- `adapters::read3mf()` in `src/adapters/loaders/ThreeMfReader.cpp` reads the file. The rest of the app uses `adapters::loadPartMesh()`, which reads every kind of part file.
- It fills the same `domain::v1::Mesh` as the STEP reader, with `parts`, `partRanges` and `colors`. So hiding, slicing, drawing and the simplified meshes needed no changes.
- It is part of `pistachio_core` and not a plugin, unlike the STEP reader. It needs only two small libraries, as submodules: [miniz](https://github.com/richgel999/miniz) (MIT license) for the archive and [Expat](https://github.com/libexpat/libexpat) (MIT license) for the XML.
- The official library, lib3mf, was not used. It is much bigger, and most of it is for writing files and for extensions we don't show.
- The XML is read while it is unpacked, so the text is never in memory as a whole. Files come from the internet, so sizes, numbers and nesting are checked, and a small file that repeats itself a billion times is refused quickly.

## What was tested

- Our two multi-color cubes, files saved by PrusaSlicer 2.7.2, and made-up files for units, mirrored and rotated objects, colors, modifiers and the layout of Bambu Studio. Not yet a file saved by Bambu Studio or OrcaSlicer itself.
- The same triangles as 3MF and as STL give exactly the same toolpath in Kinetica.
- 16 broken or hostile files, and 60 with random damage: none of them crashed the reader.

## Proposed

- **Splitting a file into separate parts**, together with STEP files. It matters more here, because a project file often has a whole plate of parts.
- **Saving 3MF files**, for example to hand a plate to another slicer with names and colors.
- **Using the filament of each object** once Pistachio prints with more than one toolhead.
