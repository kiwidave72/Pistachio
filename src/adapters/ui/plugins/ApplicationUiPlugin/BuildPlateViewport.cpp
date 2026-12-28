#include "adapters/ui/plugins/ApplicationUiPlugin/BuildPlateViewport.h"

#include "adapters/rendering/RenderCameraContext.h"
#include "adapters/ui/IconsFontAwesome5.h"
#include "adapters/ui/plugins/ApplicationUiPlugin/MultiPlateMinimap.h"

#include <imgui.h>
#include <imgui_internal.h>   // ImGuiDockNodeFlags_NoTabBar

#include <algorithm>
#include <cstdint>

void BuildPlateViewport::render(bool inputEnabled)
{
    // Always fills the area below the ribbon, with no tab bar, title or close
    // button. Nothing can be docked over it, because without tabs there would be
    // no way back.
    ImGuiWindowClass windowClass;
    windowClass.DockNodeFlagsOverrideSet = ImGuiDockNodeFlags_NoTabBar | ImGuiDockNodeFlags_NoDockingOverMe;
    ImGui::SetNextWindowClass(&windowClass);
    ImGui::SetNextWindowDockID(m_host.mainDockspaceId(), ImGuiCond_Always);

    // The name is only for imgui.ini.
    if (ImGui::Begin("Build Plate"))
        renderView(inputEnabled);
    ImGui::End();
}

