# Pistachio Profiles

How Pistachio describes a printer, its toolheads, the filament and the print settings, and how those settings reach PrusaSlicer for A/B testing.

**Built:** the profile files and the settings window that manages them, in [How profiles are stored](#how-profiles-are-stored), the profile of each project, in [The profile of a project](#the-profile-of-a-project), and slicing with Prusa presets, unchanged or with our settings as overrides, in [The Prusa adapter](#the-prusa-adapter). **From Dave** marks what Dave has asked for. Everything else is **proposed**.

## What we want

**From Dave:**

- Support printers with a single toolhead, several toolheads, extra axes, and several gantries.
- Start with the single toolhead, on a CoreXY style printer. Our plugin only supports that, and another type of printer gets another plugin. See [One plugin for each type of printer](Pistachio-Slicer.md#one-plugin-for-each-type-of-printer).
- Use PrusaSlicer for A/B testing, with an adapter that bridges the two ways of storing profiles.
- A/B test with the Prusa CORE One profile `preset-printer-coreone-oak.yaml` from PrusaSlicer 3.0.0-beta1.
- Pass Prusa's profiles through and rely on them by default. When Pistachio implements a setting, the adapter gets an explicit override for it.
- Have toolhead profiles. A toolhead has the extruder and the nozzle, and a filament is assigned to a toolhead, as in the settings today (Slicer > Toolheads).
- Build on the config system we have. Each type of profile has its own file, with a header that says its type, and the settings window can show one type at a time. All profile files are loaded or created at startup, so that the app always works.
- Each project has one profile: a printer, a toolhead for each place that the printer has, and a print profile. When anything in a project is selected, the settings switch to that project's profile.
- The filament comes with the toolhead, but a project can use another one.
- A window to the right of the tree shows the profile of the current project. Settings can be overridden there, and a Slice button at the bottom does the same as the one in the toolbar.
- Create several profiles and pick one before slicing.
- Keep a printer profile in its own file, so that projects can share it. This comes from the comments on the first `PrinterProfile` class, which said to fill it from the settings "for now". The commented-out code is still in `src/adapters/ui/plugins/SlicerCorePlugin/domain/Project.h`.

The older documents only mention profiles. [Pistachio-Slicer](Pistachio-Slicer.md#project) lists "Shared Profiles" as part of a project, and [phase 8](Pistachio-Slicer.md#phase-8--motion-validation) takes a "Machine Profile" to check that the printer can follow a path.

## How profiles are stored

This part is built. The config system (`IConfigPort`, `ConfigStore`) saves to several files:

| File | Type in the header | Each profile holds | Namespaces |
| --- | --- | --- | --- |
| `pistachio.printer.json` | `printer` | Bed size X, Y, Z and the number of toolheads | `printer.Settings` |
| `pistachio.toolhead.json` | `toolhead` | Nozzle, hot end, flow, line width, speeds, and its filament | `slicer.toolheads` |
| `pistachio.filament.json` | `filament` | Color, temperature, bed temperature | `filament.Settings` |
| `pistachio.print.json` | `print` | Layers, walls, max speed, infill | `slicer.Settings`, `slicer.infill` |
| `pistachio.config.json` | `application` | No profiles, but everything else: window, theme, recent files | The rest |
| `pistachio.library.json` | `library` | No profiles, but the list of [git repositories and folders](Pistachio-Library.md#the-list-of-repositories) | None, `RepositoryList` reads it |

They are all in the folder that the app starts in. Every file starts with a header, and a profile file has a list of named profiles after it:

```json
{
  "header": { "type": "toolhead", "name": "Toolheads", "version": 2 },
  "profiles": [
    {
      "id": "revo-0-4",
      "name": "Revo 0.4",
      "settings": {
        "slicer.toolheads.generalSettings": { "nozzle.size": 0.4, "filament": "abs" }
      }
    }
  ]
}
```

- **Id and name:** the id is made from the first name and never changes. Projects and toolheads refer to it, so a profile can be renamed without breaking anything. Two profiles in a file can't have the same name.
- **Loading and creating:** all files are loaded at startup. A missing profile file is created with the first profiles: Printer 1, Toolhead 1 and 2, ABS and PLA, and Print 1. `pistachio_cli` creates them too.
- **Older files:** a version 1 file had one printer, one print profile, and numbered toolheads and filaments. Each becomes a profile with the same values. So do profile settings that `pistachio.config.json` still has, if there is no profile file. The file is changed at the first save. An older Pistachio does not use a version 2 file, and leaves it alone.
- **A file that can't be used** (not valid JSON, no header, the wrong type, or a newer version) is left alone and never overwritten. The app uses the defaults, and the settings window says why.
- **Code:** a plugin adds a file with `IConfigPort::registerFile()`, and the file has profiles if `firstProfiles` is not empty. The four profile files are registered in `PrinterSettings.cpp`.

**One file for each type, not for each profile** (**from Dave**). All filaments are in one file, for example.

### In the settings window

There is one tab for each file, and **All**. The tab of a profile file has a list of its profiles on the left:

- **New** adds a profile with the default values, **Copy** adds one with the values of the shown profile, and **Delete** asks first. These and a new name are saved straight away. Changed values are saved with **Save**, as before.
- A profile that the current project uses can't be deleted, and neither can the last one in a file. Other projects and workspaces are not checked. If one uses a deleted profile, it is [shown as missing](#the-profile-of-a-project).
- Search, "Only Modified" and "Reset Filtered" work on the shown profile. **All** shows the profiles that the current project uses. What a project overrides is not shown or changed in this window.

### The values in use

Code that reads a setting does not need to know its file or profile. `IConfigPort::get()` gives the value from the profile in use, or the one that the project [overrides](#overriding-settings). A printer can have several toolheads, so a number in the namespace is the place: `slicer.toolheads.1.generalSettings` is the toolhead in T1, and `filament.Settings.1.generalSettings` is its filament. Without a number it is T0.

`snapshot()` makes a copy of all settings. Each slice works with its own copy, with the profile of the plate's project, so selecting another project or changing a setting does not affect a slice that is running.

**Limits today:**

- Only toolhead T0 is used for slicing. Travel speed is not used yet, because there are no travel moves.
- **The hot end fan settings of the toolhead are not used.** They are 250, with no unit. The fan that cools the print is in the filament, in %, because PLA and ABS need different cooling.
- **Max flow was 250 mm³/s**, and is 11 in new profiles, as in PrusaSlicer's stock Voron ABS profile. A profile that was saved before keeps 250, so nothing is slowed down there.

### Profiles for the CORE One

Three profiles are added to the files once, next to the ones that are there, which do not change. If you delete one, it does not come back.

| Type | Name | Values |
| --- | --- | --- |
| Printer | Prusa CORE One | 250 x 220 x 270 mm |
| Toolhead | CORE One 0.4 HF | 0.4 mm nozzle, hot end up to 290 °C, max flow 21 mm³/s, with Generic PLA |
| Filament | Generic PLA | 225 °C, 230 °C in the first layer, bed 60 °C, fan 100 %, at least 8 s for a layer |

The values are from [the A/B test profile](#the-ab-test-profile), except the hot end limit, which is from [Prusa](https://www.prusa3d.com/en/core-one/). The max flow of 21 is for PLA. Another filament in that toolhead can need less.

The bed temperature used to be 250 °C, and PrusaSlicer wrote that to its G-code without a warning in a test. It now belongs to the filament: 90 °C for ABS and 60 °C for PLA. The old value is dropped.

## The profile of a project

This part is built. **From Dave:** one profile for each project, with a printer, its toolheads and a print profile.

The [profile panel](Pistachio-Core.md#profile-panel), to the right of the tree, shows the profile of the current project. At its top are lists to pick the **Printer**, the **Toolhead** and the **Print** profile. If the printer has more than one toolhead, there is a list for each: T0, T1 and so on. The number is the setting **Toolheads** of the printer, 1 to 16.

- **Switching:** selecting a project, or a plate or part in it, makes it the current project. The settings then have the values of its profile, and the 3D view shows its plates.
- **The filament comes with the toolhead**, and a project can use another one (**from Dave**). Below each toolhead is a **Filament** list, with a rectangle in the color of each filament. "(from toolhead)" follows the toolhead profile, also when that gets another filament later. Any other choice is only for this project and that toolhead's place, T0 or T1, and stays when another toolhead is picked there. The toolhead profile does not change.
- **The bed belongs to the project's printer.** The plates of a project always have the bed size of its own printer, also when another project is current. When another printer is picked, parts keep their distance to the front left corner. On a smaller bed some can hang over the edge until Arrange is pressed.
- **Saving:** the ids are saved with the project in the workspace file, and the values stay in the profile files. A project from before this gets the first profile of each type. Picking a profile is one undo step.
- **New project** starts with the profile of the current project and one empty plate.
- **A missing profile**, for example in a workspace from another computer, is shown in red. Slicing is refused until another one is picked, because a print with different settings is worse than none. The same goes for a missing filament, unless the project uses another one.
- **Command line:** `pistachio_cli` slices with the profile of the plate's project, and prints it. It prints the overridden settings too. `--nozzle` and `--layer-height` win over both for one run.

```json
"profile": { "printer": "big-printer", "toolheads": [ "revo-0-6", "revo-0-4" ], "filaments": [ "", "pla" ], "print": "draft" }
```

An empty filament means the toolhead's own. `filaments` is left out if they all are.

The code is in `src/ports/ProjectProfiles.h`, `src/domain/ProjectProfile.h` and `ProfilePanel`. `BuildPlateViews::followProject()` does the switching.

### Overriding settings

Below the lists, the panel shows the settings of the print profile, each toolhead, each filament and the printer. Changing a value there overrides it for this project only. The profile does not change, and neither do other projects that use it.

- **An overridden setting** has a yellow name and a button to go back to the value of the profile. The tooltip of the name shows that value. The title of a section counts its overrides, and **Reset all** removes them.
- **Setting the value of the profile again** removes the override too. A setting that is not overridden follows the profile when that is edited.
- **Overrides stay** when another profile is picked, like the filament. Those of a toolhead or filament belong to the place, T0 or T1. If the printer has no T1, they are kept but not used.
- Each change is one undo step.
- **Bed size** can be overridden too, and the plates follow it. The number of toolheads can't, because it is part of the printer.
- **New project** does not copy the overrides.

They are saved with the project, by namespace and key:

```json
"overrides": { "slicer.Settings": { "slicer.layerHeight": 0.4 }, "slicer.toolheads.1.generalSettings": { "nozzle.size": 0.8 } }
```

The settings get them with `IConfigPort::useOverrides()`. `getFrom()` still gives the value of the profile.

**Current limits:** projects can't be renamed or deleted. Any toolhead can be picked for any printer. Nothing about the extruder, such as direct drive or Bowden, and retraction is in the toolhead yet.

### Filaments that affect the toolhead (Proposed)

**From Dave:** some filaments affect the toolhead settings. Today they don't: picking another filament changes nothing in the toolhead profile or in the project's other choices.

Dave's proposed solution for now, which is not final: **ask the user**. This may need a dialog with a table of the settings, with the name, the values, and what would be used or ignored.

Still to work out: which toolhead settings a filament can hold, when the dialog comes up, and where the answer is kept. The project's overrides would be a natural place, because they leave both profiles as they are.

## The profile model

Four kinds of profile, so that each can be changed on its own:

| Profile | Holds |
| --- | --- |
| Printer | Type of printer, bed, motion systems with their maximum speed and acceleration, which toolheads are mounted and where, G-code flavor, start and end G-code |
| Toolhead (**from Dave**) | Extruder and retraction, hot end, nozzle, max flow, line width %, speeds %, and the filament assigned to it |
| Filament | Type, color, diameter, nozzle and bed temperature, cooling, max flow, pressure advance |
| Print | Layer heights, walls, top and bottom layers, infill, max speed, and a few accelerations |

```text
Printer
  +-- toolhead T0 --> toolhead profile --> filament profile
  +-- toolhead T1 --> toolhead profile --> filament profile
Print
```

- **The printer says where a toolhead is mounted:** its number (T0, T1), its offset, and which motion system carries it. The toolhead profile says what it is. So the same toolhead can be used on two printers, or twice on one. The number of toolheads is built, the offset and motion system are not.
- **The filament is assigned to the toolhead**, and a project can replace it for one place. Two identical toolheads can then share a profile and still print different colors.
- **Speed and acceleration:** the printer has the limits, and the print profile what is wanted within them. See [Acceleration and smooth motion](Pistachio-Slicer.md#acceleration-and-smooth-motion).
- **Resonance:** the printer profile could also hold the frequencies to stay away from, see [Smooth and quiet motion](Pistachio-Slicer.md#smooth-and-quiet-motion).
- **Pressure advance** depends on the nozzle too: Prusa uses another value for each nozzle size. So it is one of the settings where [the filament and the toolhead](#filaments-that-affect-the-toolhead-proposed) meet.
- **Changing a nozzle** means picking another toolhead profile, for example "Stealthburner 0.4" or "Stealthburner 0.6".
- The project stores which printer, toolheads and print profile it uses, and any filaments it replaces.

### Printer types

**From Dave:** each type of printer gets its own plugin, and the one we have is for a CoreXY printer with a single toolhead. So one plugin does not have to handle every row of the table below.

**Proposed:** the profile files still describe all types in the same way, so that the settings window, the projects and the shared slicing phases don't need a version for each. A printer has a list of **motion systems** and a list of **toolheads**. A motion system is a set of axes that move together. Each toolhead rides on one motion system.

| Type | Motion systems | Toolheads |
| --- | --- | --- |
| Single toolhead, CoreXY (the plugin we have) | 1, with X Y Z | 1 |
| Several toolheads (tool changer) | 1, with X Y Z | 2 or more |
| Multi-axis | 1, with X Y Z and rotary axes such as A and B | 1 or more |
| Several gantries | 2 or more | 1 or more on each |

The printer profile says which type it is, and that chooses the plugin. The CoreXY plugin refuses any other type, and a profile that does not have exactly one motion system with X Y Z, and one toolhead. Neither the type nor the check is built: today the number of toolheads can be set to 16, and slicing uses the first one.

Left for later: rotary axes that turn the bed and not the tool, axes shared by two gantries, and collision shapes.

### In the settings files

These become more settings in the same files, not new formats. A printer gets a namespace for each motion system and each mounted toolhead.

- Units are always mm, mm/s, mm³/s and °C. Percentages are kept where the settings use them today: line width (of the nozzle), toolhead speeds (of the max speed) and infill density.
- No inheritance in our files. PrusaSlicer needs it because it ships thousands of profiles, and it can combine them for us (see [the adapter](#the-prusa-adapter)).

### Resolved settings

Slicing engines should not read keys such as `slicer.toolheads.0`. One step, **resolve**, combines the chosen printer, toolhead, filament and print profiles into plain numbers for each toolhead, with percentages turned into mm and mm/s, checks them, and hands the same result to the [steps of slicing](Pistachio-Slicer.md#kinetica-and-the-slicer-engine) and to the Prusa adapter. The Prusa adapter only sends the settings on its override list, and the Prusa profile decides the rest.

```text
printer + toolhead + filament + print profiles
                |
                v
        resolve and check
                |
                v
        resolved settings
           /          \
          v            v
    Kinetica      Prusa adapter --> overrides on the Prusa profile --> PrusaSlicer
```

Checks for a single toolhead:

- Max flow is the lower of the toolhead's and the filament's.
- Layer height is not more than the nozzle size. PrusaSlicer refuses this. Kinetica does not check.
- The bed temperature is within the printer's limit, and the nozzle temperature within the toolhead's.
- Line width makes sense for the nozzle and layer height.

## The A/B test profile

**From Dave.** The preset files come with PrusaSlicer 3.0.0-beta1, in `resources/presets/prusa-research-fff/PrusaResearch/`:

| Choice | Value | Where it comes from |
| --- | --- | --- |
| Printer | Prusa Signature Oak, model `COREONEOAK` | `preset-printer-coreone-oak.yaml`, picked by Dave |
| Tool | `0.4HF`, a 0.4 mm high-flow nozzle | Prusa's default for this printer, in `vendor.yaml` |
| Sheet | Satin | The same |
| Print | `0.20mm BALANCED @COREONE 0.4HF` | Prusa's default for a 0.4 mm nozzle |
| Filament | Generic PLA | **Proposed**, not chosen yet. Prusa's default is Prusament PLA |

These choices give about 250 settings. The ones that matter first:

| Setting | Value |
| --- | --- |
| Bed and height | 250 x 220 x 270 mm |
| Layer height, first layer | 0.2 mm, 0.2 mm |
| Walls, top and bottom layers | 2, 5, 3 |
| Line width | 0.45 mm. First layer 0.5, top 0.42 |
| Infill | 15 % grid, 45 degrees |
| Wall generator | Arachne (walls of variable width) |
| Speed: walls, outer wall, infill, travel | 150, 200, 150, 350 mm/s |
| Nozzle, bed | 225 °C (230 on the first layer), 60 °C |
| Max flow | 21 mm³/s |
| Retraction | 0.7 mm at 45 mm/s |

PrusaSlicer 3.0.0-beta1 itself gave these values when it saved the combined settings. Two exact preset names are needed to get them: `Prusa Signature Oak 0.4 HF` for the printer with its tool, and `Generic PLA@COREONE HF0.4@COREONE 0.4` for the filament.

Pistachio's own printer must match before a test. The [profiles for the CORE One](#profiles-for-the-core-one) do. With the first profiles, the bed starts at 350 x 350 in `pistachio.printer.json`, and has to be set to 250 x 220 x 270 for the test. The nozzle of the first toolhead starts at 0.2 mm, and `--nozzle 0.4` changes it for one run.

## How PrusaSlicer stores profiles

### Version 3.0: YAML presets

Read from the preset files. A file holds several presets, separated by `---`. Each has a `kind`, an `id` and `values`.

| Kind | Holds |
| --- | --- |
| `printer` (in `vendor.yaml`) | Model, number of tools, and features such as `input_shaper` |
| `tool` (in `vendor.yaml`) | The nozzle: `nozzle_diameter` and `nozzle_high_flow`. Not as settings, but as facts that conditions can ask about |
| `printer_config` (in `vendor.yaml`) | A ready set: printer, tools and sheet, such as `c1oak` |
| `printer` (in `preset-printer-*`) | Bed shape, machine limits, start and end G-code |
| `print` | Layers, walls, widths, speeds, infill, support, and **also retraction** |
| `tool_print` | Print settings for one tool. Used by the multi-tool XL. For the CORE One it is an empty "no tool" |
| `filament` | Temperatures, cooling, max flow, pressure advance. Can replace a print setting, such as `travel_max_lift` |

A preset is put together in this order, and a later value wins:

1. The presets in `inherits`, in order. Names like `*common*` are hidden parents.
2. Its own `values`.
3. Its `variants`, which can hold more variants. One with a `condition` counts only if that is true, for example `tool.nozzle_diameter == 0.4` or `printer.model == "COREONEOAK"`. One with a visible name is a choice for the user.

So one name can mean different values. Generic PLA has a max flow of 21 mm³/s with the high-flow nozzle and 15 with the normal one.

### Next to our four profiles

| Pistachio | PrusaSlicer 3.0 | PrusaSlicer 2.x |
| --- | --- | --- |
| Printer | `printer`, `printer_config` | Printer |
| Toolhead | `tool` for the nozzle. Retraction, widths and speeds are in `print` or `tool_print` | No toolhead. Split over the other three |
| Filament | `filament` | Filament |
| Print | `print` | Print |
| Several gantries, rotary axes | None found in the CORE One files | No setting found |
| Format | YAML presets | `.ini` |

Version 3.0 is closer to our model than 2.x, because a print can have settings for one tool. In 2.x, line widths and speeds are one value for the whole print. How well 3.0 handles toolheads that differ is still to be tested, with several toolheads.

## The Prusa adapter

**From Dave:** Prusa's profiles are passed through and used by default. A setting that Pistachio implements becomes an explicit override in the adapter.

It belongs in the PrusaSlicer plugin, `pistachio_prusa`. Nothing outside that plugin should know a PrusaSlicer key.

**Built:** slicing a plate with the Prusa presets, unchanged, and [the overrides](#the-override-list) that an A/B test adds to get the same print as Pistachio's. From the Pistachio folder, this slices with the unchanged presets:

```text
pistachio_cli workspace.json --plate "Plate 1" --prusaslicer <PrusaSlicer.exe> --prusa out.gcode
```

This writes `out.gcode`, and `out.settings.json` with every setting that PrusaSlicer used. The program can also be set once, in the settings window under PrusaSlicer. The visible parts of the plate are sent as one STL, so for PrusaSlicer they are one object in one color.

```text
names of the Prusa presets
        |
        v
PrusaSlicer combines them  -->  complete Prusa settings
                                        |
Pistachio settings  -->  override list  |
                              |         |
                              v         v
                        Prusa settings with our overrides  -->  slice
                                        |
                                        v
                          check that every override arrived
```

### Let PrusaSlicer read its own files

The adapter should not read the YAML. The rules above are Prusa's, they are new, and they can change before 3.0 is finished. PrusaSlicer combines the presets itself, and takes our overrides on its command line:

```text
PrusaSlicer.exe --datadir <our folder>
  --printer-profile "Prusa Signature Oak 0.4 HF"
  --print-profile "0.20mm BALANCED @COREONE 0.4HF"
  --material-profile "Generic PLA@COREONE HF0.4@COREONE 0.4"
  --perimeters=3
  -g -o out.gcode part.stl
```

**Tested** with 3.0.0-beta1 on Windows and a 20 mm box:

| Test | Result |
| --- | --- |
| The presets alone | Sliced, with 2 walls |
| The presets and `--perimeters=3` | 3 walls |
| Saving the complete settings with `--save`, then slicing with `--load` | The same G-code commands as the presets alone |
| Changing `perimeters` in the saved file, then `--load` | 3 walls, and no other setting changed |
| Presets and `--load` together | **The file is ignored**, with no warning |
| A part with `--dont-arrange` | Stays exactly where it is. Without it, PrusaSlicer moves it to the middle |
| A part that is off the bed | Refused, exit code 1 |
| `--save` in the same run as slicing | **No settings file**, with no warning. So the adapter runs twice |
| A misspelt setting on the command line | Refused, exit code 109 |
| A misspelt setting in the file | **No warning**, and a built-in default is used |
| A misspelt or short preset name, such as `Generic PLA` | Refused, exit code 1 |

So overrides go on the command line and not into a settings file, because there a wrong name is refused. For each slice the adapter also:

- uses `--datadir` with its own folder, so the user's PrusaSlicer profiles are not touched. PrusaSlicer fills an empty folder with its own presets. It still writes to its log in the user's folder.
- runs the presets with `--save` first, and keeps that file with the result. Checking in that file that every override arrived is **not built**. A misspelt setting is refused, as the table shows.
- checks that the output file exists.

The exact preset names are listed by `--query-print-tool-filament-profiles`. They can't be put together from parts: it is `Generic PLA@COREONE HF0.4@COREONE 0.4`, but `Prusament PLA @COREONE HF0.4@COREONE 0.4` with a space.

The saved settings are one JSON file, with the sections `print_settings`, `toolprint_settings`, `filament_settings` and `printer_settings`. A number that can also be a percentage is saved as `{"value": 0.45, "is_percent": false}`. The nozzle size is not among the settings, but under `preset`, with the tool.

The printer, filament and print profiles each store the name of the Prusa preset they go with, in the setting PrusaSlicer Preset. The filament is the one of the toolhead in T0. The nozzle is part of the Prusa printer name, so it is a choice of preset and not an override.

### The override list

**Built:** the list is in the adapter's code, `matchedSettings()` in `PrusaSettings.cpp`. A setting that is not on it is always Prusa's. It is used by the matched A/B test, and not by `--prusa`.

These carry over a Pistachio setting, because Kinetica uses it:

| Pistachio | Prusa key | Conversion |
| --- | --- | --- |
| Layer height, first layer height | `layer_height`, `first_layer_height` | None |
| Wall count | `perimeters` | None |
| Top and bottom layers | `top_solid_layers`, `bottom_solid_layers` | None |
| Toolhead line width, % of nozzle | `extrusion_width` and six more width keys | To mm |
| Infill density, angle | `fill_density`, `fill_angle` | Add the `%` sign |
| Infill type | `fill_pattern`, and the ones for top and bottom | Always `rectilinear`, the only one Kinetica has |
| Filament diameter, flow multiplier, max flow | `filament_diameter`, `extrusion_multiplier`, `filament_max_volumetric_speed` | None |
| Speeds of walls and infill, and of the first layer | `perimeter_speed`, `infill_speed`, `first_layer_speed` and the ones for other kinds of line | To mm/s |
| Minimum layer time | `slowdown_below_layer_time`, and `min_print_speed` is 20 | None |
| Nozzle and bed temperature, fan | `temperature`, `bed_temperature`, the ones for the first layer, and the fan speeds | None |

These wait until Pistachio does something with them: travel speed, retraction and acceleration. Until then Prusa's values are used. [Pistachio-Settings](Pistachio-Settings.md) lists every PrusaSlicer setting and what we support.

The others are needed for the test itself, not for a Pistachio setting:

- **Text G-code:** this profile makes binary G-code, which our comparison can't read. An output name that ends in `.gcode` is enough to get text, so this needs no override.
- **What Kinetica can't make** is turned off: supports, raft, skirt, brim, gap fill, thin walls and extra walls. `perimeter_generator` is `classic`, because Kinetica has no walls of variable width.
- **What changes the size of the part** is turned off too. Prusa's ABS preset makes it 0.22 % bigger, because ABS shrinks (`filament_shrinkage_compensation_xy` and `_z`).

### Traps

1. **A width in % may mean something else.** We use a percentage of the nozzle. PrusaSlicer 2.7.2 uses a percentage of the layer height: it turned `112%` into 0.22 mm where we mean 0.448 mm. Always send mm, whatever 3.0 does.
2. **A settings file can be wrong without a warning.** PrusaSlicer 2.7.2 and 3.0.0-beta1 both drop an unknown key and use a default for a missing one. This is why overrides go on the command line.
3. **The start G-code is for one printer.** It checks for the model `COREONEOAK` and the nozzle type. Don't print the test G-code on another printer.
4. **Old profiles have a max flow of 250 mm³/s**, which a matched A/B test sends to PrusaSlicer. Use the profiles for the CORE One.
5. **The presets can be updated.** Prusa's file says version 1.0.22. Save the version and the complete settings with each test result, so that a test can be repeated.


## Differences that are fixed

**The distance between walls is now the same.** Kinetica used to place walls a full line width apart: 0.224 mm for 0.2 mm layers, and 0.181 mm in PrusaSlicer. Now both press the lines together, see [Walls](Pistachio-Slicer.md#walls).

**The layer count is now the same.** Kinetica used to cut at the top of each layer and lost the last one: 149 layers for a 30 mm cube, and 150 from PrusaSlicer. Now both cut in the middle, see [Slicing](Pistachio-Slicer.md#planar).

The scores of 25 models, and what still differs, are in [Pistachio-ABTesting](Pistachio-ABTesting.md#the-walls-of-25-models).

## Two kinds of A/B test

Both are built:

- **Matched (the default):** the Prusa profile with all overrides on the list, and the extras that Kinetica lacks turned off. This checks Kinetica.
- **As tuned (`--ab-own-settings`):** the Prusa profile with no overrides. This shows how far our toolpaths are from a good print.

Every setting that we implement moves the two closer together.

No PrusaSlicer setting was found for several gantries or rotary axes, so those printers can't be A/B tested with it.

## Order of work, single toolhead

1. **Profile files** (**done**): one file for each type, created when missing, and a settings window that filters by type.
2. **Profiles you can manage** (**done**): named profiles that can be added, copied and deleted.
3. **Prusa adapter, pass-through** (**done**): slice with the CORE One profile and no overrides, from `pistachio_cli`.
4. **Resolve:** a service in `pistachio_application`. Kinetica and the build plates use its result in place of `slicer.toolheads.0` and the bed size settings. Slices must come out the same as before.
5. **Prusa adapter, overrides** (**done** for the settings that Kinetica uses, all at once and before step 4): new ones are added when Kinetica implements the setting. Checking that each one arrives is left.
6. **Choosing the profile of a project** (**done**, before step 4): printer, toolheads and print profile, saved in the workspace.

Comparing the two slicers is in [Pistachio-ABTesting](Pistachio-ABTesting.md). Running PrusaSlicer and reading its G-code were steps 2 and 3 of the order of work in [Pistachio-Design](Pistachio-Design.md#order-of-work-proposed), and are done.

After that, each with [a plugin of its own](Pistachio-Slicer.md#one-plugin-for-each-type-of-printer) (**from Dave**): several toolheads (needs a toolhead for each part, and layers matched by height), then several gantries and multi-axis.

## Open questions

- How should a filament change the settings of its toolhead? The [proposed solution](#filaments-that-affect-the-toolhead-proposed) is to ask the user.
- Which filament is used for the A/B test? Today it is the one of the project's first toolhead, which is ABS by default, so Prusa's `Generic ABS`. Generic PLA is proposed. It does not matter for walls and solid layers, because the shrinkage is turned off.
- Should Pistachio's own defaults change to the CORE One (bed 250 x 220 x 270, 0.4 mm nozzle)? The A/B tests now need this by hand or on the command line.
- Should the profile files be in git? They are not ignored and not added yet.
- Should a project keep its own copy of the profiles, so that an old project slices the same after a profile is edited?
- When do we move from 3.0.0-beta1 to a newer version? Keys and presets can still change.
