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

    // No padding: the 3D view fills the whole window.
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    // The name is only for imgui.ini.
    const bool visible = ImGui::Begin("Build Plate");
    ImGui::PopStyleVar();
    if (visible)
        renderView(inputEnabled);
    ImGui::End();
}

void BuildPlateViewport::renderView(bool inputEnabled)
{
    m_views.update();
    ViewportController& controller = m_views.controller();
    // For the whole frame, also if one of the buttons below goes to another view.
    const bool isAssembly = m_views.isAssemblyActive();

    ImVec2 viewportTopLeft = ImGui::GetCursorScreenPos();
    ImVec2 avail = ImGui::GetContentRegionAvail();

    // False over the panels and over any window in front of this one. Not
    // blocked by an active item, because a part dragged from the panel is one.
    const bool viewHovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);

    // The assembly panel is not over the view but beside it, and its details are under it.
    const ImVec2 windowTopLeft = viewportTopLeft, windowSize = avail;
    const float assemblyMaxWidth = avail.x * 0.64f;
    if (isAssembly)
    {
        const float wallWidth = m_assembly.coveredWidth(assemblyMaxWidth, avail.y);
        viewportTopLeft.x += wallWidth;
        avail.x -= wallWidth;
        avail.y -= wallWidth > 0.0f ? m_assembly.detailsHeight(avail.y) : 0.0f;
        ImGui::SetCursorScreenPos(viewportTopLeft);
    }

    uint32_t w = (uint32_t)avail.x, h = (uint32_t)avail.y;
    // The profile panel goes beside the parts panel, and the plates and the
    // overlays on the left go beside both. Together they leave room for the
    // plates.
    const float panelMaxWidth = avail.x * (m_profile.isOpen() && m_parts.isOpen() ? 0.36f : 0.6f);
    const float partsWidth = m_parts.coveredWidth(panelMaxWidth, avail.y);
    const float panelWidth = isAssembly ? 0.0f
        : partsWidth + m_profile.coveredWidth(panelMaxWidth, avail.y);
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
        if (m_registry && viewHovered && !isAssembly) m_registry->renderDragDropTargets("ASSET_PATHS");
        if (m_registry && viewHovered && inputEnabled && !isAssembly) m_registry->renderFileDropTarget();
    }

    // ImGui::Image() registers with id=0, so IsItemHovered() on it
    // does NOT defer to items drawn on top of it later this frame
    // (gizmo buttons, the layer-range sliders, the checkboxes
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
        // In the assembly a click is only known when the button is released, see below.
        if (leftClicked && !isAssembly) { clickHit = controller.raycast(ray.origin, ray.direction); haveClickHit = true; }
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

    if (isAssembly)
    {
        m_assembly.render(windowTopLeft, assemblyMaxWidth, windowSize.y, ImVec2(viewportTopLeft.x, viewportTopLeft.y + avail.y),
            ImVec2(avail.x, windowSize.y - avail.y));
        renderAssemblyMessage(besidePanel, besideSize);
    }
    else
    {
        m_parts.render(viewportTopLeft, panelMaxWidth, avail.y);
        m_profile.render(ImVec2(viewportTopLeft.x + partsWidth, viewportTopLeft.y), panelMaxWidth, avail.y);
    }

    const ImVec2 layerControlsEnd = renderLayerControls(besidePanel, besideSize,
        gizmoMargin + CameraGizmoOverlay::k_size);
    renderHiddenPlateMessage(besidePanel, besideSize);
    const ImVec2 switcherEnd = renderViewSwitcher(besidePanel, besideSize, layerControlsEnd);
    if (auto* layout = isAssembly ? nullptr : m_views.multiPlateLayout())
        renderMultiPlateMinimap(*layout, controller.camera(), m_views.aspect(), ImVec2(switcherEnd.x, switcherEnd.y + 8.0f));
    renderNotice(besidePanel, besideSize, ImVec2(gizmoTopLeft.x + CameraGizmoOverlay::k_size, gizmoTopLeft.y));

    // Not a widget for ImGui, so IsAnyItemHovered() does not know about it.
    const bool onMoveHandle = !isAssembly && m_moveGizmo.render(m_views, m_actions, viewportTopLeft, avail, inputEnabled);

    // Everything that can visually sit on top of the viewport this
    // frame (gizmo, layer sliders, checkboxes) has now been
    // submitted, so IsAnyItemHovered() correctly reflects whether the
    // cursor is actually over one of THEM rather than bare viewport --
    // that's what was letting scroll/click on those widgets also
    // drive the camera before.
    bool blockedByOtherWidget = ImGui::IsAnyItemHovered();
    bool viewportInputAllowed = imageAreaHovered && !blockedByOtherWidget;

    if (viewportInputAllowed && isAssembly)
    {
        // The printer is everywhere, so a drag always turns it, and a click selects.
        if (leftClicked) m_orbiting = m_orbitArmed = m_mayPick = true;
        if (rightClicked) m_panning = true;
        if (wheel != 0.0f)
            controller.zoomToPoint(wheel * (std::max)(10.0f, controller.camera().distance * 0.08f),
                (haveWheelHit && wheelHit.hit) ? &wheelHit.point : nullptr);

        const ImGuiIO& io = ImGui::GetIO();
        const bool isDrag = io.MouseDragMaxDistanceSqr[ImGuiMouseButton_Left] >= io.MouseDragThreshold * io.MouseDragThreshold;
        if (ImGui::IsMouseReleased(ImGuiMouseButton_Left) && m_mayPick && !isDrag)
        {
            const Ray ray = mouseRay(viewportTopLeft, w, h);
            m_views.assemblyScene()->select(m_views.assemblyScene()->pick(ray.origin, ray.direction, controller.camera()));
        }
    }
    if (ImGui::IsMouseReleased(ImGuiMouseButton_Left)) m_mayPick = false;
    if (viewportInputAllowed && !isAssembly)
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

