#include "adapters/ui/plugins/ApplicationUiPlugin/PartsPanel.h"

#include "adapters/loaders/StlLoaderAdapter.h"
#include "adapters/ui/ColourUtils.h"
#include "ports/ProjectProfiles.h"

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <utility>

namespace {

    constexpr float k_margin = 12.0f;            // around the panel, to the edges of the view
    constexpr float k_minWidth = 200.0f;
    constexpr float k_maxPartOfView = 0.6f;      // leaves room for the plates
    constexpr float k_minHeight = 260.0f;        // what the sections need at their smallest
    constexpr float k_backgroundAlpha = 0.65f;

    // A rectangle in the colour of a filament, in front of its name. The name
    // starts with colourSpace(), to leave room for it.
    ImVec2 colourSize()
    {
        const float height = ImGui::GetFontSize() * 0.8f;
        return ImVec2(height * 1.6f, height);
    }

    std::string colourSpace()
    {
        const float width = colourSize().x + ImGui::GetStyle().ItemInnerSpacing.x;
        return std::string(static_cast<size_t>(std::ceil(width / ImGui::CalcTextSize(" ").x)), ' ');
    }

    // textStart is the top left of the text line.
    void drawColour(ImDrawList& drawList, ImVec2 textStart, const ImVec4& colour)
    {
        const ImVec2 size = colourSize();
        const ImVec2 min(textStart.x, textStart.y + (ImGui::GetFontSize() - size.y) * 0.5f);
        const ImVec2 max(min.x + size.x, min.y + size.y);
        drawList.AddRectFilled(min, max, ImGui::GetColorU32(colour), 2.0f);
        // So that a dark colour shows too.
        drawList.AddRect(min, max, ImGui::GetColorU32(ImVec4(1.0f, 1.0f, 1.0f, 0.4f)), 2.0f);
    }

    void sectionHeader(const char* title)
    {
        ImGui::Spacing();
        ImVec2 p0 = ImGui::GetCursorScreenPos();
        float  w = ImGui::GetContentRegionAvail().x;
        ImGui::GetWindowDrawList()->AddRectFilled(
            p0, ImVec2(p0.x + w, p0.y + 26.0f),
            ImGui::GetColorU32(ImVec4(1, 1, 1, 0.05f)), 3.0f);
        ImGui::SetCursorScreenPos(ImVec2(p0.x + 6.0f, p0.y + 5.0f));
        ImGui::TextUnformatted(title);
        ImGui::SetCursorScreenPos(ImVec2(p0.x, p0.y + 32.0f));
        ImGui::Spacing();
    }

    void readOnlyRow(const char* key, const std::string& value)
    {
        if (value.empty()) return;
        ImGui::PushStyleColor(ImGuiCol_Text,
            ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        ImGui::TextUnformatted(key);
        ImGui::PopStyleColor();
        ImGui::SameLine();
        ImGui::TextWrapped("%s", value.c_str());
        ImGui::Spacing();
    }

} // namespace

void PartsPanel::setOpen(bool open)
{
    m_open = open;
    m_host.rememberWindowOpen(k_name, open);
}

float PartsPanel::coveredWidth(ImVec2 viewSize) const
{
    const float maxWidth = viewSize.x * k_maxPartOfView;
    if (!m_open || viewSize.y - k_margin * 2.0f < k_minHeight || maxWidth < k_minWidth) return 0.0f;
    return k_margin + ImClamp(m_width, k_minWidth, maxWidth);
}

void PartsPanel::render(ImVec2 viewTopLeft, ImVec2 viewSize)
{
    const float covered = coveredWidth(viewSize);
    if (covered == 0.0f) return;

    const ImVec2 topLeft(viewTopLeft.x + k_margin, viewTopLeft.y + k_margin);
    const float height = viewSize.y - k_margin * 2.0f;
    const float maxWidth = viewSize.x * k_maxPartOfView;
    const float width = covered - k_margin;

    // A child window, because those are always drawn on top of their parent and
    // keep the mouse from it.
    ImVec4 background = ImGui::GetStyleColorVec4(ImGuiCol_WindowBg);
    background.w = k_backgroundAlpha;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, background);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 6.0f);
    ImGui::SetCursorScreenPos(topLeft);
    ImGui::BeginChild("##parts_panel", ImVec2(width, height), true,
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();

    // The sections inside show the panel's background, not one of their own.
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0, 0, 0, 0));
    renderHeader();
    renderSplitView();
    ImGui::PopStyleColor();
    ImGui::EndChild();

    renderWidthHandle(ImVec2(topLeft.x + width, topLeft.y), height, maxWidth);
}