void BuildPlateViewport::renderView(bool inputEnabled)
{
    m_views.update();
    ViewportController& controller = m_views.controller();

    ImVec2 viewportTopLeft = ImGui::GetCursorScreenPos();
    ImVec2 avail = ImGui::GetContentRegionAvail();

    // False over the panels and over any window in front of this one. Not
    // blocked by an active item, because a part dragged from the panel is one.
    const bool viewHovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);

    uint32_t w = (uint32_t)avail.x, h = (uint32_t)avail.y;
    // The profile panel goes beside the parts panel, and the plates and the
    // overlays on the left go beside both. Together they leave room for the
    // plates.
    const float panelMaxWidth = avail.x * (m_profile.isOpen() && m_parts.isOpen() ? 0.36f : 0.6f);
    const float partsWidth = m_parts.coveredWidth(panelMaxWidth, avail.y);
    const float panelWidth = partsWidth + m_profile.coveredWidth(panelMaxWidth, avail.y);
    const ImVec2 besidePanel(viewportTopLeft.x + panelWidth, viewportTopLeft.y);
    const ImVec2 besideSize(avail.x - panelWidth, avail.y);
    m_views.setViewArea(avail.x, avail.y, panelWidth);

    GLuint tex = controller.renderAndGetTexture(w, h, ImGui::GetIO().DeltaTime, ImGui::IsWindowHovered());
    // NOT flipped -- unlike PartsPanel's STL thumbnail and
    // CameraGizmoOverlay's camera gizmo (both of which do need the
    // Y flip), the main viewport render was ALREADY correctly
    // oriented without one. A flip was tried here as a fix for the
    // raycast miss (theorizing the display was silently mirrored,
    // matching those other two textures) -- it visibly turned the
    // scene upside down instead, disproving that theory. Reverted;
    // the raycast bug is still unexplained, don't reintroduce this
    // without visual confirmation it's actually needed.
    if (tex)
    {
        ImGui::Image((ImTextureID)(intptr_t)tex, avail);

        // These use the rect of the last item, so they must directly follow Image().
        if (m_registry && viewHovered) m_registry->renderDragDropTargets("ASSET_PATHS");
        if (m_registry && viewHovered && inputEnabled) m_registry->renderFileDropTarget();
    }

    // ImGui::Image() registers with id=0, so IsItemHovered() on it
    // does NOT defer to items drawn on top of it later this frame
    // (gizmo buttons, the layer-range sliders, the debug checkboxes
    // below all sit visually on top of this same image). A plain
    // geometric rect test avoids that trap; the actual "is a *real*
    // widget on top of the cursor" check happens further down, once
    // every overlay for this frame has actually been submitted.
    bool imageAreaHovered = inputEnabled && viewHovered && w > 0 && h > 0 &&
        ImGui::IsMouseHoveringRect(viewportTopLeft, ImVec2(viewportTopLeft.x + (float)w, viewportTopLeft.y + (float)h));

    bool leftClicked = ImGui::IsMouseClicked(ImGuiMouseButton_Left);
    bool leftDoubleClicked = ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
    bool rightClicked = ImGui::IsMouseClicked(ImGuiMouseButton_Right);
    float wheel = ImGui::GetIO().MouseWheel;

    RaycastHit clickHit, wheelHit;
    bool haveClickHit = false, haveWheelHit = false;

    if (imageAreaHovered && (leftClicked || wheel != 0.0f))
    {
        const Ray ray = mouseRay(viewportTopLeft, w, h);
        if (leftClicked) { clickHit = controller.raycast(ray.origin, ray.direction); haveClickHit = true; }
        if (wheel != 0.0f) { wheelHit = controller.raycast(ray.origin, ray.direction); haveWheelHit = true; }
    }

    if (ImGui::IsMouseReleased(ImGuiMouseButton_Left)) m_orbiting = false;
    if (ImGui::IsMouseReleased(ImGuiMouseButton_Right)) m_panning = false;

    // Driven by IsMouseDown rather than re-checking hover every frame,
    // so a fast drag that momentarily leaves the viewport rect doesn't
    // interrupt the rotate/pan already in progress.
    //
    // Rotation is disabled in the multi-plate view -- it's an
    // overview at a fixed, purpose-fit angle (see
    // computeOverviewCamera()), and orbiting away from it both loses
    // that framing and was the exact scenario that caused the
    // "rotated the camera" confusion earlier in this feature's
    // development. Panning/zoom are left enabled -- only rotation is
    // disabled here, per request.
    if (m_orbiting && m_orbitArmed && !m_views.isMultiPlateActive()
        && (ImGui::GetIO().MouseDelta.x != 0.0f || ImGui::GetIO().MouseDelta.y != 0.0f))
    {
        ImVec2 delta = ImGui::GetIO().MouseDelta;
        controller.orbit(delta.x * 0.005f, -delta.y * 0.005f);
    }
    if (m_panning && (ImGui::GetIO().MouseDelta.x != 0.0f || ImGui::GetIO().MouseDelta.y != 0.0f))
    {
        ImVec2 delta = ImGui::GetIO().MouseDelta;
        controller.pan(delta.x, delta.y);
    }

    // In the bottom left corner, next to the parts panel.
    const float gizmoMargin = 14.0f;
    const ImVec2 gizmoTopLeft(besidePanel.x + gizmoMargin,
        besidePanel.y + besideSize.y - gizmoMargin - CameraGizmoOverlay::k_size);
    m_gizmo.render(controller, gizmoTopLeft, !m_views.isMultiPlateActive() && inputEnabled);

    m_parts.render(viewportTopLeft, panelMaxWidth, avail.y);
    m_profile.render(ImVec2(viewportTopLeft.x + partsWidth, viewportTopLeft.y), panelMaxWidth, avail.y);

    const ImVec2 layerControlsEnd = renderLayerControls(besidePanel, besideSize,
        gizmoMargin + CameraGizmoOverlay::k_size);
    renderHiddenPlateMessage(besidePanel, besideSize);
    const ImVec2 toggleEnd = renderViewToggle(besidePanel, besideSize, layerControlsEnd);
    if (auto* layout = m_views.multiPlateLayout())
        renderMultiPlateMinimap(*layout, controller.camera(), m_views.aspect(), ImVec2(toggleEnd.x, toggleEnd.y + 8.0f));
    renderNotice(besidePanel, besideSize, ImVec2(gizmoTopLeft.x + CameraGizmoOverlay::k_size, gizmoTopLeft.y));

    // Not a widget for ImGui, so IsAnyItemHovered() does not know about it.
    const bool onMoveHandle = m_moveGizmo.render(m_views, m_actions, viewportTopLeft, avail, inputEnabled);

    // Everything that can visually sit on top of the viewport this
    // frame (gizmo, layer sliders, debug checkboxes) has now been
    // submitted, so IsAnyItemHovered() correctly reflects whether the
    // cursor is actually over one of THEM rather than bare viewport --
    // that's what was letting scroll/click on those widgets also
    // drive the camera before.
    bool blockedByOtherWidget = ImGui::IsAnyItemHovered();
    bool viewportInputAllowed = imageAreaHovered && !blockedByOtherWidget;

    if (viewportInputAllowed)
    {
        if (leftClicked && !onMoveHandle)
        {
            m_orbitArmed = !(haveClickHit && clickHit.hit && !clickHit.isPlateHit);   // hit a part -> don't arm orbit
            m_orbiting = true;

            // In the overview, clicking a plate (or a part on one) makes it
            // current. Switching plates clears the selection, so do it first.
            if (haveClickHit && clickHit.hit && !clickHit.buildPlateId.empty())
                m_ctx.navigation().setBuildPlate(clickHit.buildPlateId);

            auto& selection = m_ctx.navigation().selection();
            if (haveClickHit && clickHit.hit && !clickHit.isPlateHit && !clickHit.instanceId.empty())
            {
                if (ImGui::GetIO().KeyCtrl) selection.toggle(clickHit.instanceId);
                else                        selection.select(clickHit.instanceId, false);
            }
            else if (!ImGui::GetIO().KeyCtrl)
            {
                selection.clear();
            }
        }
        if (rightClicked)
            m_panning = true;
        if (wheel != 0.0f)
            controller.zoomToPoint(wheel * 10.0f, (haveWheelHit && wheelHit.hit) ? &wheelHit.point : nullptr);

        // Double-click a build plate (or a part sitting on one) in the
        // multi-plate overview -> switch to the editable single-plate
        // view for that plate, with the camera animating in. clickHit
        // is already populated above since leftClicked is true on the
        // same frame IsMouseDoubleClicked() fires. Only meaningful in
        // the multi-plate view -- editable_scene only ever has one
        // plate.
        //
        // The camera target here is editable_scene's own default, NOT
        // MultiPlateSceneLayout's grid position for this plate --
        // EditableSceneLayout::setActiveBuildPlate() always re-centers
        // whichever plate is active at world origin (see its
        // m_plateOffset derivation), independent of where that same
        // plate happened to sit in the grid a moment ago.
        if (leftDoubleClicked && !onMoveHandle && haveClickHit && clickHit.hit && !clickHit.buildPlateId.empty()
            && m_views.isMultiPlateActive())
        {
            auto* project = m_ctx.navigation().currentProject();
            domain::v1::BuildPlate* targetPlate = nullptr;
            if (project)
            {
                for (auto* p : project->buildPlates)
                    if (p && p->Id == clickHit.buildPlateId) { targetPlate = p; break; }
            }

            if (targetPlate)
            {
                m_views.switchToEditable(targetPlate);
            }
        }
    }
}