// Top centre.
ImVec2 BuildPlateViewport::renderViewSwitcher(ImVec2 viewportTopLeft, ImVec2 avail, ImVec2 layerControlsEnd)
{
    if (!m_views.ready()) return ImVec2(viewportTopLeft.x + avail.x * 0.5f, viewportTopLeft.y);

    struct View
    {
        const char* label;
        const char* tip;
        bool isActive, isEnabled;
        void (BuildPlateViews::*show)();
    };
    const bool hasToolpath = m_views.canShowToolpath();
    const View views[] = {
        { ICON_FA_TH_LARGE "  Plates", "Prepare parts for printing (Ctrl+1)", m_views.isPlatesActive(), true, &BuildPlateViews::showPlates },
        { ICON_FA_LAYER_GROUP "  Toolpath", hasToolpath ? "What the printer will do (Ctrl+2)" : "Slice a plate or open a G-code file first",
            m_views.isToolpathActive(), hasToolpath, &BuildPlateViews::showToolpath },
        { ICON_FA_PUZZLE_PIECE "  Assembly", "See which toolheads fit on a printer (Ctrl+3)", m_views.isAssemblyActive(), true,
            &BuildPlateViews::showAssembly },
    };

    // Named after the view that a click goes to.
    const char* toMulti = ICON_FA_TH "  Multi view";
    const char* toSingle = ICON_FA_SQUARE "  Single view";
    const bool showingAll = m_views.isShowingAllPlates();

    const ImVec2 padding(12.0f, 6.0f);
    const float between = 1.0f, gap = 6.0f, margin = 8.0f;
    const auto widthOf = [&](const char* label) { return ImGui::CalcTextSize(label).x + padding.x * 2.0f; };
    const float height = ImGui::GetTextLineHeight() + padding.y * 2.0f;
    // As wide as the longer name, so that it does not change size on a click.
    const float toggleWidth = (std::max)(widthOf(toMulti), widthOf(toSingle));
    float width = -between;
    for (const View& view : views) width += widthOf(view.label) + between;

    ImVec2 topLeft(viewportTopLeft.x + (std::max)((avail.x - width) * 0.5f, margin), viewportTopLeft.y + margin);
    // In a narrow window, go beside the checkboxes of the toolpath view, or else under them.
    if (topLeft.x < layerControlsEnd.x + margin)
    {
        if (layerControlsEnd.x + margin + width <= viewportTopLeft.x + avail.x) topLeft.x = layerControlsEnd.x + margin;
        else topLeft.y = (std::max)(topLeft.y, layerControlsEnd.y + margin);
    }

    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, padding);
    ImGui::PushID("viewSwitcher");
    float x = topLeft.x;
    for (const View& view : views)
    {
        const ImVec2 size(widthOf(view.label), height);
        ImGui::SetCursorScreenPos(ImVec2(x, topLeft.y));
        x += size.x + between;

        ImGui::BeginDisabled(!view.isEnabled && !view.isActive);
        if (view.isActive) ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
        const bool clicked = ImGui::Button(view.label, size);
        if (view.isActive) ImGui::PopStyleColor();
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", view.tip);
        if (clicked && !view.isActive) (m_views.*view.show)();
    }

    const float middle = topLeft.x + width * 0.5f;
    float bottom = topLeft.y + height;
    // Centred under the three.
    if (m_views.isPlatesActive())
    {
        ImGui::SetCursorScreenPos(ImVec2(middle - toggleWidth * 0.5f, bottom + gap));
        bottom += gap + height;
        if (ImGui::Button(showingAll ? toSingle : toMulti, ImVec2(toggleWidth, height)))
            m_views.toggle();
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip(showingAll ? "Show only the current build plate" : "Show all build plates");
    }
    else if (m_views.isAssemblyActive() && !m_ctx.assembly()->assembly().files.empty())
    {
        const char* part = "This part";
        const char* whole = "Whole printer";
        const bool isWhole = m_views.isWholeAssemblyShown();
        x = middle - (widthOf(part) + between + widthOf(whole)) * 0.5f;
        for (const bool isForWhole : { false, true })
        {
            const char* label = isForWhole ? whole : part;
            ImGui::SetCursorScreenPos(ImVec2(x, bottom + gap));
            x += widthOf(label) + between;
            const bool isActive = isForWhole == isWhole;
            if (isActive) ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
            const bool clicked = ImGui::Button(label, ImVec2(widthOf(label), height));
            if (isActive) ImGui::PopStyleColor();
            if (ImGui::IsItemHovered()) ImGui::SetTooltip(isForWhole ? "Zoom out" : "Zoom in on the toolhead or mod that you picked last");
            if (clicked && isForWhole) m_views.showWholeAssembly();
            else if (clicked) m_views.showAssemblyPart(m_views.assemblyPart());
        }
        bottom += gap + height;
    }
    ImGui::PopID();
    ImGui::PopStyleVar();
    return ImVec2(middle, bottom);
}

