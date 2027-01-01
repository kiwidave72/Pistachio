#include "adapters/ui/plugins/ApplicationUiPlugin/PartMoveGizmo.h"

#include "adapters/rendering/RenderCameraContext.h"
#include "domain/AxisConvention.h"

#include <ImGuizmo.h>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

namespace {

    constexpr float k_gizmoSize = 0.13f;     // length of the arrows, as part of the view
    constexpr float k_smallestMove = 0.001f; // mm, less than this is a click

    // The colors of the axis arrows on the plate. The handle under the mouse is
    // yellow, because ImGuizmo's orange does not show on a selected part.
    void setStyle()
    {
        ImGuizmo::Style& style = ImGuizmo::GetStyle();
        style.TranslationLineThickness = 4.0f;
        style.TranslationLineArrowSize = 8.0f;
        style.Colors[ImGuizmo::DIRECTION_X] = ImVec4(0.90f, 0.12f, 0.12f, 1.0f);
        style.Colors[ImGuizmo::DIRECTION_Y] = ImVec4(0.12f, 0.75f, 0.15f, 1.0f);
        style.Colors[ImGuizmo::PLANE_Z] = ImVec4(0.20f, 0.40f, 1.00f, 0.60f);
        style.Colors[ImGuizmo::SELECTION] = ImVec4(1.00f, 0.95f, 0.20f, 0.90f);
    }

    // From plate coordinates (Z up, 0, 0 in the front left corner) to the camera.
    glm::mat4 plateToCamera(const glm::mat4& view, glm::vec2 plateOrigin)
    {
        // The 3D views are drawn upside down and shown that way too, which makes
        // them upright again (see BuildPlateViewport::mouseRay). ImGuizmo draws
        // on the screen directly, so it needs a camera that is upright.
        const glm::mat4 upright = glm::scale(glm::mat4(1.0f), glm::vec3(1.0f, -1.0f, 1.0f));
        const glm::mat4 plateToWorld =
            glm::translate(glm::mat4(1.0f), glm::vec3(plateOrigin.x, 0.0f, plateOrigin.y)) * domain::v1::axisFixMatrix();
        return upright * view * plateToWorld;
    }

}

bool PartMoveGizmo::render(BuildPlateViews& views, WorkspaceActions& actions, ImVec2 viewportTopLeft,
    ImVec2 viewportSize, bool inputEnabled)
{
    const auto selected = views.selectedParts();
    if (!selected || !inputEnabled || viewportSize.x < 1.0f || viewportSize.y < 1.0f)
    {
        cancel(views);
        return false;
    }

    const float aspect = viewportSize.x / viewportSize.y;
    const auto camera = domain::v1::buildCameraContext(views.controller().camera(), aspect);
    const glm::mat4 view = plateToCamera(camera.view, selected->plateOrigin);

    const glm::vec3 start = selected->bounds.center();
    if (start != m_start) cancel(views);   // moved by something else, such as typing its location
    m_start = start;
    glm::mat4 handle = glm::translate(glm::mat4(1.0f), start + glm::vec3(m_offset, 0.0f));

    setStyle();
    ImGuizmo::BeginFrame();
    ImGuizmo::SetDrawlist();   // this window
    ImGuizmo::SetRect(viewportTopLeft.x, viewportTopLeft.y, viewportSize.x, viewportSize.y);
    ImGuizmo::SetGizmoSizeClipSpace(k_gizmoSize);
    ImGuizmo::AllowAxisFlip(false);   // the arrows always point along +X and +Y

    const bool moved = ImGuizmo::Manipulate(glm::value_ptr(view), glm::value_ptr(camera.proj),
        ImGuizmo::TRANSLATE_X | ImGuizmo::TRANSLATE_Y, ImGuizmo::WORLD, glm::value_ptr(handle));
    if (moved)
        m_offset = glm::vec2(glm::vec3(handle[3]) - start);

    const bool wasDragging = m_dragging;
    m_dragging = ImGuizmo::IsUsing();
    if (m_dragging)
    {
        views.setDragOffset(m_offset);
    }
    else if (wasDragging)
    {
        const glm::vec2 offset = m_offset;
        m_offset = glm::vec2(0.0f);
        if (glm::length(offset) >= k_smallestMove)
            actions.moveParts(views.finishDrag());   // refreshes the views
        else
            views.cancelDrag();
    }
    return ImGuizmo::IsOver();
}

void PartMoveGizmo::cancel(BuildPlateViews& views)
{
    if (!m_dragging) return;

    ImGuizmo::Enable(false);   // makes ImGuizmo let go
    ImGuizmo::Enable(true);
    m_dragging = false;
    m_offset = glm::vec2(0.0f);
    views.cancelDrag();
}
