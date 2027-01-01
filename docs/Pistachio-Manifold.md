# Pistachio and Manifold

How Pistachio can slice with [Manifold](https://github.com/andrewmcgr/manifold), which settings go where, and what is missing on both sides. This is the plan of 1 January 2027. Nothing here is built. **From Dave** marks what Dave has asked for. Everything else is **proposed**.

Manifold was read at version 0.17.1 (commit `e980b19`), and its command line program was run on Linux. What is marked **tested** was seen there. Nothing was printed.

## What we want

**From Dave:**

- Manifold is a new slicer by Andrew, a friend of Dave's. It focuses on planar, non-planar and 5-axis printing.
- Another plugin calls the `manifold-frontend` command line program.
- A mapping between the printer profiles of Manifold and Pistachio.
- What to change or implement, and what is missing.

## What Manifold is

- **Layers follow the part.** It fills the part with a 3D grid, works out in which order every point can be printed, and cuts curved layers from that. A planar mode gives flat layers.
- **It writes finished G-code**, with speeds, flow, pressure advance, supports, tool changes, and start and end G-code. Pistachio can't do any of that yet, so this would be the first way to slice and print from Pistachio without PrusaSlicer.
- **It reads** STEP, STL, OBJ and 3MF.
- **It writes G-code for** Klipper, Prusa, RepRapFirmware and Bambu Lab.
- **Kinds of printer:** 3 axes, a tilting bed (A and B), and a tilting and turning bed (B and C). For its 6-axis robot arm, there is a preset but no G-code with the extra axes yet.
- **License:** MIT. There is a ready-made Windows version, a 182 MB zip.

It overlaps with the plans for Kinetica, such as curved layers and planning the whole bed. Manifold does not replace Kinetica. It shows non-planar and 5-axis results early, and is something to compare with.

## The plugin

**Proposed:** a service plugin `pistachio_manifold`, built like [the Prusa adapter](Pistachio-Profiles.md#the-prusa-adapter). Nothing outside it knows a Manifold setting.

```text
plate  --> 3MF file ----------------+
                                    v
project profile --> settings --> manifold-frontend slice --> G-code --> reader --> 3D view
                                                                |
                                                                +--> save, print
```

```text
manifold-frontend slice
  --printer "Voron 2.4 350" --tool "0.4mm Voron A4T (Standard)"
  --filament "Generic ABS" --process "0.20mm Standard Non-Planar"
  -s slicing.layer_height.target_mm=0.2
  --no-arrange -o out.gcode plate.3mf
```

### What was tested

| Test | Result | What the plugin has to do |
| --- | --- | --- |
| An STL away from the middle | **Moved to the middle of the bed** | Don't send STL files |
| Two STL files with `--no-arrange` | **Both printed in the same place**, with no error | The same |
| A 3MF with two parts | Both keep their places | Send the plate as one 3MF |
| Where 0, 0 is in a 3MF | The **middle of the bed** | Subtract half the bed size. Ours is the front left corner |
| A part over the edge of the bed | **Sliced anyway**, exit code 0 | Check this ourselves, before and after |
| A wrong setting with `-s` | Refused, exit code 1 | Send settings with `-s` |
| A wrong setting in a profile file | **No warning**. `profile validate` says it is fine | Don't send settings in a file |
| A wrong preset name | Refused, with a list of the right ones | Show that message |
| Lists, such as `tools.0.nozzle_diameter_mm`, with `-s` | Works | |
| Time for a 20 mm box | 5 s with flat layers, 15 s for a leaning one with a tilting bed | Run in the background, with Cancel |
| `--version` | `0.1.0`, in release 0.17.1 | Can't be used to check the version |

### What has to change in Pistachio

| Part | Change |
| --- | --- |
| `ports::IExternalSlicer` | Only one can be registered: the last one wins. Needs a list, with a name for each, so that PrusaSlicer and Manifold are both there |
| `ExternalSliceResult` | Has a problem and a settings file. Add print time, filament and warnings |
| `ProcessRunner` | Done: it is in `src/adapters/process`, with progress from the program's messages, and Cancel |
| 3MF writer | Write a plate with the parts in place. [Opening 3MF files](Pistachio-3MF.md) is built, writing them is not |
| Slice button | Choose the slicer: Kinetica, PrusaSlicer or Manifold. Today external slicers only run from the command line |
| G-code reader | Understand Manifold's file, see [Pistachio-Toolpath](Pistachio-Toolpath.md) |
| Profiles | The settings below |
| A/B test | Flat layers can be compared as today. Curved layers can't, because the test matches layers by height |

## Settings next to each other

Manifold has four kinds of profile, and they match ours well: **printer**, **tool**, **filament** and **process** (our print profile). It has about 250 settings. Pistachio has about 30.

As with PrusaSlicer, the Manifold presets are used by default, and only what Pistachio implements is sent as an override. Each of our profiles stores the name of the Manifold preset it goes with.

### Pistachio has it, so it can be sent

| Pistachio | Manifold | Conversion |
| --- | --- | --- |
| **Printer** | | |
| Bed Size X, Y, Z | `bed.width_x`, `bed.depth_y`, `bed.height_z` | None |
| Toolheads | The number of entries in `tools` | One entry for each |
| **Toolhead** | | |
| Nozzle Size | `tools.N.nozzle_diameter_mm` | None |
| Extrusion Width, % of the nozzle | `slicing.outer_wall_width`, `inner_wall_width`, `solid_infill_width`, `sparse_infill_width`, each with `target_mm`, `min_mm` and `max_mm` | To mm. Move min and max too, or a 0.6 nozzle does not fit in them |
| Perimeter Speed, % | `gcode.outer_wall_speed_mms`, `inner_wall_speed_mms` | Times Max Speed |
| Infill Speed, % | `gcode.solid_infill_speed_mms`, `sparse_infill_speed_mms` | The same |
| Travel Speed, % | `gcode.travel_speed_mms` | The same. In Manifold it belongs to the printer |
| Extrusion Max Speed | `gcode.max_volumetric_flow_mm3s` | None. Toolheads saved before the default was 11 have 250, above Manifold's limit of 100 |
| **Filament** | | |
| Filament Temp | `tools.N.temperature_celsius` | None |
| Bed Temp | `gcode.bed_temperature_celsius` | One for the plate, so use the first toolhead's |
| Filament Colour | `tools.N.filament_color_hex` | Without the last two digits |
| **Print** | | |
| Layer Height | `slicing.layer_height.target_mm` | Also set `min_mm` and `max_mm`, because curved layers vary |
| First Layer Height | `slicing.layer_height.first_layer_mm` | None |
| Wall Count | `slicing.inner_wall_count` | Minus 1, because Manifold does not count the outer wall |
| Top and Bottom Layers | `slicing.shell_thickness_mm` | **No exact match**, see below |
| Infill Density, Angle | `slicing.infill_density_percent`, `infill_angle_deg` | None |
| Infill, `rectilinear` | `slicing.sparse_infill_pattern` = `Monotonic` | By name |

**Top and bottom layers** are a count in Pistachio. Manifold has one thickness in mm, measured straight into the part from every surface, walls included. Layers times layer height is a start, but top and bottom can't differ. **Proposed:** don't send it, and add a shell thickness to Pistachio when Kinetica needs it.

**Our speeds and max flow can be sent** from the [profiles for the CORE One](Pistachio-Profiles.md#profiles-for-the-core-one). Older toolhead profiles still have a max flow of 250, which is above Manifold's limit.

### Manifold needs it, and Pistachio does not have it

| For | Manifold | Where it would go |
| --- | --- | --- |
| **Kind of printer** | `machine.kinematics_mode`: `ThreeAxis`, `FiveAxisTiltingBedAB`, `FiveAxisBC` | Printer |
| Bed shape, and where 0, 0 is | `bed.shape`, `gcode.gcode_origin_at_bed_center` | Printer |
| G-code flavor, start and end G-code | `gcode.gcode_dialect`, `start_gcode_template`, `end_gcode_template` | Printer |
| Accelerations and corner speed | `gcode.*_accel_mms2`, `square_corner_velocity_mms`, `minimum_cruise_ratio` | Printer |
| Limits of the tilting axes: angles, speeds, accelerations, direction | `machine.a_min_deg`, `b_max_deg`, `max_c_speed_deg_s`, `invert_b` and others | Printer, in its motion system |
| A bed on three lead screws | `machine.maxwell_coupling.*`: pivots, rails and travel | Printer |
| **Collision shape of the toolhead** | `tools.N.clearance_profile_xz`: how wide the toolhead is at each height above the nozzle tip | Toolhead. Could come from the [digital twin](Pistachio-Twin.md) |
| How far the toolhead may tilt | `tools.N.has_rotational_axes`, `max_angle_from_bed_normal_deg` | Toolhead |
| Retraction, wipe, Z hop | `gcode.retract_*`, `wipe_length_mm`, `z_hop_mm` | Toolhead |
| Tool change time, and purging | `gcode.tool_change_*`, `purge_*` | Toolhead and printer |
| Filament type, diameter, density, flow | `tools.N.filament_type`, `gcode.filament_diameter_mm` and others | Filament |
| Cooling | `tools.N.fan_speed_percent` and others | Filament |
| Pressure advance, for slow and fast flow | `tools.N.pa_low_flow_s`, `pa_high_flow_s` | Filament, and it depends on the nozzle |
| **Flat or curved layers** | `eikonal.order_field_mode` | Print |
| Steepest curved layer | `slicing.max_nonplanar_slope_deg` | Print |
| Supports | `slicing.enable_support_generation`, `support_style` and others | Print |

Supports are **on** by default in Manifold. Settings that only steer its own calculations, such as `eikonal.voxel_size_mm`, stay in Manifold's presets.

**The three to add first** are the kind of printer, the collision shape, and flat or curved layers. They decide if the result can be printed at all. A wrong collision shape can drive the toolhead into the part. Manifold's presets already have shapes for Stealthburner, DownDraft, Xol and A4T. There is none for Anthead.

### Pistachio has it, and Manifold does not

- HotEnd Max Temp. Pistachio has to check it.
- HotEnd Fan Speed Override for a list of layers.
- A setting for one project only. The plugin combines these before it sends them.
- Wall, infill and line width settings for each tool. In Manifold they count for the whole plate, so a 0.4 and a 0.6 nozzle on one plate share their line widths.

## What is missing in Manifold

Worth asking Andrew, in this order:

1. **Keep the place of an STL file**, or refuse two parts in the same place.
2. **Refuse parts that are off the bed**, or warn.
3. **Refuse unknown settings in a profile file**, as `-s` does.
4. **Write the kind of printer and its axis directions in the G-code**, in a comment that a program can read. Without it, a viewer has to guess how `A` and `B` turn the bed.
5. **Write the line width in the G-code**, as `;WIDTH:`. The height is there, as `;HEIGHT:`.
6. **Say "Manifold" in the G-code.** The first line now says `generated by PrusaSlicer 2.8.0-Manifold2`, with a fixed date. That may be there for programs that only know PrusaSlicer.
7. **The right version** from `--version`.
8. **A result file**, such as JSON, with time, filament and warnings. Messages are for people today.
9. **An Anthead preset**, and a StealthChanger printer.

## Questions for the real printer

- **Who works out the motion of a tilting printer?** In the G-code, X, Y and Z are the place on the part, also when the bed is tilted. The firmware has to turn that into motor positions. Which firmware does this on a tilting Voron has to be asked.
- **Is the collision check enough?** Manifold checks the toolhead against the part. Docks, the tophat, cables and the frame are not in its settings. That needs the digital twin.

## Order of work

1. **From the command line:** `pistachio_cli --manifold out.gcode`, with preset names, a 3MF plate and no overrides.
2. **Read the G-code** with the right kinds of line and widths.
3. **Check the result:** everything inside the build volume, and nothing in the same place twice.
4. **Overrides:** layer height, walls, infill, nozzle, temperatures.
5. **Choose the slicer in the app**, with progress and Cancel.
6. **New profile settings:** the kind of printer, collision shape, flat or curved layers.
7. **5 axes:** the axis limits, and the [5-axis view](Pistachio-Toolpath.md).

Steps 1 to 5 work for a CoreXY printer with one toolhead, which comes first (**from Dave**).

## Open questions

- Is Manifold for real prints from Pistachio, or for comparing, as PrusaSlicer is?
- Does the user install Manifold, or does Pistachio ship it? Its license allows that.
- Which printer do we try 5 axes on?
- Will Andrew keep the command line and setting names stable? Its documents are already behind its code: they give the tilting Trident 45 degrees, and the program 24.
