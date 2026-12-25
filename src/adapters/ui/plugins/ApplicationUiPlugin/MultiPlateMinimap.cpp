#include "adapters/ui/plugins/ApplicationUiPlugin/MultiPlateMinimap.h"

#include <glm/glm.hpp>

#include <algorithm>
#include <cfloat>
#include <cmath>

float renderMultiPlateMinimap(MultiPlateSceneLayout& layout, const CameraState& cam, float aspect,
    ImVec2 viewportTopLeft, ImVec2 avail)
{
    auto plates = layout.plateMapEntries();
    if (plates.empty()) return 0.0f;

    glm::vec2 sceneMin = layout.sceneMinXZ();
    glm::vec2 sceneMax = layout.sceneMaxXZ();
    glm::vec2 sceneSize = sceneMax - sceneMin;
    if (sceneSize.x <= 0.0f || sceneSize.y <= 0.0f) return 0.0f;

    // ---- Re-derive the camera's ground-plane footprint --------------
    // Same camPos/right/up formulas as ViewportController::pan() and
    // MultiPlateSceneLayout::computeOverviewCamera() -- not exposed by
    // either, so reconstructed here from the one shared CameraState.
    // Intersecting the 4 frustum-corner rays with the y=0 ground plane
    // gives the actual (possibly trapezoidal, since pitch != 90deg)
    // footprint the user is currently seeing, rather than assuming a
    // simple centered rectangle.
    glm::vec3 camPos(
        cam.target.x + cam.distance * std::cos(cam.pitch) * std::cos(cam.yaw),
        cam.target.y + cam.distance * std::sin(cam.pitch),
        cam.target.z + cam.distance * std::cos(cam.pitch) * std::sin(cam.yaw));

    glm::vec3 forward = glm::normalize(cam.target - camPos);
    glm::vec3 right(std::sin(cam.yaw), 0.0f, -std::cos(cam.yaw));
    glm::vec3 up = -glm::normalize(glm::cross(right, forward));

    float halfFovY = std::tan(cam.fovYRadians * 0.5f);
    float halfFovX = halfFovY * aspect;

    const float cornerSX[4] = { -1.0f,  1.0f, 1.0f, -1.0f };
    const float cornerSY[4] = { -1.0f, -1.0f, 1.0f,  1.0f };

    glm::vec2 groundCorners[4];
    glm::vec2 visMin(FLT_MAX), visMax(-FLT_MAX);
    bool haveFootprint = true;

    for (int i = 0; i < 4 && haveFootprint; ++i)
    {
        glm::vec3 dir = glm::normalize(forward + right * (halfFovX * cornerSX[i]) + up * (halfFovY * cornerSY[i]));
        // Camera looking parallel to (or away from) the ground plane --
        // can happen mid-transition between views. Skip the highlight
        // for this frame rather than draw a nonsensical footprint;
        // the plate list itself still renders below.
        if (dir.y >= -1e-4f) { haveFootprint = false; break; }

        float t = -camPos.y / dir.y;
        glm::vec3 p = camPos + dir * t;
        groundCorners[i] = glm::vec2(p.x, p.z);
        visMin = glm::min(visMin, groundCorners[i]);
        visMax = glm::max(visMax, groundCorners[i]);
    }

    // ---- Layout the overlay panel ------------------------------------
    const ImVec2 mapSize(85.0f, 65.0f);   // half the previous 170x130
    const float pad = 14.0f;
    const float innerPad = 5.0f;
    ImVec2 mapPos(viewportTopLeft.x + pad, viewportTopLeft.y + avail.y - mapSize.y - pad);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(mapPos, ImVec2(mapPos.x + mapSize.x, mapPos.y + mapSize.y), IM_COL32(15, 15, 18, 195), 4.0f);
    dl->AddRect(mapPos, ImVec2(mapPos.x + mapSize.x, mapPos.y + mapSize.y), IM_COL32(90, 90, 100, 220), 4.0f);

    ImVec2 innerTL(mapPos.x + innerPad, mapPos.y + innerPad);
    ImVec2 innerBR(mapPos.x + mapSize.x - innerPad, mapPos.y + mapSize.y - innerPad);
    ImVec2 innerSize(innerBR.x - innerTL.x, innerBR.y - innerTL.y);

    // Uniform scale (not independent X/Y) so square plate cells stay
    // square on the minimap instead of stretching to fill a
    // differently-proportioned panel; centered within innerSize on
    // whichever axis has slack.
    //
    // The whole map is rendered rotated 90 degrees counterclockwise
    // (see worldToMap() below), so the axis that fills the panel's
    // WIDTH is world Z (sceneSize.y) and the one filling its HEIGHT
    // is world X (sceneSize.x) -- swapped from the unrotated case.
    float scale = (std::min)(innerSize.x / sceneSize.y, innerSize.y / sceneSize.x);
    ImVec2 usedSize(sceneSize.y * scale, sceneSize.x * scale);
    ImVec2 origin(innerTL.x + (innerSize.x - usedSize.x) * 0.5f, innerTL.y + (innerSize.y - usedSize.y) * 0.5f);

    // world (x,z) -> minimap screen point, rotated 90 degrees
    // counterclockwise from the "plain top-down" mapping. u0/v0 are
    // that plain mapping (u0: world X left->right, v0: world Z
    // bottom->top, top-down image convention); (u0,v0) -> (v0,u0) is
    // that 90 deg CCW rotation with the row axis additionally flipped
    // -- row 0 (largest world X / nearest the camera) lands at the
    // BOTTOM of the panel, matching which physical row is actually
    // in view (verified against the camera-footprint highlight; a
    // plain (v0, 1-u0) rotation put row 0 at the top instead, which
    // is where the highlighted plates showed up on the wrong edge).
    auto worldToMap = [&](const glm::vec2& worldXZ) -> ImVec2 {
        float u0 = (worldXZ.x - sceneMin.x) / sceneSize.x;
        float v0 = 1.0f - (worldXZ.y - sceneMin.y) / sceneSize.y;
        float u = v0;
        float v = u0;
        return ImVec2(origin.x + u * usedSize.x, origin.y + v * usedSize.y);
        };

    // Highlight fill for the camera's current ground footprint. Plain
    // axis-aligned rectangle (visMin/visMax, the AABB of the frustum's
    // ground-plane corners) rather than the true perspective-skewed
    // quad -- easier to read at a glance and good enough at this
    // scale, since worldToMap() is axis-aligned itself (a linear
    // swap+flip, no rotation/shear), so a world-space AABB always
    // lands as a screen-space AABB with no distortion. Drawn BEHIND
    // the plate squares so plate borders/fills stay legible on top.
    if (haveFootprint)
    {
        ImVec2 c0 = worldToMap(glm::vec2(visMin.x, visMin.y));
        ImVec2 c1 = worldToMap(glm::vec2(visMax.x, visMax.y));
        ImVec2 rMin((std::min)(c0.x, c1.x), (std::min)(c0.y, c1.y));
        ImVec2 rMax((std::max)(c0.x, c1.x), (std::max)(c0.y, c1.y));
        // The frustum can extend past the plate grid (e.g. zoomed out,
        // or panned toward empty space beyond the outermost plates) --
        // clamp to the panel's inner bounds so the highlight never
        // draws bigger than the minimap itself.
        rMin.x = (std::max)(rMin.x, innerTL.x); rMin.y = (std::max)(rMin.y, innerTL.y);
        rMax.x = (std::min)(rMax.x, innerBR.x); rMax.y = (std::min)(rMax.y, innerBR.y);
        if (rMax.x > rMin.x && rMax.y > rMin.y)
        {
            dl->AddRectFilled(rMin, rMax, IM_COL32(90, 150, 240, 70));
            dl->AddRect(rMin, rMax, IM_COL32(120, 180, 255, 230), 0.0f, 0, 1.5f);
        }
    }

    // Shrink each plate's drawn footprint below its true grid-cell
    // pitch (layout.itemSize(), which already includes plate spacing)
    // so cells render as smaller, clearly separated squares instead
    // of a solid tiled block.
    float halfItem = layout.itemSize() * 0.5f * 0.65f;
    for (auto& p : plates)
    {
        float testHalfItem = layout.itemSize() * 0.5f;
        bool visible = haveFootprint
            && (p.worldCenter.x + testHalfItem) >= visMin.x && (p.worldCenter.x - testHalfItem) <= visMax.x
            && (p.worldCenter.y + testHalfItem) >= visMin.y && (p.worldCenter.y - testHalfItem) <= visMax.y;

        glm::vec2 cellMinW(p.worldCenter.x - halfItem, p.worldCenter.y - halfItem);
        glm::vec2 cellMaxW(p.worldCenter.x + halfItem, p.worldCenter.y + halfItem);
        ImVec2 a = worldToMap(cellMinW);
        ImVec2 b = worldToMap(cellMaxW);
        ImVec2 cellMin((std::min)(a.x, b.x), (std::min)(a.y, b.y));
        ImVec2 cellMax((std::max)(a.x, b.x), (std::max)(a.y, b.y));

        ImU32 fill = visible ? IM_COL32(120, 180, 255, 230) : IM_COL32(150, 150, 160, 150);
        ImU32 border = visible ? IM_COL32(230, 240, 255, 255) : IM_COL32(90, 90, 100, 200);
        dl->AddRectFilled(cellMin, cellMax, fill, 2.0f);
        dl->AddRect(cellMin, cellMax, border, 2.0f, 0, visible ? 1.8f : 1.0f);
    }

    return mapSize.y + pad;
}