// Says why the assembly view is empty.
void BuildPlateViewport::renderAssemblyMessage(ImVec2 viewportTopLeft, ImVec2 avail)
{
    const ports::Assembly& assembly = m_ctx.assembly()->assembly();
    if (!assembly.files.empty()) return;

    const char* text = assembly.work == ports::Assembly::Work::ReadingPrinter ? "Reading the printer..."
        : m_assembly.isOpen() ? "Choose a printer on the left to see which toolheads fit on it"
        : "Choose a printer in Views > Assembly Panel to see which toolheads fit on it";
    const ImVec2 size = ImGui::CalcTextSize(text);
    ImGui::GetWindowDrawList()->AddText(ImVec2(viewportTopLeft.x + (avail.x - size.x) * 0.5f, viewportTopLeft.y + (avail.y - size.y) * 0.5f),
        ImGui::GetColorU32(ImGuiCol_Text), text);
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

    const ImVec2 rendererControlsEnd = controller.renderActiveUI(topLeft, avail);   // submitted after the image, so it is on top

    int maxLayer = controller.activeLayerCount() - 1;
    // The view keeps the range. A new toolpath starts with all of its layers.
    int startLayer = controller.activeVisibleLayerStart();
    int endLayer = controller.activeVisibleLayerEnd();

    ImVec2 scrubPos(topLeft.x + 8.0f, topLeft.y + 8.0f);
    // Wide enough for a layer number of four digits. The line kinds panel starts
    // beside the sliders, see ToolpathRibbonGLRender::renderUI().
    // Stop above the camera gizmo in the bottom left corner.
    ImVec2 scrubSize(40.0f, (std::max)(avail.y - 16.0f - bottomSpace, 40.0f));

    ImGui::SetCursorScreenPos(scrubPos);
    ImGui::VSliderInt("##layerStart", scrubSize, &startLayer, 0, maxLayer, "%d");

    ImGui::SetCursorScreenPos(ImVec2(scrubPos.x + 46.0f, scrubPos.y));
    ImGui::VSliderInt("##layerEnd", scrubSize, &endLayer, 0, maxLayer, "%d");

    if (startLayer > endLayer) endLayer = startLayer;   // keep valid — start layer alone gives a single-layer view
    controller.setActiveVisibleLayerRange(startLayer, endLayer);
    return rendererControlsEnd;
}
