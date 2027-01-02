# Pistachio Design

Start here. This document says what Pistachio is for, how the parts fit together, and which document covers each part.

Sections marked **Proposed** are not decided yet.

## What Pistachio is

Pistachio is a framework for building a new kind of slicer, one that can grow to handle non-planar printing, 5-axis printing and twin gantry machines. It has three areas on one shared core:

| Area | What it is for | Status |
| --- | --- | --- |
| Slicer | Kinetica, our Spatial Motion Engine, which makes toolpaths, and the G-code made from them. A way to compare with other slicers | Kinetica makes walls, infill, solid layers and bridges, close to PrusaSlicer's in [tests with 25 models](Pistachio-ABTesting.md#the-solid-layers-of-25-models). It also sets extrusion amounts, speeds, temperatures and fan. Travel moves and writing G-code are not built, so nothing can be printed yet. PrusaSlicer's G-code can be opened |
| Library | The source of truth for STL files that come from git repositories: file changes, and several copies of the same model | Several [git repositories](Pistachio-Library.md#what-is-built) and one folder: clone, fetch, pull, log, branches. Changed files and copies are not followed yet |
| CAD | Sketches, constraints and feature-based modelling | Early sketch tools exist, but the app does not load their UI |

The first goal is small on purpose: a simple planar 3D slicer inside a solid core, tested side by side (A/B) against PrusaSlicer.

**Where it stands, 2 January 2027:** the core is split into plugins, and the A/B tests run from the command line. Each project has [its own printer, toolheads and print profile](Pistachio-Profiles.md#the-profile-of-a-project), and can override settings. STL and [STEP files](Pistachio-STEP.md#opening-step-files) can be opened. Kinetica works towards a first print, and now has [extrusion amounts, speeds, temperatures and fan](Pistachio-Slicer.md#flow-speed-and-cooling). What it still needs is in [Left to do](Pistachio-Slicer.md#left-to-do).

## Documents

| Document | Covers |
| --- | --- |
| Pistachio-Design (this one) | Purpose, structure, order of work, open questions |
| [Pistachio-Core](Pistachio-Core.md) | Services, events and plugins, the Rootstock framework, the `SlicerCorePlugin` split, the panels and 3D views of the app, the command line program, several open workspaces, the mesh cache, crash handling, and the July 2026 refactoring plan |
| [Pistachio-Slicer](Pistachio-Slicer.md) | Kinetica and the three steps of slicing, phases 0 to 9, from importing a mesh to machine output: what is built, what is left to do, and the settings each phase uses. Not built: preparing parts as soon as they are placed, and sharing the result between copies. Also which phases carry over to non-planar and multi-axis printing |
| [Pistachio-CAD](Pistachio-CAD.md) | Sketching, constraints, features and the original CAD roadmap |
| [Pistachio-STEP](Pistachio-STEP.md) | Opening STEP files with OpenCASCADE, with their colors, nested parts and saved copies. Proposed: keeping their true curves up to the G-code, and what changes in the data models |
| [Pistachio-3MF](Pistachio-3MF.md) | Opening 3MF files: what is used from them, what is ignored, and the reader |
| [Pistachio-Automation](Pistachio-Automation.md) | Proposed: automatic tests with the command line program, an MCP server in the app, and querying several running apps |
| [Pistachio-Profiles](Pistachio-Profiles.md) | The printer, toolhead, filament and print profiles, the profile of each project, and the adapter that slices with a Prusa profile and our settings as overrides. Proposed: the full profile model, starting with a single toolhead |
| [Pistachio-ABTesting](Pistachio-ABTesting.md) | The plugin that slices a plate with Pistachio and with PrusaSlicer and compares the two. Proposed: showing the results in the app |
| [Pistachio-Settings](Pistachio-Settings.md) | Which slicing settings we support, next to all of PrusaSlicer's. Proposed: which ones come next, and where we do it our own way |
| [AI rules](../ai_rules.md) | Rules for AI tools working on this code |
| [README](../README.md) | How to build and run |

Documents for [what comes next](#what-comes-next):

| Document | Covers |
| --- | --- |
| [Pistachio-Library](Pistachio-Library.md) | CAD files from several git repositories and their folders: what is built, and what is proposed |
| [Pistachio-Twin](Pistachio-Twin.md) | Proposed: a digital twin of the user's real printer with OpenUSD, its mods, and the printer profile made from it |
| [Pistachio-Mating](Pistachio-Mating.md) | Finding how a toolhead or a mod, such as a skirt or a top hat, fits on a printer model: what the ComponentResolver plugin does, the assembly view that shows the result, and the plans for more, with tests on the Voron 2.4, StealthChanger and AntHead files |
| [Pistachio-Manifold](Pistachio-Manifold.md) | Proposed: the plugin that slices with Manifold, its settings next to ours, and what is missing |
| [Pistachio-Toolpath](Pistachio-Toolpath.md) | Proposed: what the G-code reader and viewer need for 5-axis G-code. How they work today is in [Pistachio-Core](Pistachio-Core.md#g-code-in-the-3d-view) |

A separate Pistachio-Prusa document is no longer planned. The PrusaSlicer plugin is covered in [Pistachio-Profiles](Pistachio-Profiles.md#the-prusa-adapter).

The original core and slicer documents are kept unchanged in [archived-docs](../archived-docs), under their old names and folders. Edit the copies in `docs/`, not the archive.

New documents go in `docs/` and are named `Pistachio-<Area>.md`. If two documents disagree, this one wins until the other is updated.

## Structure

Pistachio uses a hexagonal structure with hot-swappable plugins.

```text
              UI plugins
                  |
                  v
   +-----------------------------+
   |            Core             |
   |  projects, plates, parts,   |
   |  toolpaths, services        |
   +-----------------------------+
        |          |          |
        v          v          v
     slicing     library     file
     engines     sources     formats
```

- The core owns the data and every interface.
- UI plugins call the core. The core calls slicing engines and other plugins through interfaces.
- Plugins do not depend on each other.
- Plugins can be replaced while the app runs. Today this works for UI plugins only.
- The plugin framework is called **Rootstock**, and has its own folder in this repository. Moving it to its own repository is parked (**from Dave**). See [Pistachio-Core](Pistachio-Core.md#rootstock-the-plugin-framework).

The code does not fully follow this yet. For example, the app can have only one workspace open. A plugin can supply another slicing engine through an interface, but there is no way to choose between engines yet.

## How A/B testing fits together

Every slicer returns the same thing, a toolpath, so they can be compared, and one viewer can show them all. The comparison is built and runs from the command line. The viewer shows one toolpath at a time, and showing two on top of each other is **proposed**. Details are in [Pistachio-ABTesting](Pistachio-ABTesting.md).

```text
                 +--> Kinetica ------------------------------+
                 |                                           v
 build plate ----+                                       Toolpath --> viewer
 and settings    |                                           ^        and comparison
                 +--> PrusaSlicer --> G-code --> parser -----+
```

- The PrusaSlicer plugin runs its command line and reads the G-code file it writes.
- The G-code parser is separate from the PrusaSlicer plugin, so it can be extended to other slicers. Today it only understands PrusaSlicer's text G-code.
- Opening the file in Prusa's own G-code viewer can be an extra option. It cannot compare against our toolpath.

## Rules that keep the future open (Proposed)

We build the planar slicer first, for CoreXY printers with a single toolhead (**from Dave**), without designing these out:

| Future need | What the toolpath and interfaces must not assume |
| --- | --- |
| Non-planar | That a layer has a single height |
| 5-axis | That the nozzle always points straight down |
| Twin gantry | That only one tool moves at a time. Two gantries need shared timing and collision checks |
| Git library | That a file's hash is the part's identity. When a file changes the hash changes, but it is still the same part |

Which slicer phases already carry over is in [Pistachio-Slicer](Pistachio-Slicer.md#non-planar-and-multi-axis).

## Order of work (Proposed)

1. **Core** (done): split `SlicerCorePlugin` into a service plugin and a UI plugin, with interfaces that take a workspace, a command line that runs without the UI, and the current engine behind a slicing engine interface. See [Pistachio-Core](Pistachio-Core.md#splitting-slicercoreplugin). Opening several workspaces at once is not built.
2. **Toolpath and G-code parser** (done, for PrusaSlicer's text G-code): load a G-code file into the existing viewer. See [Pistachio-Core](Pistachio-Core.md#g-code-in-the-3d-view).
3. **PrusaSlicer plugin** (done): slice the same plate with both and compare them. Showing the comparison in the app is left. See [Pistachio-ABTesting](Pistachio-ABTesting.md).
4. **Profiles** (done, for one CoreXY printer with a single toolhead): profiles that can be managed, and one for each project. See [Pistachio-Profiles](Pistachio-Profiles.md#order-of-work-single-toolhead).
5. **Slicing** (travel moves and G-code are next for a first print), for CoreXY first (**from Dave**), in three steps: each part with Kinetica, then the whole bed, then G-code, using the comparison to check the result. STEP files open as fine triangles. Keeping their true curves and a BVH are [needed soon](Pistachio-Slicer.md#better-curves-needed-soon), for better curves (**from Dave**). See [Left to do](Pistachio-Slicer.md#left-to-do).
6. **Library:** git repositories, changed files and duplicates.
7. **Later:** non-planar, 5-axis, twin gantry, CAD. Each new type of printer gets its own plugin (**from Dave**).

Automatic tests, an MCP server and a hub for several machines have their own order of work in [Pistachio-Automation](Pistachio-Automation.md#order-of-work). Where they fit in this list is not decided.

Preparing parts early, tighter arranging and the extra build plate views also have their own order of work, in [Pistachio-Slicer](Pistachio-Slicer.md#preparing-parts-early). Where they fit in this list is not decided.

## What comes next

**From Dave, 2 January 2027.** The first two are to be documented and built now. For the others, only the design and what is missing are written down. The order of the table is not an order of work.

| What | Why | State | Where |
| --- | --- | --- | --- |
| **New Workspace** in the File menu | To start an empty workspace from the menu | Built | [Pistachio-Core](Pistachio-Core.md) |
| **3MF files**, opened like STL and STEP files | The third format that CAD projects come in | Built | [Pistachio-3MF](Pistachio-3MF.md) |
| **Git repositories** | Projects can be cloned quickly, with their STEP, 3MF and STL files. Several repositories and their folders replace the **STL Files** setting, which was a short cut | Built: add, clone, fetch, pull, log, branches, read only, and plain folders on the same list. Next: which version of a part a workspace uses | [Pistachio-Library](Pistachio-Library.md) |
| **Digital twin** with OpenUSD | Large STEP files hold a whole printer or toolhead, and are the source of truth for its STL files. The twin is the user's actual printer with its mods, such as a StealthChanger shuttle, toolhead docks or an AMS, and the printer profile follows from it | Design only | [Pistachio-Twin](Pistachio-Twin.md) |
| **Mating** of parts | To see that parts or groups of parts belong together, by names, sizes and the part tree, and move them into place. All combinations are found, also for a toolhead in a repository that is added later, and the user picks what to see. Example: an AntHead toolhead in place of the StealthChanger on a Voron 2.4. Not on the build plate, which is for preparing prints | First version built, with an assembly view to look at the combinations | [Pistachio-Mating](Pistachio-Mating.md) |
| **Manifold** plugin | [Manifold](https://github.com/andrewmcgr/manifold) is a slicer for planar, non-planar and 5-axis printing. A plugin calls its command line tool, `manifold-frontend`, and its settings are mapped to our profiles | Design only | [Pistachio-Manifold](Pistachio-Manifold.md) |
| **5-axis G-code** in the 3D view | To show what Manifold makes | Design only | [Pistachio-Toolpath](Pistachio-Toolpath.md) |

How they depend on each other (**proposed**):

- The twin needs the repositories, because that is where the CAD files of a printer and its mods come from.
- Mating needs the holes and flat faces from the STEP files, and gives the twin the place of each mod. The same faces are needed for [better curves](Pistachio-STEP.md#steps).
- The Manifold plugin can start with planar G-code. Its 5-axis results can't be checked on screen until the viewer can show them.

Our own slicing keeps its order: CoreXY with a single toolhead comes first, and tilting comes later (**from Dave**). **Proposed:** the Manifold plugin does not change that.

## Open questions

These are about the whole app. [Profiles](Pistachio-Profiles.md#open-questions), [Settings](Pistachio-Settings.md#open-questions), [Slicer](Pistachio-Slicer.md#open-questions), [A/B testing](Pistachio-ABTesting.md#open-questions) and [Automation](Pistachio-Automation.md#open-questions) have their own.

The biggest one is if Kinetica also plans the whole bed, or a separate slicer engine, see [Kinetica and the slicer engine](Pistachio-Slicer.md#kinetica-and-the-slicer-engine).

**Left for now (from Dave, 28 December 2026):** the first steps to a print, if adding parts runs Arrange, [parts that start above the plate](Pistachio-Slicer.md#known-gaps-in-the-built-phases), a window for the A/B test results, and the MCP server. Nothing is built for these until Dave comes back to them.

- Should Arrange only run when it is asked for? It no longer runs when a workspace is opened (**from Dave**), but it still runs when parts are added, see [Moving parts](Pistachio-Core.md#moving-parts). **Proposed:** yes, now that a location can be typed.
- Are `pistachio_application` and `pistachio_application_ui` the final names for the two new plugins? See [Pistachio-Core](Pistachio-Core.md#splitting-slicercoreplugin).
- Should the mesh cache belong to each workspace or to the whole application? See [Pistachio-Core](Pistachio-Core.md#mesh-cache-and-folder-scanner).
- Do we build the MCP server for testing next, and can it make changes from the start? See [Pistachio-Automation](Pistachio-Automation.md#a-smaller-first-version-for-testing).
- Code comments in the slicing engine refer to a more detailed "design doc" that is not in this repository. Should it be added here?

### Answered

| Question | Answer |
| --- | --- |
| Are external slicers the main path or a comparison tool? | A comparison tool. PrusaSlicer is used for A/B testing (**from Dave**), and Kinetica makes our own toolpaths |
| Is Kinetica a slicer? | No. It is the Spatial Motion Engine, and makes the toolpath (**from Dave**). See [Kinetica and the slicer engine](Pistachio-Slicer.md#kinetica-and-the-slicer-engine) |
| Which settings must match for a fair A/B test? | Layer height and nozzle size (**from Dave**). The test also matches line width, walls, infill and solid layers, see [The same settings on both sides](Pistachio-ABTesting.md#the-same-settings-on-both-sides) |
| What are the steps of slicing? | Each part, with repair. Then the whole bed: speeds, travel, seams and tool changes. Then G-code (**from Dave**). See [Kinetica and the slicer engine](Pistachio-Slicer.md#kinetica-and-the-slicer-engine) |
| Which printers come first? | CoreXY with a single toolhead. Tilting beds and toolheads are needed, but later (**from Dave**). See [Later](Pistachio-Slicer.md#later-tilting-the-bed-or-toolhead) |
| What else do we compare? | Outlines, holes, inner walls, solid layers, lengths and layers, see [What is compared](Pistachio-ABTesting.md#what-is-compared). Speeds and filament too. Print time has to wait until travel and acceleration are planned |
| Does the default slicer ship as a plugin, or is it built in? | As a plugin, `pistachio_kinetica` |
| Do we support every PrusaSlicer setting? | No. We want a better slicer, not a copy, and a table of what we support (**from Dave**). See [Pistachio-Settings](Pistachio-Settings.md) |
| Where is the printer profile chosen? | In the project, one for each (**from Dave**): a printer, its toolheads and a print profile. See [The profile of a project](Pistachio-Profiles.md#the-profile-of-a-project) |
| Is there one profile file for each type, or one for each profile? | One for each type, so all filaments are in one file (**from Dave**). See [How profiles are stored](Pistachio-Profiles.md#how-profiles-are-stored) |
| What do we call the command that slices a plate? | **Generate Toolpaths**, for now (**from Dave**). The app still says Slice. See [Pistachio-Slicer](Pistachio-Slicer.md#a-word-for-slice) |
| Does one plugin support every type of printer? | No. Ours is for a CoreXY printer with a single toolhead, and another type gets another plugin (**from Dave**). Which part of the work that plugin covers is open. See [One plugin for each type of printer](Pistachio-Slicer.md#one-plugin-for-each-type-of-printer) |
| Is the filament fixed by the toolhead? | No. It comes with the toolhead, and a project can use another one (**from Dave**) |