BuildPlateViewport::Ray BuildPlateViewport::mouseRay(ImVec2 viewportTopLeft, uint32_t w, uint32_t h)
{
    ImVec2 mousePos = ImGui::GetMousePos();
    float px = mousePos.x - viewportTopLeft.x;
    float py = mousePos.y - viewportTopLeft.y;
    float ndcX = (px / (float)w) * 2.0f - 1.0f;
    // Flipped relative to the textbook screen-to-NDC formula
    // (1 - (py/h)*2) -- empirically confirmed by directly testing
    // both: flipping the main-viewport DISPLAY made every
    // raycast hit correctly, but visibly turned the render
    // upside down (reverted -- the render was already correctly
    // oriented on its own). This applies that same Y correction
    // only to the ray math instead, leaving the display alone --
    // whatever in this pipeline maps screen Y to render Y isn't
    // the naive relationship this formula assumed, but it's
    // still self-consistent for VIEWING (correct as rendered),
    // just not for the mouse-to-NDC math used here.
    float ndcY = -1.0f + (py / (float)h) * 2.0f;
    float aspect = (float)w / (float)h;

    const auto camCtx = domain::v1::buildCameraContext(m_views.controller().camera(), aspect);

    glm::vec4 rayClip(ndcX, ndcY, -1.0f, 1.0f);
    glm::vec4 rayEye = glm::inverse(camCtx.proj) * rayClip;
    rayEye = glm::vec4(rayEye.x, rayEye.y, -1.0f, 0.0f);
    glm::vec3 rayWorld = glm::normalize(glm::vec3(glm::inverse(camCtx.view) * rayEye));

    return { camCtx.camPos, rayWorld };
}