void PartsPanel::renderHeader()
{
    ImGui::TextUnformatted("Parts");
    ImGui::SameLine(ImGui::GetWindowContentRegionMax().x - ImGui::GetFontSize());
    if (ImGui::SmallButton("X##close"))
        setOpen(false);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Close, the Parts button opens it again");
}

// Along the right edge, just outside the panel.
void PartsPanel::renderWidthHandle(ImVec2 topLeft, float height, float maxWidth)
{
    const float handleWidth = 6.0f;
    ImGui::SetCursorScreenPos(topLeft);
    ImGui::InvisibleButton("##parts_width", ImVec2(handleWidth, height));

    if (ImGui::IsItemActive())
        m_width = ImClamp(m_width + ImGui::GetIO().MouseDelta.x, k_minWidth, maxWidth);
    if (ImGui::IsItemHovered() || ImGui::IsItemActive())
    {
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
        ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(topLeft.x + 1.0f, topLeft.y),
            ImVec2(topLeft.x + 3.0f, topLeft.y + height), ImGui::GetColorU32(ImGuiCol_SeparatorHovered));
    }
}

// Tree on top, then properties, then the preview.
void PartsPanel::renderSplitView()
{
    const float splitterH = 6.0f;
    const float minTree = 60.0f;
    const float minProps = 60.0f;
    const float minPreview = 60.0f;
    const float avail = ImGui::GetContentRegionAvail().y;

    // Clamp tree height
    m_treeHeight = ImClamp(m_treeHeight, minTree, avail - minProps - minPreview - splitterH * 2);
    // Clamp preview height
    m_previewHeight = ImClamp(m_previewHeight, minPreview, avail - m_treeHeight - minProps - splitterH * 2);

    // ---- Tree ----
    ImGui::BeginChild("##slicer_tree", ImVec2(0, m_treeHeight), true,
        ImGuiWindowFlags_HorizontalScrollbar);

    // Capture the wheel before anything else consumes it.
    ImGuiContext& g = *GImGui;
    if (ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem))
    {
        float wheel = g.IO.MouseWheel;
        if (wheel != 0.0f)
        {
            ImGuiWindow* window = ImGui::GetCurrentWindow();
            window->Scroll.y -= wheel * window->CalcFontSize() * 3.0f;
            window->Scroll.y = ImClamp(window->Scroll.y, 0.0f, window->ScrollMax.y);
        }
    }

    renderTree();
    ImGui::EndChild();

    // ---- Splitter: tree / properties ----
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(1, 1, 1, 0.08f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(1, 1, 1, 0.15f));
    ImGui::Button("##split1", ImVec2(-1, splitterH));
    ImGui::PopStyleColor(3);
    if (ImGui::IsItemActive())
    {
        float delta = ImGui::GetIO().MouseDelta.y;
        float newTop = m_treeHeight + delta;
        if (newTop >= minTree && (avail - newTop - m_previewHeight - splitterH * 2) >= minProps)
            m_treeHeight = newTop;
    }
    if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);

    // ---- Properties ----
    float propsHeight = avail - m_treeHeight - m_previewHeight - splitterH * 2;
    propsHeight = std::max(propsHeight, minProps);
    ImGui::BeginChild("##slicer_props", ImVec2(0, propsHeight), true);
    renderProperties();
    ImGui::EndChild();

    // ---- Splitter: properties / preview ----
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(1, 1, 1, 0.08f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(1, 1, 1, 0.15f));
    ImGui::Button("##split2", ImVec2(-1, splitterH));
    ImGui::PopStyleColor(3);
    if (ImGui::IsItemActive())
    {
        float delta = ImGui::GetIO().MouseDelta.y;
        float newPreview = m_previewHeight - delta;
        if (newPreview >= minPreview && (avail - m_treeHeight - newPreview - splitterH * 2) >= minProps)
            m_previewHeight = newPreview;
    }
    if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);

    // ---- Preview ----
    ImGui::BeginChild("##slicer_preview", ImVec2(0, m_previewHeight), false);
    renderPreview();
    ImGui::EndChild();
}

