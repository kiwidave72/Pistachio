#pragma once

#include "adapters/rendering/ViewportController.h"

#include <imgui.h>

// The orientation cube in the top right corner of the viewport. Click a face
// to look at it, or drag the cube to orbit.
class CameraGizmoOverlay
{
public:
    void render(ViewportController& controller, ImVec2 viewportTopLeft, ImVec2 avail, bool orbitAllowed);

private:
    // Accumulated |dx|+|dy| since the gizmo's own InvisibleButton was last
    // pressed. Distinguishes "clicked the gizmo" (snap to face) from "dragged
    // the gizmo" (orbit), since both start as the same mouse-down on the same
    // widget.
    float m_dragDistance = 0.0f;
};