// Says why the one-plate view is empty, with a button to show the plate again.
void BuildPlateViewport::renderHiddenPlateMessage(ImVec2 viewportTopLeft, ImVec2 avail)
{
    if (!m_views.isEditableActive()) return;

    const auto* plate = m_ctx.navigation().currentBuildPlate();
    if (!plate || plate->visible) return;

    const std::string text = (plate->name.empty() ? std::string("This plate") : plate->name) + " is hidden";
    const char* button = "Show plate";
    const ImVec2 textSize = ImGui::CalcTextSize(text.c_str());
    const float buttonWidth = ImGui::CalcTextSize(button).x + ImGui::GetStyle().FramePadding.x * 2.0f;
    const ImVec2 center(viewportTopLeft.x + avail.x * 0.5f, viewportTopLeft.y + avail.y * 0.5f);

    ImGui::GetWindowDrawList()->AddText(ImVec2(center.x - textSize.x * 0.5f, center.y - textSize.y - 4.0f),
        ImGui::GetColorU32(ImGuiCol_Text), text.c_str());
    ImGui::SetCursorScreenPos(ImVec2(center.x - buttonWidth * 0.5f, center.y + 4.0f));
    if (ImGui::Button(button)) m_actions.setPlateVisible(plate->Id, true);
}

// Top centre: switches between one plate and all plates. Named after the view
// that a click goes to.
ImVec2 BuildPlateViewport::renderViewToggle(ImVec2 viewportTopLeft, ImVec2 avail, ImVec2 layerControlsEnd)
{
    if (!m_views.ready()) return ImVec2(viewportTopLeft.x + avail.x * 0.5f, viewportTopLeft.y);

    const char* toMulti = ICON_FA_TH "  Multi view";
    const char* toSingle = ICON_FA_SQUARE "  Single view";
    const bool showingAll = m_views.isShowingAllPlates();

    // As wide as the longer name, so that it does not change size on a click.
    const ImVec2 padding(12.0f, 6.0f);
    const ImVec2 multiSize = ImGui::CalcTextSize(toMulti);
    const ImVec2 singleSize = ImGui::CalcTextSize(toSingle);
    const ImVec2 size((std::max)(multiSize.x, singleSize.x) + padding.x * 2.0f,
        (std::max)(multiSize.y, singleSize.y) + padding.y * 2.0f);

    const float margin = 8.0f;
    ImVec2 topLeft(viewportTopLeft.x + (avail.x - size.x) * 0.5f, viewportTopLeft.y + margin);
    // In a narrow window, go under the checkboxes of the toolpath view.
    if (topLeft.x < layerControlsEnd.x + margin) topLeft.y = layerControlsEnd.y + margin;
    ImGui::SetCursorScreenPos(topLeft);

    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, padding);
    ImGui::PushID("viewToggle");
    if (ImGui::Button(showingAll ? toSingle : toMulti, size))
        m_views.toggle();
    ImGui::PopID();
    ImGui::PopStyleVar();

    if (ImGui::IsItemHovered())
        ImGui::SetTooltip(showingAll ? "Show only the current build plate" : "Show all build plates");
    return ImVec2(topLeft.x + size.x * 0.5f, topLeft.y + size.y);
}