void PartsPanel::renderTree()
{
    // Makes the first project current if none is.
    if (!m_ctx.navigation().currentProject())
    {
        ImGui::TextDisabled("No project loaded.");
        return;
    }

    std::vector<const domain::v1::Project*> projects;
    m_ctx.workspace->read([&](const domain::v1::Workspace& ws)
        {
            for (const auto* project : ws.projects)
                if (project) projects.push_back(project);
        });
    for (const auto* project : projects) renderProject(*project);

    if (ImGui::SmallButton("+ New project")) m_pendingChange = [this]() { m_actions.addProject(); };
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Add a project with its own printer, toolheads and print profile");
    ImGui::Spacing();

    // The scanned STL library is shared by all projects.
    m_shownAssets.clear();
    m_clickedAsset = nullptr;
    for (auto& folder : m_ctx.library()->folders())
        renderFolder(folder);
    if (m_clickedAsset) handleAssetClick(*m_clickedAsset);

    if (m_pendingChange) std::exchange(m_pendingChange, nullptr)();
}

void PartsPanel::renderProject(const domain::v1::Project& project)
{
    ImGui::PushID(project.Id.c_str());

    // The node is only the arrow, see renderBuildPlates().
    constexpr ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_DefaultOpen;
    const bool isOpen = ImGui::TreeNodeEx("##project", flags);
    ImGui::SameLine(0.0f, ImGui::GetStyle().ItemSpacing.x * 2.0f);

    const std::string label = (project.name.empty() ? std::string("Project") : project.name) + "###name";
    if (ImGui::Selectable(label.c_str(), m_ctx.navigation().currentProjectId() == project.Id))
        m_ctx.navigation().setProject(project.Id);

    if (isOpen)
    {
        renderProfile(project);

        const bool platesOpen = ImGui::TreeNodeEx("##Build_plates", flags | ImGuiTreeNodeFlags_SpanAvailWidth);
        ImGui::SameLine();
        ImGui::TextUnformatted("Build Plates");
        if (platesOpen)
        {
            for (const auto* plate : project.buildPlates)
                if (plate) renderBuildPlates(project, *plate);
            ImGui::TreePop();
        }
        ImGui::TreePop();
    }
    ImGui::PopID();
}

