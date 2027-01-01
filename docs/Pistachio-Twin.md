# Pistachio Digital Twin

How Pistachio keeps a model of the user's real printer, with its mods, in OpenUSD, and makes the printer profile from it. This is the plan of 1 January 2027. Nothing here is built. **From Dave** marks what Dave has asked for. Everything else is **proposed**.

## What we want

**From Dave:**

- Large STEP files of complete assemblies, of a printer or a toolhead, are being imported. They are the source of truth of the STL files.
- The printer profile is configured from the assembled printer: the StealthChanger shuttle, its tophat, toolhead docks, Anthead toolheads, AMS systems and so on.
- A good system manages these user mods, and is a digital twin of the user's actual printer.

## The plan in short

- **The twin is a small set of OpenUSD files**: the base printer, one file for each mod, and one for the user's own choices on top.
- **Geometry still comes from STEP files**, in [git repositories](Pistachio-Library.md). USD does not replace them. It says which ones are used, where they sit, and what they do.
- **The profile files stay what slicing reads.** The twin proposes values for them, shows what would change, and the user accepts.

## Why OpenUSD fits

A modded printer is a base with changes on top, and that is what USD layers are made for.

| On the printer | In USD |
| --- | --- |
| The stock printer | A layer that nobody edits |
| A mod, such as StealthChanger | Another layer on top. It adds, moves, replaces or switches off parts of the layers below |
| The same toolhead four times | One file, used through four references |
| A choice, such as a 0.4 or 0.6 nozzle | A variant |
| Heavy CAD geometry | A payload, which is only loaded when it has to be shown |
| The gantry moves in Y from 0 to 350 | A physics joint with limits |
| Max flow, offset, filament slots | Our own attributes, with names that start with `pistachio:` |

**Tested** with OpenUSD 26.11 in Python, on a made-up printer with two toolheads:

- Switching the StealthChanger layer off gave the stock printer back: no tools, and a build volume of 350 x 350 again in place of 350 x 310. The numbers were made up.
- USD could say which layer a value comes from. So Pistachio can show "310, from the StealthChanger mod".
- All settings could be read without loading any geometry.
- T0 and T1 used the same toolhead file with a different nozzle.
- A variant can't be called `0.4`. USD refuses the dot, so names have to be like `n0_4`, with the real size in an attribute.

## The files of a twin

```text
my-printer/
  printer.usda            the user's printer: which mods, which nozzles, measured values
  base/voron-2.4.usda     frame, gantry, bed, and how they move
  mods/stealthchanger.usda
  mods/tophat.usda
  mods/anthead.usda
  geometry/*.usdc         triangles made from the STEP files. Can be deleted and made again
```

- The `.usda` files are text, so the user can keep them in git.
- Units are millimetres with Z up, as in the rest of Pistachio. USD files say this themselves, and the reader has to check it, because other programs often use metres or Y up.
- Each part keeps where it came from: repository, commit, file, and its place in the STEP assembly.

The structure of the printer:

```text
Printer
  Frame, Bed
  Motion       the axes, each with limits
  Carriage     on StealthChanger, the shuttle
  Tools        T0, T1 ... each with a toolhead and its nozzle tip
  Docks        one for each tool: where it is, and the way in
  Enclosure    panels, doors, tophat
  Filament     spools and AMS units: slots, and which tool each one feeds
```

## Managing mods

| The user wants to | What happens |
| --- | --- |
| Add a mod | Choose it from a [repository](Pistachio-Library.md). Pistachio adds a layer and asks for what it can't know, such as which toolheads |
| Try one out | Switch the layer off and on. Nothing is lost |
| See what a mod changes | A list of parts added, moved and replaced, and of values that change |
| Update a mod | The new commit is compared first. The user's own changes are in `printer.usda`, so they stay |
| Print the parts of a mod | The parts go to a build plate, with the number of copies |

**The hard part is a new mod.** A STEP file has shapes, names and places. It does not say "this is a dock" or "this replaces the carriage". Somebody has to say that once for each mod: which part it is, where it attaches, and what it replaces. We could ship these descriptions for a few well-known mods, and let users share their own.

## From the twin to a printer profile

