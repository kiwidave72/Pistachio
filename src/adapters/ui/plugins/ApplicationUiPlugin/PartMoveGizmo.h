#pragma once

#include "adapters/ui/plugins/ApplicationUiPlugin/BuildPlateViews.h"
#include "adapters/ui/plugins/ApplicationUiPlugin/WorkspaceActions.h"

#include <imgui.h>

// Handles on the selected parts to drag them over the build plate: an arrow
// along X, one along Y, and a square for both at once. Drawn by ImGuizmo.
class PartMoveGizmo
{
public:
    // Call after drawing the scene, in the same window. Returns whether the
    // mouse is on a handle, and so not meant for what is behind it.
    // inputEnabled is false while something modal is on top.
    bool render(BuildPlateViews& views, WorkspaceActions& actions, ImVec2 viewportTopLeft, ImVec2 viewportSize,
        bool inputEnabled);

private:
    void cancel(BuildPlateViews& views);

    // The parts only move in the 3D views during a drag. The workspace changes
    // when the button is released, so that a drag is one undo step.
    bool m_dragging = false;
    glm::vec2 m_offset{ 0.0f };   // mm, since the start of the drag
    glm::vec3 m_start{ 0.0f };    // middle of the selected parts, without the offset
};