// What the project is printed with. Picking something makes it the current
// project.
void PartsPanel::renderProfile(const domain::v1::Project& project)
{
    const ports::IConfigPort& config = *m_ctx.config;
    const domain::v1::ProjectProfile used = ports::completeProfile(config, project.profile);

    // The first choice of a list, which is no profile of its own.
    struct Default
    {
        std::string name;
        std::string id;   // of the profile that it stands for
        bool isMissing = false;
    };

    const float left = ImGui::GetCursorPosX();
    const auto pick = [&](const char* label, const char* type, const std::string& chosen, const std::string& usedId,
        const std::optional<Default>& byDefault, auto change)
        {
            const auto profiles = config.listProfiles(type);

            const bool usesDefault = byDefault && chosen.empty();
            std::string current = usesDefault ? byDefault->name : std::string();
            for (const auto& profile : profiles)
                if (profile.id == usedId) current = profile.name;
            const bool chosenIsMissing = !chosen.empty() && chosen != usedId;
            if (chosenIsMissing) current = chosen + " is missing";
            const bool isMissing = chosenIsMissing || (usesDefault && byDefault->isMissing);

            // Only filaments have a colour.
            const auto colourOf = [&](const std::string& id) -> std::optional<ImVec4>
                {
                    if (std::string(type) != ports::k_filamentProfile) return std::nullopt;
                    const nlohmann::json colour = config.getFrom(id, ports::k_filamentSettings, "colour");
                    if (!colour.is_string()) return std::nullopt;
                    return utils::hexToImVec4(colour.get<std::string>());
                };
            const auto currentColour = isMissing ? std::nullopt : colourOf(usesDefault ? byDefault->id : usedId);
            if (currentColour) current = colourSpace() + current;

            ImGui::PushID(label);
            ImGui::AlignTextToFramePadding();
            ImGui::TextDisabled("%s", label);
            ImGui::SameLine(left + ImGui::CalcTextSize("Toolhead T0  ").x);
            ImGui::SetNextItemWidth(-1.0f);
            if (isMissing) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.45f, 0.35f, 1.0f));
            // An open list is a window of its own.
            ImDrawList& panelDrawList = *ImGui::GetWindowDrawList();
            const ImVec2 listStart = ImGui::GetCursorScreenPos();
            const ImVec2 padding = ImGui::GetStyle().FramePadding;
            const bool isOpen = ImGui::BeginCombo("##pick", current.c_str());
            if (isMissing) ImGui::PopStyleColor();
            if (currentColour)
                drawColour(panelDrawList, ImVec2(listStart.x + padding.x, listStart.y + padding.y), *currentColour);
            if (isOpen)
            {
                const auto choice = [&](const std::string& id, const std::string& name, const std::optional<ImVec4>& colour)
                {
                    const bool isChosen = !chosenIsMissing && id == usedId;
                    const ImVec2 start = ImGui::GetCursorScreenPos();
                    const std::string text = (colour ? colourSpace() : std::string()) + name + "###" + id;
                    const bool isClicked = ImGui::Selectable(text.c_str(), isChosen);
                    if (colour) drawColour(*ImGui::GetWindowDrawList(), start, *colour);
                    if (isClicked && !isChosen)
                    {
                        // Only this choice changes, so that another missing
                        // profile is not replaced without being noticed.
                        domain::v1::ProjectProfile next = project.profile;
                        change(next, id);
                        m_pendingChange = [this, id = project.Id, next]()
                            {
                                m_ctx.navigation().setProject(id);
                                m_actions.setProjectProfile(id, next);
                            };
                    }
                    if (isChosen) ImGui::SetItemDefaultFocus();
                };
                if (byDefault) choice("", byDefault->name, colourOf(byDefault->id));
                for (const auto& profile : profiles) choice(profile.id, profile.name, colourOf(profile.id));
                ImGui::EndCombo();
            }
            else if (isMissing && ImGui::IsItemHovered())
                ImGui::SetTooltip("This profile is not in the settings. Pick another one to slice this project");
            ImGui::PopID();
        };

    // Which filament a toolhead has when the project does not pick another one.
    const auto filamentOfToolhead = [&](const std::string& toolheadId) -> Default
        {
            const std::string id = ports::filamentOf(config, toolheadId);
            for (const auto& filament : config.listProfiles(ports::k_filamentProfile))
                if (filament.id == id) return { filament.name + " (from toolhead)", id };
            return { id + " is missing (from toolhead)", id, true };
        };
    const auto chosenIn = [](const std::vector<std::string>& ids, size_t place)
        {
            return place < ids.size() ? ids[place] : std::string();
        };
    const auto setIn = [](std::vector<std::string>& ids, size_t place, const std::string& id)
        {
            if (ids.size() <= place) ids.resize(place + 1);
            ids[place] = id;
        };

    pick("Printer", ports::k_printerProfile, project.profile.printer, used.printer, std::nullopt,
        [](domain::v1::ProjectProfile& profile, const std::string& id) { profile.printer = id; });
    for (size_t place = 0; place < used.toolheads.size(); ++place)
    {
        const std::string number = used.toolheads.size() == 1 ? "" : " T" + std::to_string(place);
        pick(("Toolhead" + number).c_str(), ports::k_toolheadProfile,
            chosenIn(project.profile.toolheads, place), used.toolheads[place], std::nullopt,
            [&](domain::v1::ProjectProfile& profile, const std::string& id) { setIn(profile.toolheads, place, id); });
        pick(("Filament" + number).c_str(), ports::k_filamentProfile,
            chosenIn(project.profile.filaments, place), used.filaments[place],
            filamentOfToolhead(used.toolheads[place]),
            [&](domain::v1::ProjectProfile& profile, const std::string& id) { setIn(profile.filaments, place, id); });
    }
    pick("Print", ports::k_printProfile, project.profile.print, used.print, std::nullopt,
        [](domain::v1::ProjectProfile& profile, const std::string& id) { profile.print = id; });
}