// What the last arrange did to other plates, bottom centre, with an X.
void BuildPlateViewport::renderNotice(ImVec2 viewportTopLeft, ImVec2 avail, ImVec2 gizmoTopRight)
{
    const std::string& notice = m_actions.notice();
    if (notice.empty()) return;

    const float padding = 10.0f;
    const float closeWidth = ImGui::GetFrameHeight();
    const ImVec2 textSize = ImGui::CalcTextSize(notice.c_str());
    const ImVec2 size(textSize.x + closeWidth + padding * 3.0f, textSize.y + padding * 2.0f);
    ImVec2 topLeft(viewportTopLeft.x + (avail.x - size.x) * 0.5f,
        viewportTopLeft.y + avail.y - size.y - padding);
    // In a narrow window, go above the camera gizmo.
    if (topLeft.x < gizmoTopRight.x + padding) topLeft.y = gizmoTopRight.y - size.y - padding;

    ImDrawList* drawList = ImGui::GetWindowDrawList();
    drawList->AddRectFilled(topLeft, ImVec2(topLeft.x + size.x, topLeft.y + size.y), IM_COL32(20, 20, 24, 225), 4.0f);
    drawList->AddText(ImVec2(topLeft.x + padding, topLeft.y + padding), IM_COL32(255, 210, 120, 255), notice.c_str());

    ImGui::SetCursorScreenPos(ImVec2(topLeft.x + size.x - closeWidth - padding, topLeft.y + padding));
    if (ImGui::SmallButton("X##notice"))
        m_actions.dismissNotice();
}

// Only shown for a renderer that has layers, such as the toolpath view.
ImVec2 BuildPlateViewport::renderLayerControls(ImVec2 topLeft, ImVec2 avail, float bottomSpace)
{
    ViewportController& controller = m_views.controller();
    if (controller.activeLayerCount() <= 0) return topLeft;

    controller.renderActiveUI(topLeft, avail);   // submitted after the image, so it is on top

    int maxLayer = controller.activeLayerCount() - 1;
    // The view keeps the range. A new toolpath starts with all of its layers.
    int startLayer = controller.activeVisibleLayerStart();
    int endLayer = controller.activeVisibleLayerEnd();

    ImVec2 scrubPos(topLeft.x + 8.0f, topLeft.y + 8.0f);
    // Stop above the camera gizmo in the bottom left corner.
    ImVec2 scrubSize(20.0f, (std::max)(avail.y - 16.0f - bottomSpace, 40.0f));

    ImGui::SetCursorScreenPos(scrubPos);
    ImGui::VSliderInt("##layerStart", scrubSize, &startLayer, 0, maxLayer, "%d");

    ImGui::SetCursorScreenPos(ImVec2(scrubPos.x + 28.0f, scrubPos.y));
    ImGui::VSliderInt("##layerEnd", scrubSize, &endLayer, 0, maxLayer, "%d");

    if (startLayer > endLayer) endLayer = startLayer;   // keep valid — start layer alone gives a single-layer view
    controller.setActiveVisibleLayerRange(startLayer, endLayer);

    static bool showModel = true, showRibbon = true;

    ImVec2 debugPos(topLeft.x + 150.0f, topLeft.y + 8.0f);
    ImGui::SetCursorScreenPos(debugPos);

    if (ImGui::Checkbox("Show Mesh", &showModel))
        m_ctx.eventBus->publish("debug.toggle.model", showModel ? "1" : "0");

    ImGui::SameLine();

    if (ImGui::Checkbox("Show Ribbon", &showRibbon))
        m_ctx.eventBus->publish("debug.toggle.ribbon", showRibbon ? "1" : "0");
    const float right = ImGui::GetItemRectMax().x;

    ImVec2 debugPos2(topLeft.x + 150.0f, topLeft.y + 30.0f);
    ImGui::SetCursorScreenPos(debugPos2);
    static bool solidShader = false;
    if (ImGui::Checkbox("Solid Shading", &solidShader))
        m_ctx.eventBus->publish("debug.toggle.solidshader", solidShader ? "1" : "0");
    return ImVec2(right, ImGui::GetItemRectMax().y);
}
