#include "adapters/ui/plugins/ApplicationUiPlugin/CameraGizmoOverlay.h"

#include <glm/glm.hpp>
#include <glm/gtc/constants.hpp>

#include <cfloat>
#include <cmath>
#include <cstdint>

void CameraGizmoOverlay::render(ViewportController& controller, ImVec2 viewportTopLeft, ImVec2 avail, bool orbitAllowed)
{
    const uint32_t gizmoSize = 100;   // hit-test/projection area only now -- see below
    const float pad = 14.0f;
    ImVec2 gizmoScreenPos(
        viewportTopLeft.x + avail.x - gizmoSize - pad,
        viewportTopLeft.y + pad);
    ImVec2 gizmoCentre(gizmoScreenPos.x + gizmoSize * 0.5f, gizmoScreenPos.y + gizmoSize * 0.5f);

    // Still rendered (updates the gizmo's internal view/proj matrices,
    // used below by project2D()/hitTestFace()) but the old heavily
    // chamfered/shaded GL cube texture is no longer displayed --
    // replaced by a plain, hand-drawn cube below (flat pale faces,
    // axis-colored edges) projected with this same view/proj, to
    // match the reference gizmo's minimal style. It IS still a real
    // cube, just drawn via project2D() + ImDrawList instead of GL --
    // the reference frame that looked like a flat card was simply a
    // near-top-down view of one, which foreshortens a cube's other
    // faces down to thin edge-stubs.
    controller.renderGizmoAndGetTexture(gizmoSize);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    auto* gizmo = controller.gizmo();
    glm::vec3 camFwd = gizmo->cameraForward();

    // Face order fixed here (TOP,FRONT,RIGHT,BACK,LEFT,BTM = indices
    // 0..5) -- the edge table below refers to faces by these indices,
    // so this order can't change without updating that table too.
    struct LabelDef { glm::vec3 normal; const char* text; };
    LabelDef labels[] = {
        { { 0, 1, 0}, "TOP"  }, { { 0, 0, 1}, "FRONT"}, { { 1, 0, 0}, "RIGHT"},
        { { 0, 0,-1}, "BACK" }, { {-1, 0, 0}, "LEFT" }, { { 0,-1, 0}, "BTM"  },
    };
    bool faceVisible[6];
    for (int i = 0; i < 6; ++i) faceVisible[i] = glm::dot(labels[i].normal, camFwd) < -0.05f;

    // 8 corners of a plain (non-chamfered) unit cube in the gizmo's
    // own local space -- h picked to roughly match where the old
    // label projection (lb.normal * 0.72f) used to sit on the old
    // chamfered cube's surface.
    const float h = 0.75f;
    glm::vec3 corners3D[8] = {
        { -h,-h,-h }, {  h,-h,-h }, {  h, h,-h }, { -h, h,-h },
        { -h,-h, h }, {  h,-h, h }, {  h, h, h }, { -h, h, h },
    };
    ImVec2 c2[8];
    for (int i = 0; i < 8; ++i)
    {
        glm::vec2 p = gizmo->project2D(corners3D[i], gizmoSize, gizmoSize);
        c2[i] = ImVec2(gizmoScreenPos.x + p.x, gizmoScreenPos.y + p.y);
    }

    // Each face's 4 corner indices, in perimeter order (winding
    // doesn't matter for a filled convex quad -- only that it's a
    // valid loop around the square, not a diagonal criss-cross).
    static const int faceCornerIdx[6][4] = {
        { 3, 2, 6, 7 },   // TOP    (+Y)
        { 4, 5, 6, 7 },   // FRONT  (+Z)
        { 1, 2, 6, 5 },   // RIGHT  (+X)
        { 0, 1, 2, 3 },   // BACK   (-Z)
        { 0, 4, 7, 3 },   // LEFT   (-X)
        { 0, 1, 5, 4 },   // BTM    (-Y)
    };
    const ImU32 faceFill = IM_COL32(214, 214, 218, 235);
    const ImU32 faceBorder = IM_COL32(120, 120, 125, 200);
    const ImU32 labelColor = IM_COL32(40, 40, 45, 255);

    // Smaller than the default UI font -- at gizmoSize=100 a
    // full-size "FRONT"/"RIGHT" label barely fit the face quad (see
    // the earlier "BACK" screenshot). CalcTextSizeA() (not the plain
    // ImGui::CalcTextSize() the old code used) so centering matches
    // this smaller size instead of the default font's.
    ImFont* font = ImGui::GetFont();
    const float labelFontSize = ImGui::GetFontSize() * 0.6f;

    for (int i = 0; i < 6; ++i)
    {
        if (!faceVisible[i]) continue;
        ImVec2 quad[4];
        ImVec2 centre(0, 0);
        for (int k = 0; k < 4; ++k) { quad[k] = c2[faceCornerIdx[i][k]]; centre.x += quad[k].x * 0.25f; centre.y += quad[k].y * 0.25f; }
        dl->AddConvexPolyFilled(quad, 4, faceFill);
        dl->AddPolyline(quad, 4, faceBorder, true, 1.0f);

        ImVec2 ts = font->CalcTextSizeA(labelFontSize, FLT_MAX, 0.0f, labels[i].text);
        dl->AddText(font, labelFontSize, ImVec2(centre.x - ts.x * 0.5f, centre.y - ts.y * 0.5f), labelColor, labels[i].text);
    }

    // Edges, colored by which world axis they run parallel to (a
    // common orientation-cube convention: X=orange/red-ish,
    // Y=green(up), Z=blue). Each edge sits between exactly 2 faces
    // (indices into `labels`/`faceVisible` above); only drawn if at
    // least one of those 2 is currently visible, so hidden-side
    // edges don't clutter through the solid faces.
    struct CubeEdge { int a, b, face1, face2; };
    const ImU32 xCol = IM_COL32(220, 150, 60, 255);
    const ImU32 yCol = IM_COL32(95, 200, 95, 255);
    const ImU32 zCol = IM_COL32(90, 150, 230, 255);
    static const CubeEdge edgeTemplate[12] = {
        // X-parallel (BTM/TOP <-> BACK/FRONT)
        { 0,1, 5,3 }, { 3,2, 0,3 }, { 4,5, 5,1 }, { 7,6, 0,1 },
        // Y-parallel (LEFT/RIGHT <-> BACK/FRONT)
        { 0,3, 4,3 }, { 1,2, 2,3 }, { 4,7, 4,1 }, { 5,6, 2,1 },
        // Z-parallel (LEFT/RIGHT <-> BTM/TOP)
        { 0,4, 4,5 }, { 1,5, 2,5 }, { 2,6, 2,0 }, { 3,7, 4,0 },
    };
    for (int e = 0; e < 12; ++e)
    {
        const CubeEdge& ed = edgeTemplate[e];
        if (!faceVisible[ed.face1] && !faceVisible[ed.face2]) continue;
        ImU32 col = (e < 4) ? xCol : (e < 8) ? yCol : zCol;
        dl->AddLine(c2[ed.a], c2[ed.b], col, 1.6f);
    }

    // ---- Input: click-to-snap vs drag-to-orbit ---------------------
    ImVec2 mousePos = ImGui::GetMousePos();
    ImGui::SetCursorScreenPos(gizmoScreenPos);
    ImGui::InvisibleButton("##camgizmo", ImVec2((float)gizmoSize, (float)gizmoSize));

    // Both start as the same mouse-down on this one button, so they're
    // told apart by how far the mouse actually moved before release --
    // a real orbit-drag, not just IsAnyItemHovered() on the main
    // viewport's own orbit logic seeing this button as "some other
    // widget" and refusing to arm (which is what silently made
    // dragging over the gizmo do nothing before: click-to-snap still
    // fired since that only ever needed IsItemClicked() here, but
    // nothing else was listening for a drag that started ON the
    // gizmo itself).
    if (ImGui::IsItemActivated())
        m_dragDistance = 0.0f;

    if (ImGui::IsItemActive() && orbitAllowed)
    {
        ImVec2 delta = ImGui::GetIO().MouseDelta;
        if (delta.x != 0.0f || delta.y != 0.0f)
        {
            m_dragDistance += std::fabs(delta.x) + std::fabs(delta.y);
            controller.orbit(delta.x * 0.005f, -delta.y * 0.005f);
        }
    }

    if (ImGui::IsItemDeactivated() && m_dragDistance < 4.0f)
    {
        controller.handleGizmoClick(mousePos.x - gizmoScreenPos.x, mousePos.y - gizmoScreenPos.y, gizmoSize);
    }

    float arrowR = gizmoSize * 0.52f;
    struct Arrow { float angle, dYawRad, dPitchDeg; };
    Arrow arrows[] = {
        { 0.0f, 0.25f, 0.0f }, { glm::pi<float>(), -0.25f, 0.0f },
        { glm::half_pi<float>(), 0.0f, 15.0f }, { -glm::half_pi<float>(), 0.0f, -15.0f },
    };
    for (auto& arr : arrows)
    {
        float ax = gizmoCentre.x + std::cos(arr.angle) * arrowR;
        float ay = gizmoCentre.y - std::sin(arr.angle) * arrowR;
        float as = gizmoSize * 0.045f, tipAngle = arr.angle + glm::pi<float>();
        ImVec2 tip(ax + std::cos(tipAngle) * as, ay - std::sin(tipAngle) * as);
        ImVec2 lft(ax + std::cos(tipAngle + glm::half_pi<float>()) * as * 0.5f, ay - std::sin(tipAngle + glm::half_pi<float>()) * as * 0.5f);
        ImVec2 rgt(ax + std::cos(tipAngle - glm::half_pi<float>()) * as * 0.5f, ay - std::sin(tipAngle - glm::half_pi<float>()) * as * 0.5f);
        bool hov = glm::length(glm::vec2(mousePos.x - ax, mousePos.y - ay)) < as * 1.5f;
        dl->AddTriangleFilled(tip, lft, rgt, hov ? IM_COL32(230, 230, 230, 255) : IM_COL32(160, 160, 165, 200));
        if (hov && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && orbitAllowed)
            controller.orbit(arr.dYawRad, glm::radians(arr.dPitchDeg));
    }
}