void PartsPanel::goToPlate(const domain::v1::Project& project, const domain::v1::BuildPlate& plate)
{
    m_ctx.navigation().setProject(project.Id);
    m_ctx.navigation().setBuildPlate(plate.Id);
}

void PartsPanel::renderBuildPlates(const domain::v1::Project& project, const domain::v1::BuildPlate& plate)
{
    ImGui::PushID(plate.Id.c_str());

    // The node is only the arrow, so that it does not take the clicks meant for
    // the tickbox and the name. An empty plate has no arrow.
    ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_NoTreePushOnOpen;
    if (plate.modelInstances.empty()) flags |= ImGuiTreeNodeFlags_Leaf;
    const bool isOpen = ImGui::TreeNodeEx("##parts", flags);
    // Without a label, a node takes clicks up to two spacings past its arrow.
    ImGui::SameLine(0.0f, ImGui::GetStyle().ItemSpacing.x * 2.0f);

    const bool plateToggled = renderVisibleTickbox(plate.visible,
        "Hide this plate with its parts, and don't slice it", "Show this plate with its parts");
    ImGui::SameLine();

    const bool isCurrent = (m_ctx.navigation().currentBuildPlateId() == plate.Id);
    const std::string label = (plate.name.empty() ? std::string("Build Plate") : plate.name)
        + "  (" + std::to_string(plate.modelInstances.size()) + ")###plate";

    // BuildPlateViews::update() points the 3D view at whichever plate is current.
    ImGui::PushStyleColor(ImGuiCol_Text,
        ImGui::GetStyleColorVec4(plate.visible ? ImGuiCol_Text : ImGuiCol_TextDisabled));
    if (ImGui::Selectable(label.c_str(), isCurrent))
        goToPlate(project, plate);
    ImGui::PopStyleColor();

    const domain::v1::ModelInstance* toggled = isOpen ? renderPlateParts(project, plate) : nullptr;

    ImGui::PopID();

    if (toggled)
        m_pendingChange = [this, id = toggled->id, visible = !toggled->visible]() { m_actions.setPartVisible(id, visible); };
    else if (plateToggled)
        m_pendingChange = [this, id = plate.Id, visible = !plate.visible]() { m_actions.setPlateVisible(id, visible); };
}

// The parts on a plate. Returns the one whose tickbox was clicked, if any.
const domain::v1::ModelInstance* PartsPanel::renderPlateParts(const domain::v1::Project& project,
    const domain::v1::BuildPlate& plate)
{
    auto& selection = m_ctx.navigation().selection();

    const domain::v1::ModelInstance* toggled = nullptr;

    // Past the plate's arrow and tickbox.
    const float indent = ImGui::GetStyle().IndentSpacing * 2.0f;
    ImGui::Indent(indent);
    for (auto& instance : plate.modelInstances)
    {
        if (!instance) continue;

        ImGui::PushID(instance->id.c_str());

        if (renderVisibleTickbox(instance->visible,
            "Hide this part and leave it out of slicing", "Show this part and slice it")) toggled = instance.get();
        ImGui::SameLine();

        const std::string partLabel = (instance->name.empty() ? std::string("Part") : instance->name) + "###part";
        ImGui::PushStyleColor(ImGuiCol_Text,
            ImGui::GetStyleColorVec4(plate.visible && instance->visible ? ImGuiCol_Text : ImGuiCol_TextDisabled));
        if (ImGui::Selectable(partLabel.c_str(), selection.isSelected(instance->id)))
        {
            goToPlate(project, plate);

            if (ImGui::GetIO().KeyCtrl) selection.toggle(instance->id);
            else                        selection.select(instance->id, false);
        }
        ImGui::PopStyleColor();
        ImGui::PopID();
    }
    ImGui::Unindent(indent);

    return toggled;
}

