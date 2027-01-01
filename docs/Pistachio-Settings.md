# Pistachio Settings

Which slicing settings Pistachio supports, next to those of PrusaSlicer, and what we plan to do with the rest.

**From Dave:**

- We need a table of what we support.
- We want to build a better slicer, not a copy of PrusaSlicer.
- Prusa's profiles are used by default. A setting that we implement becomes an override.

What is supported today was read from the code. The plans, and everything marked **Ours**, are **proposed**.

## Where we are

PrusaSlicer 3.0.0-beta1 saves 362 settings for the Prusa CORE One profile of the [A/B test](Pistachio-Profiles.md#the-ab-test-profile). The nozzle size comes on top of that, because PrusaSlicer stores it with the tool.

| Today | Settings | Meaning |
| --- | --- | --- |
| **Yes** | 23 | Pistachio has the setting and uses it |
| **Fixed** | 33 | Kinetica does this in one way, and it can't be changed |
| **Not used** | 1 | Pistachio has the setting, but nothing uses it yet |
| **No** | 305 | Not there |

| Plan (proposed) | Settings | Meaning |
| --- | --- | --- |
| **Done** | 43 | Nothing more is planned |
| **First print** | 70 | Needed before Pistachio can make a print. Most of these are for [planning the whole bed](Pistachio-Slicer.md#kinetica-and-the-slicer-engine) |
| **Better print** | 115 | For good quality, after the first print |
| **Several tools** | 42 | Comes with several toolheads |
| **If asked for** | 50 | Only when somebody needs it |
| **Leave out** | 42 | Pistachio does not need it, because it works in another way |

The first of the "First print" settings, for extrusion amounts, speeds, temperatures and fan, are built, see [Flow, speed and cooling](Pistachio-Slicer.md#flow-speed-and-cooling). They are in the toolpath, and reach a printer when there is G-code output.

Accelerations and the limits of the printer, 30 settings, moved from "Better print" to "First print" after Dave asked to look at the physics of moving a toolhead. We would only need a few of them.

A plan covers what a setting does. It does not mean that Pistachio gets a setting for it: many of them should be worked out by the slicer.

## Do we need them all?

**For exactly the same G-code as PrusaSlicer, yes**, and also the same choices inside its code that no setting controls. That would be a copy of PrusaSlicer, so it is not the goal.

**For A/B testing, no.** The test only has to be the same where Kinetica already does something. What it can't make is [turned off in PrusaSlicer](Pistachio-ABTesting.md#the-same-settings-on-both-sides), and then the results can be compared. Pistachio has only 56 of the 362 settings, used or fixed, and the [walls of 25 models](Pistachio-ABTesting.md#the-walls-of-25-models) are already at least 99.9 % the same.

So PrusaSlicer is how we check that the basics are right. Where we want to be better, a difference is a result to look at, and not a mistake.

## Where Pistachio can be better (Proposed)

- **Fewer settings.** PrusaSlicer 3.0 has 8 speeds for the first layer alone, and 10 accelerations for different kinds of lines. Pistachio should ask for what the user wants, and work out the rest.
- **The toolhead has its own profile.** Nozzle, line width, speeds and retraction belong together, and a filament is assigned to it (**from Dave**). PrusaSlicer spreads these over its print, tool and filament presets.
- **Motion systems and not one X, Y and Z.** Limits and collision checks then also work for several gantries and 5 axes.
- **Layers that follow the shape**, from thinner flat layers to non-planar ones.
- **Less support material**, by tilting the layers or the part.

Before a setting is added, ask: can the slicer work it out? Which profile does it belong to? Does it still make sense with several toolheads or with curved layers?

## What Pistachio supports today

These are the settings that change what Kinetica makes:

| Pistachio | Default | Profile file | PrusaSlicer | Conversion |
| --- | --- | --- | --- | --- |
| Layer Height | 0.2 mm | Print | `layer_height` | None |
| First Layer Height | 0.2 mm | Print | `first_layer_height` | None |
| Wall Count | 2 | Print | `perimeters` | None |
| Top Layers, Bottom Layers | 4, 4 | Print | `top_solid_layers`, `bottom_solid_layers` | None |
| Infill Density | 20 % | Print | `fill_density` | Add the `%` sign |
| Infill Angle | 45 degrees | Print | `fill_angle` | None |
| Infill | `rectilinear`, the only choice | Print | `fill_pattern` | Always sent as `rectilinear` |
| Nozzle Size | 0.2 mm | Toolhead | Part of the preset name | Not sent. Choose the preset with the same nozzle |
| Extrusion Width | 112 % of the nozzle | Toolhead | `extrusion_width` and six more | To mm |
| Filament Diameter | 1.75 mm | Filament | `filament_diameter` | None |
| Flow Multiplier | 1 | Filament | `extrusion_multiplier` | None |
| Extrusion Max Speed | 11 mm³/s | Toolhead | `filament_max_volumetric_speed` | None |
| Max Speed | 100 mm/s | Print | None. Prusa has a speed for each kind of line | |
| Perimeter Speed | 60 % of the max speed | Toolhead | `perimeter_speed`, and those of outer walls, top layers and bridges | To mm/s |
| Infill Speed | 100 % of the max speed | Toolhead | `infill_speed`, and that of solid layers | To mm/s |
| First Layer Speed | 45 mm/s | Print | `first_layer_speed` | None |
| Minimum Layer Time | 8 s | Filament | `slowdown_below_layer_time` | Rounded up to whole seconds |
| Filament Temp, First Layer Temp | 230 °C, and 0 for the same | Filament | `temperature`, `first_layer_temperature` | None |
| Bed Temp | 90 °C for ABS, 60 °C for PLA | Filament | `bed_temperature` and the one for the first layer | None |
| Fan Speed | 100 %, 15 % for ABS | Filament | `max_fan_speed`, `min_fan_speed` | None |
| HotEnd Max Temp | 250 °C | Toolhead | None found | Only a check: a hotter filament is refused |

A matched A/B test sends all of these except the nozzle, see [the override list](Pistachio-Profiles.md#the-override-list). A normal slice with PrusaSlicer uses its own values.

These are in the settings window, but **don't change the print yet**:

| Pistachio | Default | Profile file | PrusaSlicer |
| --- | --- | --- | --- |
| Travel Speed | 100 % of the max speed | Toolhead | `travel_speed` |
| HotEnd Fan Speed | 250, with no unit | Toolhead | None. Fan Speed in the filament replaces it |
| HotEnd Fan Speed Override, and its layers | 80, for layers 0 to 3 | Toolhead | Closest is `disable_fan_first_layers` |

Bed size, and the name and color of a filament, are used by the app but not by Kinetica.

## All PrusaSlicer settings

Every setting is in here once. The number after a heading is how many settings it has.

### Layers and shape (13)

| What | Today | Plan | PrusaSlicer settings | Notes |
| --- | --- | --- | --- | --- |
| Layer height | Yes | Done | `layer_height`, `first_layer_height` |  |
| Close narrow gaps in the outline | Fixed | Done | `slice_closing_radius` | 0.049 mm, the same as Prusa |
| Simplify the outline | Fixed | Done | `resolution` | Points that bend it by less than 0.005 mm are left out |
| How a broken mesh is filled | Fixed | Done | `slicing_mode` | Even and odd loops are outlines and holes, and [phase 5R](Pistachio-Slicer.md#phase-5r--topology-repair) replaces broken layers |
| Layers of different height in one part | No | Better print | `variable_layer_height`, `min_layer_height`, `max_layer_height` | **Ours.** Start from [spatial layer heights](Pistachio-Slicer.md#the-spatial-nozzle), and choose the height from the shape |
| Correct the size: first layer, whole outline | No | Better print | `elefant_foot_compensation`, `xy_size_compensation` |  |
| Correct for shrinking | No | Better print | `filament_shrinkage_compensation_xy`, `filament_shrinkage_compensation_z` | Belongs to the filament |
| Vase mode | No | If asked for | `spiral_vase` |  |

### Walls (30)

| What | Today | Plan | PrusaSlicer settings | Notes |
| --- | --- | --- | --- | --- |
| Number of walls | Yes | Done | `perimeters` |  |
| Kind of walls | Fixed | Better print | `perimeter_generator` | Only walls of one width. Variable width is the biggest gap: Prusa uses it by default |
| Settings of variable width walls | No | Better print | `min_bead_width`, `min_feature_size`, `wall_distribution_count`, `wall_transition_angle`, `wall_transition_filter_deviation`, `wall_transition_length` | **Ours.** Pick good values in the code, and only show one if somebody needs it |
| Thin walls and gaps | No | Better print | `thin_walls`, `gap_fill_enabled` | Not needed as settings with variable width |
| Extra walls | No | Better print | `extra_perimeters`, `extra_perimeters_on_overhangs` |  |
| Find overhanging walls | No | Better print | `overhangs` | Needed before they can be printed slower |
| One wall on the first or top layer | No | If asked for | `only_one_perimeter_first_layer`, `top_one_perimeter_type` |  |
| Order and direction of walls | No | First print | `external_perimeters_first`, `prefer_clockwise_movements` | Part of planning the paths, phase 7 |
| Where a wall starts | No | First print | `seam_position`, `seam_gap_distance`, `staggered_inner_seams` | Today it starts where the outline starts |
| Slanted seams (scarf) | No | Better print | `scarf_seam_entire_loop`, `scarf_seam_length`, `scarf_seam_max_segment_length`, `scarf_seam_on_inner_perimeters`, `scarf_seam_only_on_smooth`, `scarf_seam_placement`, `scarf_seam_start_height` | **Ours.** One on/off setting, with the rest worked out |
| Rough surface (fuzzy skin) | No | If asked for | `fuzzy_skin`, `fuzzy_skin_point_dist`, `fuzzy_skin_thickness` |  |

### Infill, solid layers and bridges (29)

| What | Today | Plan | PrusaSlicer settings | Notes |
| --- | --- | --- | --- | --- |
| Infill density and angle | Yes | Done | `fill_density`, `fill_angle` |  |
| Infill pattern | Fixed | Better print | `fill_pattern` | The setting exists, but straight lines are the only choice. **From Dave:** patterns [made from splines](Pistachio-Slicer.md#infill-made-from-curves) would be a big win |
| Number of top and bottom layers | Yes | Done | `top_solid_layers`, `bottom_solid_layers` |  |
| Pattern of top and bottom layers | Fixed | Better print | `top_fill_pattern`, `bottom_fill_pattern` | Straight lines |
| Thickness of top and bottom in mm | No | Better print | `top_solid_min_thickness`, `bottom_solid_min_thickness` | **Ours.** Could replace the number of layers, so that it stays right when the layer height changes |
| Close slopes with solid | Fixed | Done | `ensure_vertical_shell_thickness` | Always on |
| Extra solid infill | No | If asked for | `solid_infill_below_area`, `solid_infill_every_layers` |  |
| How far infill goes into the walls | Fixed | Done | `infill_overlap` | A quarter of the distance between walls. Prusa has 15 % in this profile, and the A/B test does not change it |
| Infill that follows the walls | Fixed | Better print | `infill_anchor`, `infill_anchor_max` | No limit. Prusa stops after 12 mm here, which may be why our infill is longer |
| Infill before walls | No | First print | `infill_first` | Part of planning the paths |
| Infill in thicker layers | No | If asked for | `infill_every_layers`, `automatic_infill_combination`, `automatic_infill_combination_max_layer_height` | Would halve the infill moves, so it could [help against vibration](Pistachio-Slicer.md#infill-made-from-curves) |
| Bridge direction | Fixed | Done | `bridge_angle` | Always automatic. Prusa does the same when this is 0 |
| Bridge flow | No | Better print | `bridge_flow_ratio`, `internal_bridge_flow_ratio`, `thick_bridges`, `thick_internal_bridges` | Needs extrusion amounts first |
| Ironing | No | If asked for | `ironing`, `ironing_flowrate`, `ironing_spacing`, `ironing_speed`, `ironing_type` |  |

### Line width and flow (17)

| What | Today | Plan | PrusaSlicer settings | Notes |
| --- | --- | --- | --- | --- |
| Line width | Yes | Done | `extrusion_width` | A percentage of the nozzle, in the toolhead profile. The adapter sends mm |
| Line width for each kind of line | Fixed | Better print | `first_layer_extrusion_width`, `perimeter_extrusion_width`, `external_perimeter_extrusion_width`, `infill_extrusion_width`, `solid_infill_extrusion_width`, `top_infill_extrusion_width`, `automatic_extrusion_widths` | One width for all, and the A/B test sends it for each. **Ours.** Keep one width, and add only a separate first layer |
| Extrusion amount | Yes | Done | `filament_diameter`, `extrusion_multiplier` | In the filament profile |
| How amounts are written | No | First print | `use_volumetric_e`, `use_relative_e_distances` | Part of the G-code output |
| Most flow the hot end can melt | Yes | Done | `filament_max_volumetric_speed` | Our setting is in the toolhead. **Ours.** Later the lowest of toolhead and filament should count |
| Limit how fast the flow changes | No | Better print | `max_volumetric_extrusion_rate_slope_positive`, `max_volumetric_extrusion_rate_slope_negative` |  |
| Pressure advance | No | Better print | `pressure_advance`, `pressure_advance_value` |  |

### Speed and acceleration (40)

| What | Today | Plan | PrusaSlicer settings | Notes |
| --- | --- | --- | --- | --- |
| Speed of walls and infill | Yes | Done | `perimeter_speed`, `infill_speed` | A percentage of the max speed, in the toolhead profile. Prusa has mm/s |
| Speed of travel | Not used | First print | `travel_speed` | The setting is there, but there are no travel moves yet |
| Speed of other printed lines | Fixed | Done | `external_perimeter_speed`, `small_perimeter_speed`, `solid_infill_speed`, `top_solid_infill_speed`, `bridge_speed`, `over_bridge_speed` | **Ours.** Top layers and bridges go as fast as walls, solid layers as fast as infill |
| Speed of lines we don't make yet | No | First print | `gap_fill_speed`, `travel_speed_z` |  |
| Speed of the first layer | Yes | Done | `first_layer_speed` | **Ours.** One speed for every line |
| The same for each kind of line | Fixed | Done | `first_layer_infill_speed`, `first_layer_external_perimeter_speed`, `first_layer_perimeter_speed`, `first_layer_solid_infill_speed`, `first_layer_top_solid_infill_speed` | They follow that one speed |
| First layer of gap fill and supports | No | First print | `first_layer_gap_fill_speed`, `first_layer_support_material_speed` | We don't make these lines yet |
| Slower over overhangs | No | Better print | `enable_dynamic_overhang_speeds`, `overhang_speed_0`, `overhang_speed_1`, `overhang_speed_2`, `overhang_speed_3` | Needs overhanging walls to be found |
| Speed above a raft or support | No | Better print | `first_layer_speed_over_raft`, `first_layer_acceleration_over_raft`, `over_support_interface_speed`, `over_support_interface_acceleration` | Comes with supports |
| Speed limits of a filament | No | If asked for | `filament_infill_max_speed`, `filament_infill_max_crossing_speed` |  |
| Acceleration | No | First print | `default_acceleration`, `perimeter_acceleration`, `external_perimeter_acceleration`, `infill_acceleration`, `solid_infill_acceleration`, `top_solid_infill_acceleration`, `bridge_acceleration`, `first_layer_acceleration`, `travel_acceleration`, `travel_short_distance_acceleration` | **Ours.** Ask for a few, such as outer walls, other lines and travel, and work out the rest. See [Acceleration and smooth motion](Pistachio-Slicer.md#acceleration-and-smooth-motion) |

### Travel and retraction (20)

PrusaSlicer 3.0 keeps these in the print profile. Ours belong to the toolhead, because the extruder does (**from Dave**: a toolhead has the extruder and the nozzle).

| What | Today | Plan | PrusaSlicer settings | Notes |
| --- | --- | --- | --- | --- |
| Retraction | No | First print | `retract_length`, `retract_speed`, `deretract_speed`, `retract_before_travel`, `retract_layer_change`, `retract_restart_extra`, `only_retract_when_crossing_perimeters` |  |
| Lift the nozzle | No | First print | `retract_lift`, `retract_lift_above`, `retract_lift_below` |  |
| Lift while moving | No | Better print | `travel_ramping_lift`, `travel_max_lift`, `travel_slope`, `travel_lift_before_obstacle` |  |
| Wipe while retracting | No | Better print | `wipe`, `retract_before_wipe` |  |
| Go around walls | No | Better print | `avoid_crossing_perimeters`, `avoid_crossing_perimeters_max_detour`, `avoid_crossing_curled_overhangs` | **Ours.** Plan travel with the shape of the whole toolhead, which several gantries and 5 axes need anyway |
| Retraction by the printer | No | If asked for | `use_firmware_retraction` |  |

### Temperature and cooling (23)

| What | Today | Plan | PrusaSlicer settings | Notes |
| --- | --- | --- | --- | --- |
| Nozzle and bed temperature | Yes | Done | `temperature`, `bed_temperature` | In the filament profile |
| First layer nozzle temperature | Yes | Done | `first_layer_temperature` | 0 means the same as the other layers |
| First layer bed temperature | Fixed | Done | `first_layer_bed_temperature` | The same as the other layers |
| Fan speed | Yes | Done | `max_fan_speed` | One speed, in the filament profile |
| Fan off at the start | Fixed | Done | `disable_fan_first_layers` | For one layer |
| Fan for short layers and bridges | No | Better print | `cooling`, `fan_always_on`, `min_fan_speed`, `fan_below_layer_time`, `full_fan_speed_layer`, `bridge_fan_speed`, `enable_dynamic_fan_speeds`, `overhang_fan_speed_0`, `overhang_fan_speed_1`, `overhang_fan_speed_2`, `overhang_fan_speed_3` |  |
| Slow down short layers | Yes | Done | `slowdown_below_layer_time` | In the filament profile. Small parts melt without it |
| Slowest speed for that | Fixed | Done | `min_print_speed` | 20 mm/s, the same as Prusa |
| How slowing down is shared out | No | Better print | `cooling_slowdown_logic`, `cooling_perimeter_transition_distance` |  |
| Heated chamber | No | Better print | `chamber_temperature`, `chamber_minimal_temperature` |  |

### Skirt, brim and raft (13)

| What | Today | Plan | PrusaSlicer settings | Notes |
| --- | --- | --- | --- | --- |
| Skirt | No | First print | `skirts`, `skirt_distance`, `skirt_height`, `min_skirt_length`, `draft_shield` | A skirt or a brim is enough |
| Brim | No | First print | `brim_type`, `brim_width`, `brim_separation` |  |
| Raft | No | If asked for | `raft_layers`, `raft_contact_distance`, `raft_expansion`, `raft_first_layer_density`, `raft_first_layer_expansion` |  |

### Supports (33)

| What | Today | Plan | PrusaSlicer settings | Notes |
| --- | --- | --- | --- | --- |
| When to support | No | Better print | `support_material`, `support_material_threshold`, `support_material_buildplate_only`, `support_material_enforce_layers`, `dont_support_bridges` | **Ours.** Fewer supports: tilting the layers (non-planar) or the part (5 axes) can make them unnecessary |
| Shape of supports | No | Better print | `support_material_style`, `support_material_pattern`, `support_material_angle`, `support_material_spacing`, `support_material_with_sheath`, `support_material_closing_radius`, `support_material_synchronize_layers`, `support_material_first_layer_density`, `support_material_first_layer_expansion` |  |
| Where supports touch the part | No | Better print | `support_material_contact_distance`, `support_material_bottom_contact_distance`, `support_material_xy_spacing`, `support_material_interface_layers`, `support_material_bottom_interface_layers`, `support_material_interface_pattern`, `support_material_interface_spacing`, `support_material_interface_contact_loops` |  |
| Width and speed of supports | No | Better print | `support_material_extrusion_width`, `support_material_speed`, `support_material_interface_speed` |  |
| Tree supports | No | If asked for | `support_tree_angle`, `support_tree_angle_slow`, `support_tree_branch_diameter`, `support_tree_branch_diameter_angle`, `support_tree_branch_diameter_double_wall`, `support_tree_branch_distance`, `support_tree_tip_diameter`, `support_tree_top_rate` |  |

### Several tools and colors (69)

| What | Today | Plan | PrusaSlicer settings | Notes |
| --- | --- | --- | --- | --- |
| Which tool prints what | No | Several tools | `perimeter_extruder`, `infill_extruder`, `solid_infill_extruder`, `support_material_extruder`, `support_material_interface_extruder`, `wipe_tower_extruder`, `bed_temperature_extruder` | **Ours.** A part gets a toolhead, and the toolhead has its filament |
| Where a tool is mounted | No | Several tools | `extruder_offset` | In the printer profile |
| Changing tools | No | Several tools | `toolchange_gcode`, `toolchange_ordering`, `ooze_prevention`, `standby_temperature_delta`, `idle_temperature`, `retract_length_toolchange`, `retract_restart_extra_toolchange`, `filament_toolchange_delay`, `filament_change_time` |  |
| Purging | No | Several tools | `wipe_tower`, `wipe_tower_width`, `wipe_tower_brim_width`, `wipe_tower_cone_angle`, `wipe_tower_bridging`, `wipe_tower_acceleration`, `wipe_tower_extra_flow`, `wipe_tower_extra_spacing`, `wipe_tower_no_sparse_layers`, `wipe_tower_max_purge_speed`, `wipe_tower_deretraction_spread_ratio`, `wipe_into_infill`, `wipe_into_objects`, `wiping_volumes_matrix`, `wiping_volumes_use_custom_matrix`, `multimaterial_purging`, `filament_purge_multiplier`, `filament_minimal_purge_on_wipe_tower` | Toolheads with a nozzle each need far less of it |
| Joining two materials | No | Several tools | `interface_shells`, `interlocking_beam`, `interlocking_beam_layer_count`, `interlocking_beam_width`, `interlocking_boundary_avoidance`, `interlocking_depth`, `interlocking_orientation` |  |
| Painted colors | No | If asked for | `mmu_segmented_region_interlocking_depth`, `mmu_segmented_region_max_width` |  |
| Several filaments through one nozzle | No | Leave out | `single_extruder_multi_material`, `single_extruder_multi_material_priming`, `cooling_tube_length`, `cooling_tube_retraction`, `parking_pos_retraction`, `extra_loading_move`, `high_current_on_filament_swap`, `enable_pressure_advance_during_ramming`, `filament_cooling_final_speed`, `filament_cooling_initial_speed`, `filament_cooling_moves`, `filament_flush_speed`, `filament_flush_volume`, `filament_loading_speed`, `filament_loading_speed_start`, `filament_unloading_speed`, `filament_unloading_speed_start`, `filament_multitool_ramming`, `filament_multitool_ramming_flow`, `filament_multitool_ramming_volume`, `filament_ramming_initial_delay`, `filament_ramming_parameters`, `filament_ramming_temperature_delta`, `filament_stamping_distance`, `filament_stamping_loading_speed` | For filament changers. Our plan is a toolhead for each filament |

### Printer and G-code (52)

| What | Today | Plan | PrusaSlicer settings | Notes |
| --- | --- | --- | --- | --- |
| Bed size and height | Yes | Done | `bed_shape`, `max_print_height` | In the printer profile. The adapter does not send it, so [it has to be the same by hand](Pistachio-Profiles.md#the-ab-test-profile). Rectangles only |
| Bed picture | No | Leave out | `bed_custom_model`, `bed_custom_texture` | The app draws its own plate |
| Kind of G-code | No | First print | `gcode_flavor` | One flavor to start with |
| Start, end and layer G-code | No | First print | `start_gcode`, `end_gcode`, `before_layer_gcode`, `layer_gcode`, `start_filament_gcode`, `end_filament_gcode`, `autoemit_temperature_commands` |  |
| Other custom G-code | No | If asked for | `between_objects_gcode`, `color_change_gcode`, `pause_print_gcode`, `template_custom_gcode`, `gcode_substitutions`, `post_process` |  |
| Offset in Z | No | First print | `z_offset` |  |
| Speed and acceleration limits | No | First print | `machine_limits_usage`, `machine_max_acceleration_e`, `machine_max_acceleration_extruding`, `machine_max_acceleration_retracting`, `machine_max_acceleration_travel`, `machine_max_acceleration_x`, `machine_max_acceleration_y`, `machine_max_acceleration_z`, `machine_max_feedrate_e`, `machine_max_feedrate_x`, `machine_max_feedrate_y`, `machine_max_feedrate_z`, `machine_max_jerk_e`, `machine_max_jerk_x`, `machine_max_jerk_y`, `machine_max_jerk_z`, `machine_max_junction_deviation`, `machine_min_extruding_rate`, `machine_min_travel_rate`, `silent_mode` | **Ours.** Limits for each [motion system](Pistachio-Profiles.md#printer-types), so that rotary axes and a second gantry fit in. For the first print, only the largest speed and acceleration |
| Print parts one after the other | No | If asked for | `complete_objects`, `extruder_clearance_height`, `extruder_clearance_radius` | **Ours.** Check for collisions with the real shape of the toolhead |
| Smaller or smoother G-code | No | Better print | `arc_fitting`, `gcode_resolution`, `binary_gcode` | **From Dave:** better G-code for curves is [wanted soon](Pistachio-Slicer.md#better-curves-needed-soon) |
| Extra information in the file | No | If asked for | `gcode_comments`, `gcode_label_objects`, `remaining_times`, `thumbnails`, `thumbnails_format`, `output_filename_format`, `stuck_filament_detection` |  |

### Names, notes and cost (23)

| What | Today | Plan | PrusaSlicer settings | Notes |
| --- | --- | --- | --- | --- |
| Name and color of the filament | Yes | Done | `filament_type`, `filament_colour` | The name of the filament profile. The color is only shown in the settings window and the profile panel |
| Color of the extruder | No | Leave out | `extruder_colour` | The filament has the color |
| Weight and cost | No | Better print | `filament_density`, `filament_cost`, `filament_spool_weight`, `used_filament_compensation` | Needs extrusion amounts first |
| Kind of filament | No | Better print | `filament_abrasive`, `filament_soluble` | To warn about a wrong nozzle, or to use it for supports |
| Names, notes and links between presets | No | Leave out | `filament_vendor`, `filament_notes`, `notes`, `printer_notes`, `printer_model`, `printer_technology`, `printer_variant`, `printer_vendor`, `default_material`, `default_print`, `default_tool_print`, `custom_parameters_filament`, `custom_parameters_print`, `custom_parameters_printer` | Only useful inside PrusaSlicer |

## Keeping this up to date

- When Kinetica starts to use a setting, change its row, the table of what we support and the counts in the same pull request. Add the override to `matchedSettings()` in `PrusaSettings.cpp` too.
- The list of settings comes from the G-code that PrusaSlicer 3.0.0-beta1 wrote with the CORE One presets, version 1.0.22. PrusaSlicer 3.0 is not finished, so check the list again when we move to a newer version.
- Presets for other printers may have settings that this one does not show.

## Open questions

- Are the plans right? The biggest choices are what is needed for the first print, and what is left out.
- Which of the ideas under [Where Pistachio can be better](#where-pistachio-can-be-better-proposed) matters most to you?
