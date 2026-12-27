# Pistachio Profiles

How Pistachio describes a printer, its toolheads, the filament and the print settings, and how those settings reach PrusaSlicer for A/B testing.

**Built:** the profile files and the filtered settings window, in [How profiles are stored](#how-profiles-are-stored). **From Dave** marks what Dave has asked for. Everything else is **proposed**.

## What we want

**From Dave:**

- Support printers with a single toolhead, several toolheads, extra axes, and several gantries.
- Start with the single toolhead.
- Use PrusaSlicer for A/B testing, with an adapter that bridges the two ways of storing profiles.
- Have toolhead profiles. A toolhead has the extruder and the nozzle, and a filament is assigned to a toolhead, as in the settings today (Slicer > Toolheads).
- Build on the config system we have. Each type of profile has its own file, with a header that says its type, and the settings window can show one type at a time. All profile files are loaded or created at startup, so that the app always works.
- Keep a printer profile in its own file, so that projects can share it. This comes from the comments on the first `PrinterProfile` class, which said to fill it from the settings "for now". The commented-out code is still in `src/adapters/ui/plugins/SlicerCorePlugin/domain/Project.h`.

The older documents only mention profiles. [Pistachio-Slicer](Pistachio-Slicer.md#project) lists "Shared Profiles" as part of a project, and [phase 8](Pistachio-Slicer.md#phase-8--motion-validation) takes a "Machine Profile" to check that the printer can follow a path.

## How profiles are stored

This part is built. The config system (`IConfigPort`, `ConfigStore`) saves to several files:

| File | Type in the header | Holds | Namespaces |
| --- | --- | --- | --- |
| `pistachio.printer.json` | `printer` | Bed size X, Y, Z | `printer.Settings` |
| `pistachio.toolhead.json` | `toolhead` | Toolheads 0 and 1 | `slicer.toolheads` |
| `pistachio.filament.json` | `filament` | Filaments 0 and 1, with the bed temperature | `filament.Settings` |
| `pistachio.print.json` | `print` | Layers, walls, max speed, infill | `slicer.Settings`, `slicer.infill` |
| `pistachio.config.json` | `application` | Everything else: window, theme, STL folder, recent files | The rest |

They are all in the folder that the app starts in. Every file starts with a header:

```json
{
  "header": {
    "type": "toolhead",
    "name": "Toolheads",
    "version": 1
  },
  "slicer.toolheads.0.generalSettings": {
    "nozzle.size": 0.2,
    "filament": "ABS"
  }
}
```

- **Loading and creating:** all files are loaded at startup. A missing profile file is created, from the values that `pistachio.config.json` still has, or else from the defaults. `pistachio_cli` creates them too.
- **Moving from the old file:** the first save takes the profile settings out of `pistachio.config.json`. If a profile file exists, it wins over leftovers in the old file.
- **A file that can't be used** (not valid JSON, no header, the wrong type, or a newer version) is left alone and never overwritten. The app uses the defaults, and the settings window says why.
- **Settings window:** one tab for each file, and **All**. Search, "Only Modified" and "Reset Filtered" work on the tab that is open.
- **Code:** a plugin adds a file with `IConfigPort::registerFile()`. The four profile files are registered in `PrinterSettings.cpp`. Code that reads a setting does not need to know its file.

**One file for each type, not for each profile.** This is how Dave's "each type of profile needs to be a single file" was read. A file can hold several profiles, as the toolheads and filaments already do.

**Limits today:**

- There is one printer and one print profile. Only toolheads 0 and 1 and filaments 0 and 1 are shown, because they are fixed in the code. Others in the file are kept, but not shown.
- Profiles can't be added, copied, renamed or deleted in the settings window.
- Only toolhead 0 is used for slicing. Hot end, fan, flow, speeds, temperatures, top and bottom layers and max speed are not used by any phase yet.

Two defaults must be corrected before any G-code is made from them:

- **Hot end fan speed is 250**, with no unit. PrusaSlicer uses 0 to 100 %.
- **Max flow is 250 mm³/s.** The stock Voron ABS profile in PrusaSlicer uses 11.

The bed temperature used to be 250 °C, and PrusaSlicer wrote that to its G-code without a warning in a test. It now belongs to the filament: 90 °C for ABS and 60 °C for PLA. The old value is dropped.

### Toolheads in the settings

The settings already have the right shape for toolheads:

```text
slicer.toolheads.0                    filament.Settings.0
  nozzle size                           name  "ABS"  <---+
  hot end: max temperature, fan         color            |
  max flow                              temperature      |
  extrusion width %                     bed temperature  |
  speeds, % of max speed                                 |
  filament  "ABS" ---------------------------------------+
```

Toolhead profiles keep this shape. Three things are missing or need to change:

- There is nothing about the extruder, such as direct drive or Bowden, and retraction.
- The filament is found by its name, so renaming a filament breaks the link.
- A toolhead is a numbered slot, not something with a name that can be reused on another printer.

## The profile model

Four kinds of profile, so that each can be changed on its own:

| Profile | Holds |
| --- | --- |
| Printer | Bed, motion systems, which toolheads are mounted and where, G-code flavor, start and end G-code |
| Toolhead (**from Dave**) | Extruder and retraction, hot end, nozzle, max flow, line width %, speeds %, and the filament assigned to it |
| Filament | Type, color, diameter, nozzle and bed temperature, cooling, max flow |
| Print | Layer heights, walls, top and bottom layers, infill, max speed |

```text
Printer
  +-- toolhead T0 --> toolhead profile --> filament profile
  +-- toolhead T1 --> toolhead profile --> filament profile
Print
```

- **The printer says where a toolhead is mounted:** its number (T0, T1), its offset, and which motion system carries it. The toolhead profile says what it is. So the same toolhead can be used on two printers, or twice on one.
- **The filament is assigned to the toolhead**, as today. A workspace can replace it for one mounted toolhead. Two identical toolheads can then share a profile and still print different colors.
- **Changing a nozzle** means picking another toolhead profile, for example "Stealthburner 0.4" or "Stealthburner 0.6".
- The workspace stores which printer and print profile it uses, and any filaments it replaces.

### One shape for all four printer styles

A printer has a list of **motion systems** and a list of **toolheads**. A motion system is a set of axes that move together. Each toolhead rides on one motion system.

| Style | Motion systems | Toolheads |
| --- | --- | --- |
| Single toolhead | 1, with X Y Z | 1 |
| Several toolheads (tool changer) | 1, with X Y Z | 2 or more |
| Multi-axis | 1, with X Y Z and rotary axes such as A and B | 1 or more |
| Several gantries | 2 or more | 1 or more on each |

The first version uses the lists, but refuses a profile that does not have exactly one motion system with X Y Z, and one toolhead. More styles can then be added without changing the code that reads it.

Left for later: rotary axes that turn the bed and not the tool, axes shared by two gantries, and collision shapes.

### In the settings files

These become more settings in the same files, not new formats. A printer gets a namespace for each motion system and each mounted toolhead, and picks its toolhead profiles from a list, the way a toolhead picks its filament today.

- Units are always mm, mm/s, mm³/s and °C. Percentages are kept where the settings use them today: line width (of the nozzle), toolhead speeds (of the max speed) and infill density.
- No inheritance to start with. PrusaSlicer needs it because it ships thousands of profiles. We can copy a profile and edit it.

### Resolved settings

Slicing engines should not read keys such as `slicer.toolheads.0`. One step, **resolve**, combines the chosen printer, toolhead, filament and print profiles into plain numbers for each toolhead, with percentages turned into mm and mm/s, checks them, and hands the same result to every engine. That is what makes an A/B test fair.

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
      Kinetica    Prusa adapter --> config.ini --> PrusaSlicer
```

Checks for a single toolhead:

- Max flow is the lower of the toolhead's and the filament's.
- Layer height is not more than the nozzle size. PrusaSlicer refuses this. Kinetica does not check.
- The bed temperature is within the printer's limit, and the nozzle temperature within the toolhead's.
- Line width makes sense for the nozzle and layer height.

## How PrusaSlicer stores profiles

Checked with PrusaSlicer 2.7.2 on Linux and the profiles that come with it.

| | Pistachio (proposed) | PrusaSlicer |
| --- | --- | --- |
| Format | JSON, one file for each type, with a header | `.ini`, a flat list of `key = value` |
| Kinds | Printer, toolhead, filament, print | Printer, filament, print. **No toolhead** |
| Reuse | Copy a profile | `inherits`, from one or more parents, some of them hidden (`*common*`) |
| Which profiles fit together | Checked when resolving | An expression in each profile, `compatible_printers_condition` |
| Several toolheads | A list of toolheads | One key with comma-separated values, such as `nozzle_diameter = 0.4,0.6` |
| Bed | Size and origin | Outline, `bed_shape = 0x0,350x0,350x350,0x350` |
| Several gantries, rotary axes | Motion systems | No setting found for either |

### Where a toolhead goes in PrusaSlicer

PrusaSlicer has no toolhead profile, so the adapter splits ours over its three kinds:

| Our toolhead | In PrusaSlicer | One value for each tool? |
| --- | --- | --- |
| Nozzle size, layer height limits | Printer | Yes |
| Retraction | Printer | Yes |
| Offset (from our printer profile) | Printer, `extruder_offset` | Yes |
| Filament temperature and max flow | Filament | Yes |
| Line width | Print | **No**, one value for the whole print |
| Speeds | Print | **No**, one value for the whole print |
| Max nozzle temperature | No setting found | We check it ourselves |

With one toolhead nothing is lost. With several, two toolheads that need different line widths or speeds can't both be sent exactly. In a test, `infill_extrusion_width = 0.45,0.7` was cut to 0.45 without a message. The adapter should refuse such a print, or warn that the A/B test is not matched. Setting the widths to 0 lets PrusaSlicer pick one for each nozzle (0.45 mm for a 0.4 nozzle, 0.68 mm for 0.6), but those are its widths and not ours.

## The Prusa adapter

It belongs in the PrusaSlicer plugin. Nothing outside that plugin should know a PrusaSlicer key.

### Out: Pistachio to PrusaSlicer

The adapter writes one complete `.ini` file and starts PrusaSlicer with `--load`. Version 2.8 and later can also pick installed profiles by name (`--printer-profile` and two more), but that would test Prusa's profile and not ours.

This was tried with a small script on our own `pistachio.config.json` and a 20 mm box. PrusaSlicer sliced it and wrote G-code with our layer height, wall count and line width.

| Pistachio | PrusaSlicer | Conversion |
| --- | --- | --- |
| Bed size X, Y | `bed_shape` | Size to outline |
| Height | `max_print_height` | None |
| Nozzle size | `nozzle_diameter` | None |
| Layer height, first layer height | `layer_height`, `first_layer_height` | None |
| Toolhead line width, % of nozzle | `extrusion_width` and six more width keys | **To mm.** See below |
| Wall count | `perimeters` | None |
| Top and bottom layers | `top_solid_layers`, `bottom_solid_layers` | Send 0 until Kinetica has phase 6c, so that both do the same |
| Infill density, angle | `fill_density`, `fill_angle` | Add the `%` sign |
| Infill type | `fill_pattern` | By name. Kinetica only has `rectilinear` |
| Toolhead speeds, % of max speed | `perimeter_speed`, `infill_speed`, `travel_speed` | To mm/s |
| Filament bed temperature | `bed_temperature`, `first_layer_bed_temperature` | None |
| Filament temperature | `temperature`, `first_layer_temperature` | None |
| Toolhead retraction (new) | `retract_length`, `retract_speed` | None |

### Traps

1. **A width in % means something else.** We use a percentage of the nozzle. PrusaSlicer uses a percentage of the layer height. With a 0.4 mm nozzle and 0.2 mm layers, our 112 % is 0.448 mm, but PrusaSlicer turned `112%` into 0.22 mm. Always send mm.
2. **PrusaSlicer fills in what is missing, without saying so.** An unknown key is ignored, and a missing key gets a default: 3 walls, `stars` infill, 200 °C. A whole vendor file given to `--load` was ignored too, and only defaults came out. All three finished without an error. So the adapter must write every setting that matters, then compare them with the settings that PrusaSlicer lists at the end of its G-code file.
3. **PrusaSlicer does more than Kinetica by default.** For a matched test, turn off the skirt, brim, supports, gap fill, thin walls, infill overlap and elephant foot correction, and use `perimeter_generator = classic`.

### In: PrusaSlicer to Pistachio

Useful to start from a tested profile, such as the stock Voron one, instead of typing it in.

- Take a printer, print and filament profile, follow `inherits`, and convert the keys in the table above.
- Make a toolhead profile from the nozzle and retraction settings of the printer, and the line width and speeds of the print profile.
- Keep the keys that Pistachio does not know, in a `prusaSlicer` section of our file, so they are not lost and can be sent back.
- Report what was converted, kept or skipped.

A test script did the first part for the Voron v2 350 with a 0.4 mm nozzle, 0.2 mm layers and ABS: 61 printer, 111 print and 40 filament settings. PrusaSlicer sliced the result.

The Pistachio profile is the source of truth. Importing is a one-time copy, not a two-way sync.

## A difference the A/B test will show at once

With the same settings, the walls will not line up:

| 0.224 mm lines, 0.2 mm layers | Distance between walls |
| --- | --- |
| Kinetica (read from `WallGenerationPhase.cpp`) | 0.224 mm, the full line width |
| PrusaSlicer (measured in its G-code) | 0.181 mm |

PrusaSlicer treats a line as having rounded sides, and moves the lines closer so that they press together. The distance is `width - layer height x (1 - pi/4)`. Kinetica places them a full width apart, which would leave small gaps between walls. This is worth changing in Kinetica, and should not be hidden in the adapter.

## Two kinds of A/B test

- **Matched (first):** both slicers get the same resolved settings, and the extras are off. This checks Kinetica.
- **As tuned (later):** PrusaSlicer uses its own profile with everything on. This shows how far Kinetica is from a good print.

PrusaSlicer has no setting for several gantries or rotary axes, so those printers can't be A/B tested with it. The test can cover single toolhead printers, and later several toolheads that print one at a time: a two-toolhead `.ini` with different nozzles did slice with tool changes.

## Order of work, single toolhead

1. **Profile files** (**done**): one file for each type, created when missing, and a settings window that filters by type.
2. **Profiles you can manage:** names for toolheads, showing every profile that is in a file, and adding, copying and deleting them. A printer picks its toolhead.
3. **Resolve:** a service in `pistachio_application`. Kinetica and the build plates use its result in place of `slicer.toolheads.0` and `bed.size`. Slices must come out the same as before.
4. **Prusa adapter, out:** write the `.ini`. Add an option to `pistachio_cli` that saves it, so it can be tested without the app.
5. **Prusa adapter, in:** import the Voron profile.
6. **Choosing a printer for a workspace:** the choice is saved in the workspace.

Running PrusaSlicer and reading its G-code come after step 4. They are steps 2 and 3 of the order of work in [Pistachio-Design](Pistachio-Design.md#order-of-work-proposed).

After that: several toolheads (needs a toolhead for each part, and layers matched by height), then several gantries and multi-axis.

## Open questions

- Which printer comes first? The example is a Voron 2.4 350, because the bed size in the settings is 350 x 350.
- Should the profile files be in git? They are not ignored and not added yet.
- Should a project keep its own copy of the profiles, so that an old project slices the same after a profile is edited?
- Which PrusaSlicer version do we test against? Its defaults and keys can change between versions.