| Profile setting | Can the twin give it? |
| --- | --- |
| Number of toolheads | Yes, by counting the tools |
| Bed size and height | Partly. It follows from the axis limits, less what docks and toolheads take away. Firmware limits can be smaller |
| Toolhead offsets | A first value. Real ones are measured on the printer |
| Nozzle size | Yes, once the user picks the nozzle |
| Collision shape of a toolhead | Yes, from its outline. [Manifold needs exactly this](Pistachio-Manifold.md#settings-next-to-each-other) |
| Dock positions and the way in | A first value, as for offsets |
| Tilting axes, their limits and centre | Yes, if the joints are described |
| AMS slots, and which tool they feed | Yes, as the user set them up |
| Max speed, acceleration, temperatures, max flow, pressure advance | No. These come from the firmware settings, the hot end's data, or calibration |

**A second source is needed for the last row.** For Voron printers that is the Klipper `printer.cfg`, which has the real limits and positions. CAD says how the printer was designed, and `printer.cfg` how it was set up. If they differ, show both and ask.

**How values get into a profile:**

1. The twin works out a list of proposed values, each with its source.
2. The user sees old and new values next to each other, and accepts them.
3. They are saved in the normal [profile files](Pistachio-Profiles.md#how-profiles-are-stored), with a link to the twin.
4. A value that the user changed by hand is never overwritten without asking.

Slicing never needs OpenUSD this way, and profiles without a twin keep working.

## What has to change in Pistachio

| Part | Today | Needed |
| --- | --- | --- |
| Printer profile | Bed size and number of toolheads | Link to a twin, axes with limits, tool offsets, docks |
| Toolhead profile | Nozzle, width, speeds, max flow, one filament | Collision shape, and which toolhead design it is |
| Filament | One for each toolhead | Slots that feed a toolhead. With an AMS, several filaments share one nozzle, so the slicer's tool number is not always a toolhead |
| [STEP reader](Pistachio-STEP.md#opening-step-files) | One file becomes one part, with its nested parts for hiding | Keep the nested parts apart, and store the triangles of a repeated part, such as a screw, once |
| 3D view | Plates and parts | A view of the whole printer, drawn with fewer triangles when far away |
| Workspace | Projects and plates | Nothing. The twin belongs to the printer profile, not to a project |
| Resolved settings | Not built | Needed first, see [Resolved settings](Pistachio-Profiles.md#resolved-settings) |

**Size is the biggest worry.** The Voron 2.4 assembly alone has 2,071 parts and 3.4 million triangles, and ran at 13 frames per second. A complete printer with four toolheads is larger. Payloads, shared parts and the [simplified meshes](Pistachio-Core.md#simplified-parts-level-of-detail) are needed from the first version.

## The plugin

**Proposed:** a service plugin `pistachio_usd`, like `pistachio_step` for OpenCASCADE, behind an interface `ports::IPrinterTwin`. No OpenUSD types in our data models, so the app builds and runs without it. A UI plugin shows the twin and its mods.

- **Building it:** OpenUSD is C++ and needs oneTBB or TBB. Its build script can leave out Python, its own viewer and its renderer, which we don't need because we draw with our own. Pixar tests it with Visual Studio 2022.
- **Size:** the ready-made Python package for Linux is 156 MB unpacked, with everything in it. What a small C++ build needs on Windows has to be measured.
- **Hot swapping:** OpenUSD keeps lists of its types for the whole process and loads its own plugin files. Assume that this plugin can't be swapped while the app runs, until it is tested.
- **License:** a modified Apache 2.0, called the Tomorrow Open Source Technology License 1.0.
- **Not in the box:** OpenUSD does not read STEP. Our own reader makes the triangles.

**Do we need the library?** We could store the same structure in our own JSON. That is smaller, but we would have to write layers, references, variants and payloads ourselves, and no other program could open it. OpenUSD is the better choice if twins should be shared with other tools. Step 1 below finds out what it costs.

## Order of work

1. **Small test:** build OpenUSD without Python on Windows, load it in a plugin, and open a twin made by hand. Decide after this.
2. **Profiles first:** resolved settings, tool offsets and the collision shape. These are useful without a twin.
3. **One real printer, by hand:** Dave's own, as a base, StealthChanger and Anthead. This shows which descriptions a mod needs.
4. **STEP to USD:** geometry files made from the repositories.
5. **Mods in the app:** add, switch off, compare, update.
6. **Propose a profile** from the twin, and compare it with `printer.cfg`.
7. **Moving parts:** show the axes moving, then check for collisions along a [toolpath](Pistachio-Toolpath.md).

## Open questions

- Which printer do we model first, and which mods are on it?
- Where does a twin live: next to the profile files, or in a folder or git repository of the user's choice?
- Who writes the description of a mod: us, the author of the mod, or each user?
- May Pistachio read the printer's Klipper settings, from a file or over the network?