// As high as a line of text, so that the rows stay close together. Returns
// whether it was clicked.
bool PartsPanel::renderVisibleTickbox(bool visible, const char* hideTip, const char* showTip)
{
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0.0f, 0.0f));
    const bool clicked = ImGui::Checkbox("##visible", &visible);
    ImGui::PopStyleVar();

    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", visible ? hideTip : showTip);
    return clicked;
}

void PartsPanel::renderFolder(const ProjectFolder& folder)
{
    ImGuiTreeNodeFlags flags =
        ImGuiTreeNodeFlags_DefaultOpen |
        ImGuiTreeNodeFlags_OpenOnArrow |
        ImGuiTreeNodeFlags_SpanAvailWidth;

    ImGui::PushID(folder.Id);

    bool open = ImGui::TreeNodeEx("##f", flags);
    ImGui::SameLine();
    ImGui::TextColored(ImVec4(0.85f, 0.75f, 0.35f, 1.0f), "[F]");
    ImGui::SameLine();

    std::string label = folder.name;
    int total = folder.totalAssetCount();
    if (total > 0)
        label += "  (" + std::to_string(total) + ")";
    ImGui::TextUnformatted(label.c_str());

    if (open)
    {
        for (auto& asset : folder.importedAssets)
            renderAsset(*asset);

        for (auto& sub : folder.folders)
            renderFolder(sub);

        ImGui::TreePop();
    }

    ImGui::PopID();
}

void PartsPanel::renderAsset(const ImportedAsset& asset)
{
    bool selected = m_selectedAssets.count(asset.fileLocation) > 0;
    m_shownAssets.push_back(&asset);

    ImGui::PushID(asset.fileLocation.c_str());

    // Indent to align with tree node labels
    float indent = ImGui::GetTreeNodeToLabelSpacing();
    ImGui::Indent(indent);

    // Icon — coloured by accent status
    ImVec4 iconCol = asset.isAccent
        ? ImVec4(0.40f, 0.80f, 1.00f, 1.0f)
        : ImVec4(0.65f, 0.65f, 0.65f, 1.0f);
    ImGui::TextColored(iconCol, "[S]");
    ImGui::SameLine();

    // Build label
    std::string label = asset.name;
    if (asset.quantity > 1)
        label += "  x" + std::to_string(asset.quantity);
    if (asset.isAccent)
        label += "  [A]";

    // Selectable covers the full remaining width and handles click reliably
    if (ImGui::Selectable(label.c_str(), selected,
        ImGuiSelectableFlags_SpanAllColumns))
    {
        // Handled once the whole tree is drawn, because a range can end
        // further down than this row.
        m_clickedAsset = &asset;
    }

    ImGui::Unindent(indent);
    ImGui::PopID();

    if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_None))
    {
        // Dragging a part that isn't selected drags just that part.
        if (m_selectedAssets.count(asset.fileLocation) == 0)
            selectOnly(asset);

        const std::vector<ImportedAsset*> dragged = selectedAssets();

        // One path per line.
        std::string paths;
        for (const ImportedAsset* item : dragged)
            paths += item->fileLocation + "\n";

        ImGui::SetDragDropPayload("ASSET_PATHS", paths.data(), paths.size());

        if (dragged.size() == 1)
            ImGui::Text("Dragging: %s", paths.c_str());
        else
            ImGui::Text("Dragging %d assets to Build Plate", (int)dragged.size());

        ImGui::EndDragDropSource();
    }
}

void PartsPanel::selectOnly(const ImportedAsset& asset)
{
    m_selectedAssets = { asset.fileLocation };
    m_rangeStart = asset.fileLocation;
}

