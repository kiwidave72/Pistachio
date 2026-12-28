#pragma once

#include "adapters/ui/plugins/ApplicationUiPlugin/MultiPlateSceneLayout.h"

#include <imgui.h>

// The minimap's size and its distance to the edges of the viewport, for overlays
// that go next to it.
inline constexpr float k_minimapWidth = 85.0f;
inline constexpr float k_minimapHeight = 65.0f;
inline constexpr float k_minimapMargin = 14.0f;

// Multi-plate overview minimap -- bottom-left overlay showing every
// build plate's grid position (from MultiPlateSceneLayout::
// plateMapEntries(), the same worldCenter data the real layout uses)
// plus a highlighted footprint of whatever the main viewport's camera
// is actually looking at right now, so panning/zooming the multi-plate
// view doesn't leave the user wondering where the rest of the plates
// went.
//
// Shown in both views, because they share one camera: in editable_scene it
// shows the current plate's grid cell among the others.
//
// Draw-list only, no ImGui widgets/IDs: unlike an InvisibleButton, this can
// never register as IsAnyItemHovered() and interfere with the viewport's
// own pan/zoom input handling.
//
// Returns how much height it takes up at the bottom of the viewport, so other
// overlays can stay above it. 0 when there is nothing to show.
float renderMultiPlateMinimap(MultiPlateSceneLayout& layout, const CameraState& cam, float aspect,
    ImVec2 viewportTopLeft, ImVec2 avail);