// Click selects one file, Ctrl+click toggles one, Shift+click selects every
// file shown between the last one clicked and this one, in any folder.
// Ctrl+Shift+click adds that range to the selection.
void PartsPanel::handleAssetClick(const ImportedAsset& asset)
{
    const ImGuiIO& io = ImGui::GetIO();

    if (io.KeyShift)
    {
        const auto begin = m_shownAssets.begin();
        const auto end = m_shownAssets.end();
        auto first = std::find_if(begin, end,
            [this](const ImportedAsset* a) { return a->fileLocation == m_rangeStart; });
        auto last = std::find(begin, end, &asset);

        // No start, or its folder has been closed: start again from here.
        if (first == end)
        {
            m_rangeStart = asset.fileLocation;
            first = last;
        }
        if (last < first) std::swap(first, last);

        if (!io.KeyCtrl) m_selectedAssets.clear();
        for (auto it = first; it <= last; ++it)
            m_selectedAssets.insert((*it)->fileLocation);
        return;
    }

    if (io.KeyCtrl)
    {
        if (m_selectedAssets.erase(asset.fileLocation) == 0)
            m_selectedAssets.insert(asset.fileLocation);
        m_rangeStart = asset.fileLocation;
        return;
    }

    selectOnly(asset);

    StlLoaderAdapter loader = StlLoaderAdapter(*m_ctx.modelCache);
    if (loader.load(asset.fileLocation))
        m_preview.loadMesh(loader.getMesh());
}

// In tree order, including files in closed folders. Files that a new scan no
// longer finds are left out.
std::vector<ImportedAsset*> PartsPanel::selectedAssets() const
{
    std::vector<ImportedAsset*> found;
    for (const ProjectFolder& folder : m_ctx.library()->folders())
        collectSelected(folder, found);
    return found;
}

void PartsPanel::collectSelected(const ProjectFolder& folder, std::vector<ImportedAsset*>& found) const
{
    for (const auto& asset : folder.importedAssets)
        if (m_selectedAssets.count(asset->fileLocation) > 0) found.push_back(asset.get());

    for (const ProjectFolder& sub : folder.folders)
        collectSelected(sub, found);
}

void PartsPanel::renderProperties()
{
    if (m_selectedAssets.size() == 0 || m_selectedAssets.size() > 1)
    {
        ImGui::TextDisabled("Select a file to view properties.");
        return;
    }
    if (m_selectedAssets.size() == 1)
    {
        const std::vector<ImportedAsset*> found = selectedAssets();
        if (found.empty())
        {
            ImGui::TextDisabled("Selection no longer valid.");
            return;
        }

        domain::v1::ImportedAsset& asset = *found.front();

        sectionHeader("Asset Properties");

        // Editable name
        {
            char buf[256] = {};
            std::snprintf(buf, sizeof(buf), "%s", asset.name.c_str());
            if (ImGui::InputText("Name##n", buf, sizeof(buf)))
                asset.name = buf;
        }

        // Quantity — writes back to asset directly
        ImGui::InputInt("Quantity##q", &asset.quantity);
        if (asset.quantity < 1) asset.quantity = 1;

        // Accent flag
        ImGui::Checkbox("Accent [A]##a", &asset.isAccent);

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        // Read-only info
        readOnlyRow("Label", asset.label);
        readOnlyRow("File", asset.fileName);
        readOnlyRow("Location", asset.fileLocation);
        if (!asset.description.empty())
            readOnlyRow("Notes", asset.description);
    }
}

void PartsPanel::renderPreview()
{
    // Use the child window's inner size — guaranteed non-zero since
    // we're inside BeginChild("##slicer_preview")
    ImVec2 avail = ImGui::GetContentRegionAvail();
    uint32_t w = (uint32_t)std::max(4.0f, avail.x);
    uint32_t h = (uint32_t)std::max(4.0f, avail.y);

    // Tick auto-rotation
    m_preview.paused = ImGui::IsWindowHovered();
    m_preview.tick(ImGui::GetIO().DeltaTime);

    if (m_preview.isLoaded())
    {
        m_preview.render(w, h);
        void* tex = m_preview.getTexture();
        if (tex)
        {
            ImGui::Image((ImTextureID)(intptr_t)tex,
                ImVec2((float)w, (float)h),
                ImVec2(0, 1), ImVec2(1, 0)); // flip UV Y
        }
        else
        {
            ImGui::TextColored(ImVec4(1, 0, 0, 1), "No texture.");
        }
    }
    else
    {
        ImGui::TextDisabled("Select an asset to preview.");
    }
}
