#include "adapters/ui/plugins/ApplicationUiPlugin/PartsPanel.h"

#include "adapters/loaders/PartMeshLoader.h"
#include "domain/MeshPieces.h"
#include "domain/PlateFit.h"

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <system_error>
#include <utility>

namespace {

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

    // The arrow that opens a part, or the same room without one if nothing is in
    // it. The rest of the row comes after it. Returns whether the part is open.
    bool renderArrow(bool hasParts, bool startsOpen)
    {
        ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_NoTreePushOnOpen;
        if (startsOpen) flags |= ImGuiTreeNodeFlags_DefaultOpen;
        if (!hasParts) flags |= ImGuiTreeNodeFlags_Leaf;
        const bool isOpen = ImGui::TreeNodeEx("##nested", flags);
        ImGui::SameLine(0.0f, ImGui::GetStyle().ItemSpacing.x * 2.0f);   // see renderBuildPlates()
        return isOpen && hasParts;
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

    template<typename Visit>
    void forEachPlate(const domain::v1::WorkspaceStore& workspace, Visit visit)
    {
        workspace.read([&](const domain::v1::Workspace& ws)
            {
                for (const auto* project : ws.projects)
                {
                    if (!project) continue;
                    for (const auto* plate : project->buildPlates)
                        if (plate) visit(*plate);
                }
            });
    }

    // Null if there is none. Only use the pointers briefly, see INavigation.
    const domain::v1::BuildPlate* findPlate(const domain::v1::WorkspaceStore& workspace, const std::string& id)
    {
        const domain::v1::BuildPlate* found = nullptr;
        forEachPlate(workspace, [&](const domain::v1::BuildPlate& plate) { if (plate.Id == id) found = &plate; });
        return found;
    }

    // The part and the plate it is on.
    std::pair<const domain::v1::ModelInstance*, const domain::v1::BuildPlate*> findPart(
        const domain::v1::WorkspaceStore& workspace, const std::string& id)
    {
        std::pair<const domain::v1::ModelInstance*, const domain::v1::BuildPlate*> found{ nullptr, nullptr };
        forEachPlate(workspace, [&](const domain::v1::BuildPlate& plate)
            {
                for (const auto& instance : plate.modelInstances)
                    if (instance && instance->id == id) found = { instance.get(), &plate };
            });
        return found;
    }

} // namespace

void PartsPanel::render(ImVec2 topLeft, float maxWidth, float height)
{
    // Those that ended in the last frame. Not sooner, because the click that ends
    // one can be on the part or its handles, and has to find them in their place.
    finishEdits();

    // Set again by the text box that is still in use.
    if (m_rename) m_rename->isTyping = false;
    if (m_placing) m_placing->isTyping = false;

    if (!m_panel.begin(topLeft, maxWidth, height, "Parts")) return;
    renderSplitView();
    m_panel.end();
}

// Tree on top, then properties, then the preview. The tree gets the height that
// the other two leave, and they get smaller in a low window.
void PartsPanel::renderSplitView()
{
    const float splitterH = 6.0f;
    const float minTree = 140.0f;
    const float minProps = 60.0f;
    const float minPreview = 60.0f;

    // Not in the tree's own window, so that it stays in place when that scrolls.
    renderSearch();

    const float avail = ImGui::GetContentRegionAvail().y - splitterH * 2;
    const float propsHeight = std::max(minProps, std::min(m_propsHeight, avail - minTree - minPreview));
    const float previewHeight = std::max(minPreview, std::min(m_previewHeight, avail - minTree - propsHeight));
    const float treeHeight = std::max(1.0f, avail - propsHeight - previewHeight);

    // ---- Tree ----
    ImGui::BeginChild("##slicer_tree", ImVec2(0, treeHeight), true,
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
        if (delta != 0.0f && treeHeight + delta >= minTree && propsHeight - delta >= minProps)
        {
            m_propsHeight = propsHeight - delta;
            m_previewHeight = previewHeight;
        }
    }
    if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);

    // ---- Properties ----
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
        if (delta != 0.0f && propsHeight + delta >= minProps && previewHeight - delta >= minPreview)
        {
            m_propsHeight = propsHeight + delta;
            m_previewHeight = previewHeight - delta;
        }
    }
    if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);

    // ---- Preview ----
    ImGui::BeginChild("##slicer_preview", ImVec2(0, previewHeight), false);
    renderPreview();
    ImGui::EndChild();
}

void PartsPanel::renderSearch()
{
    auto [found, anyVisible] = foundParts();
    if (m_search.renderBox(found.empty() ? std::nullopt : std::optional<bool>(anyVisible)))
        m_pendingChange = [this, parts = std::move(found), visible = !anyVisible]()
            { m_actions.setPartsVisible(parts, visible); };
}

std::pair<std::vector<ports::PartChoice>, bool> PartsPanel::foundParts()
{
    std::vector<ports::PartChoice> found;
    bool anyVisible = false;
    if (!m_search.isActive()) return { found, anyVisible };

    forEachPlate(*m_ctx.workspace, [&](const domain::v1::BuildPlate& plate)
        {
            for (const auto& instance : plate.modelInstances)
            {
                if (!instance) continue;
                ports::PartChoice choice{ instance->id, m_search.matches(instance->name) };
                const auto model = m_ctx.modelCache->getModel(instance->modelHash);
                if (const auto* finds = model ? m_search.nestedFinds(model->mesh) : nullptr)
                    choice.nestedParts = finds->found;
                if (!choice.isWhole && choice.nestedParts.empty()) continue;

                anyVisible = anyVisible || (choice.isWhole && instance->visible)
                    || std::any_of(choice.nestedParts.begin(), choice.nestedParts.end(),
                        [&](int nested) { return instance->hiddenParts.count(nested) == 0; });
                found.push_back(std::move(choice));
            }
        });
    return { std::move(found), anyVisible };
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

    // Every search has its own IDs, so it starts with everything open, and the tree
    // is as the user left it afterwards.
    const bool isSearching = m_search.isActive();
    ImGui::PushID(isSearching ? m_search.text().c_str() : "");
    bool isFound = false;

    for (const auto* project : projects)
    {
        if (isSearching && !m_search.finds(*project, *m_ctx.modelCache)) continue;
        renderProject(*project);
        isFound = true;
    }

    if (!isSearching)
    {
        if (ImGui::SmallButton("+ New project")) m_pendingChange = [this]() { m_actions.addProject(); };
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Add a project with its own printer, toolheads and print profile");
        ImGui::Spacing();
    }

    // The scanned STL library is shared by all projects.
    m_shownAssets.clear();
    m_clickedAsset = nullptr;
    for (auto& folder : m_ctx.library()->folders())
    {
        if (isSearching && !m_search.finds(folder)) continue;
        renderFolder(folder);
        isFound = true;
    }
    if (isSearching && !isFound) ImGui::TextDisabled("No parts found.");
    ImGui::PopID();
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
        const bool platesOpen = ImGui::TreeNodeEx("##Build_plates", flags | ImGuiTreeNodeFlags_SpanAvailWidth);
        ImGui::SameLine();
        ImGui::TextUnformatted("Build Plates");
        if (platesOpen)
        {
            for (const auto* plate : project.buildPlates)
                if (plate && (!m_search.isActive() || m_search.finds(*plate, *m_ctx.modelCache)))
                    renderBuildPlates(project, *plate);
            ImGui::TreePop();
        }
        ImGui::TreePop();
    }
    ImGui::PopID();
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
    const auto& selection = m_ctx.navigation().selection();

    const domain::v1::ModelInstance* toggled = nullptr;

    // Past the plate's arrow. The part has room for its own arrow before its tickbox.
    const float indent = ImGui::GetStyle().IndentSpacing;
    ImGui::Indent(indent);
    for (auto& instance : plate.modelInstances)
    {
        if (!instance) continue;
        if (m_search.isActive() && !m_search.finds(*instance, *m_ctx.modelCache)) continue;

        ImGui::PushID(instance->id.c_str());

        const auto model = m_ctx.modelCache->getModel(instance->modelHash);
        const auto mesh = model ? model->mesh : nullptr;
        const PartSearch::NestedFinds* finds = m_search.isActive() ? m_search.nestedFinds(mesh) : nullptr;
        const bool hasParts = m_search.isActive() ? finds != nullptr : mesh && !mesh->parts.empty();
        const bool isOpen = renderArrow(hasParts, m_search.isActive());

        if (renderVisibleTickbox(instance->visible,
            "Hide this part and leave it out of slicing", "Show this part and slice it")) toggled = instance.get();
        ImGui::SameLine();

        const std::string partLabel = (instance->name.empty() ? std::string("Part") : instance->name) + "###part";
        const bool isShown = plate.visible && instance->visible;
        ImGui::PushStyleColor(ImGuiCol_Text,
            ImGui::GetStyleColorVec4(isShown ? ImGuiCol_Text : ImGuiCol_TextDisabled));
        if (ImGui::Selectable(partLabel.c_str(), selection.isSelected(instance->id)))
            selectPart(project, plate, instance->id);
        ImGui::PopStyleColor();
        if (mesh && !mesh->parts.empty()) renderExtractMenu(*instance, *mesh, ports::IPartFileCache::k_wholeObject);

        if (isOpen)
            renderNestedParts(project, plate, *instance, *mesh, finds ? &finds->shown : nullptr, 0, static_cast<int>(mesh->parts.size()), isShown);
        ImGui::PopID();
    }
    ImGui::Unindent(indent);

    return toggled;
}

void PartsPanel::selectPart(const domain::v1::Project& project, const domain::v1::BuildPlate& plate, const std::string& id)
{
    goToPlate(project, plate);

    auto& selection = m_ctx.navigation().selection();
    if (ImGui::GetIO().KeyCtrl) selection.toggle(id);
    else                        selection.select(id, false);
}

void PartsPanel::renderNestedParts(const domain::v1::Project& project, const domain::v1::BuildPlate& plate,
    const domain::v1::ModelInstance& instance, const domain::v1::Mesh& mesh, const std::vector<bool>* finds,
    int first, int end, bool isShown)
{
    const auto extracted = m_ctx.partFiles()->extractedParts(instance.modelHash);
    const auto& selection = m_ctx.navigation().selection();
    const float indent = ImGui::GetStyle().IndentSpacing;
    ImGui::Indent(indent);
    for (int i = first; i < end; i += mesh.parts[i].nested + 1)
    {
        if (finds && !(*finds)[i]) continue;

        const domain::v1::MeshPart& part = mesh.parts[i];
        ImGui::PushID(i);

        const int partsEnd = i + 1 + part.nested;
        const bool hasParts = finds
            ? std::find(finds->begin() + i + 1, finds->begin() + partsEnd, true) != finds->begin() + partsEnd
            : part.nested > 0;
        const bool isOpen = renderArrow(hasParts, finds != nullptr);

        const bool isVisible = instance.hiddenParts.count(i) == 0;
        if (renderVisibleTickbox(isVisible, "Hide this part and leave it out of slicing", "Show this part and slice it"))
            m_pendingChange = [this, id = instance.id, i, isVisible]()
                { m_actions.setNestedPartVisible(id, i, !isVisible); };
        ImGui::SameLine();

        // Any other part moves with the whole object, so that is what gets selected.
        const bool isComponent = extracted->count(i) > 0 || instance.movedParts.count(i) > 0;
        const std::string id = isComponent ? domain::v1::componentId(instance.id, i) : instance.id;
        const std::string label = part.name + (isComponent ? " (Component)###part" : "###part");
        const bool isPartShown = isShown && isVisible;
        ImGui::PushStyleColor(ImGuiCol_Text,
            ImGui::GetStyleColorVec4(isPartShown ? ImGuiCol_Text : ImGuiCol_TextDisabled));
        if (ImGui::Selectable(label.c_str(), isComponent && selection.isSelected(id))) selectPart(project, plate, id);
        ImGui::PopStyleColor();
        renderExtractMenu(instance, mesh, i);

        if (isOpen) renderNestedParts(project, plate, instance, mesh, finds, i + 1, partsEnd, isPartShown);
        ImGui::PopID();
    }
    ImGui::Unindent(indent);
}

void PartsPanel::renderExtractMenu(const domain::v1::ModelInstance& instance, const domain::v1::Mesh& mesh, int nestedPart)
{
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f, 8.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.0f, 6.0f));
    if (ImGui::BeginPopupContextItem("##extract"))
    {
        const auto item = [&](const char* label, const char* tip, ports::ExtractAs as)
            {
                if (ImGui::MenuItem(label))
                    m_pendingChange = [this, hash = instance.modelHash, nestedPart, as]() { m_actions.extractParts(hash, nestedPart, as); };
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tip);
            };
        const bool isWhole = nestedPart == ports::IPartFileCache::k_wholeObject;
        if (isWhole || mesh.parts[nestedPart].nested > 0)
            item("Extract the parts in it", "Save each of them as a file of its own in the file cache.\nThen each can be selected and moved as a component", ports::ExtractAs::SeparateFiles);
        if (!isWhole)
            item("Extract this part", "Save it with everything in it as one file in the file cache.\nThen it can be selected and moved as a component", ports::ExtractAs::OneFile);
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar(2);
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
            if (!m_search.isActive() || m_search.matches(asset->name)) renderAsset(*asset);

        for (auto& sub : folder.folders)
            if (!m_search.isActive() || m_search.finds(sub)) renderFolder(sub);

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
    // So that the properties are those of what was clicked last.
    m_ctx.navigation().selection().clear();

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

    // The window waits for the preview, so not for a big STEP file.
    constexpr std::uintmax_t k_biggestStepPreview = 5'000'000;   // bytes
    std::error_code error;
    if (adapters::isStepFile(asset.fileLocation) && !m_ctx.modelCache->getMesh(asset.fileLocation)
        && std::filesystem::file_size(asset.fileLocation, error) > k_biggestStepPreview)
    {
        m_preview.clear();
        return;
    }
    if (const auto mesh = adapters::loadPartMesh(asset.fileLocation, asset.Id, *m_ctx.modelCache, m_ctx.app.services()))
        m_preview.loadMesh(mesh);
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
    const auto& selected = m_ctx.navigation().selection().selectedIds();
    if (selected.empty())
        renderAssetProperties();
    else if (selected.size() == 1)
        renderPartProperties(*selected.begin());
    else
        ImGui::TextDisabled("%d parts selected. Select one to view\nits properties.", (int)selected.size());
}

void PartsPanel::finishEdits()
{
    finishRename();
    finishPlacing();
}

void PartsPanel::renderPartProperties(const std::string& instanceId)
{
    // During a drag, the part is not yet where the workspace says.
    std::optional<ports::PartMove> dragged;
    for (const ports::PartMove& move : m_views.dragMoves())
        if (move.instanceId == instanceId) dragged = move;

    const auto [objectId, component] = domain::v1::splitComponentId(instanceId);
    const auto [part, plate] = findPart(*m_ctx.workspace, objectId);
    const auto model = part ? m_ctx.modelCache->getModel(part->modelHash) : nullptr;
    if (!part || (component >= 0 && (!model || !model->mesh || component >= static_cast<int>(model->mesh->parts.size()))))
    {
        ImGui::TextDisabled("Selection no longer valid.");
        return;
    }

    sectionHeader(component < 0 ? "Part Properties" : "Component Properties");
    if (component < 0)
    {
        renderPartName(*part);
    }
    else   // its name is from the file
    {
        readOnlyRow("Name", model->mesh->parts[component].name);
        readOnlyRow("In", part->name);
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    const auto* shownPlate = dragged ? findPlate(*m_ctx.workspace, dragged->buildPlateId) : plate;
    if (shownPlate)
        readOnlyRow("Plate", shownPlate->name.empty() ? std::string("Build Plate") : shownPlate->name);

    glm::vec3 position = partPosition(*part, component);
    if (dragged) position = glm::vec3(dragged->position, position.z);

    const auto bounds = partBounds(*part, component, position);
    if (!bounds)
    {
        ImGui::TextDisabled("The model of this part was not found.");
        return;
    }

    char text[96];
    const glm::vec3 center = bounds->center();
    ImGui::TextDisabled("Location");
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("The middle of the part, from the front left corner of the plate (the X, Y, Z arrows)");
    ImGui::Indent();
    renderPartLocation(instanceId, 0, center.x);
    renderPartLocation(instanceId, 1, center.y);
    ImGui::Unindent();
    ImGui::Spacing();

    const glm::vec3 size = bounds->size();
    std::snprintf(text, sizeof(text), "%.1f x %.1f x %.1f mm", size.x, size.y, size.z);
    readOnlyRow("Size", text);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("The box around the part, along the X, Y and Z of the plate");
}

void PartsPanel::renderPartName(const domain::v1::ModelInstance& instance)
{
    const bool isRenamed = m_rename && m_rename->instanceId == instance.id;

    char buf[256] = {};
    std::snprintf(buf, sizeof(buf), "%s", (isRenamed ? m_rename->name : instance.name).c_str());

    ImGui::PushID(instance.id.c_str());
    if (ImGui::InputText("Name##part", buf, sizeof(buf)))
        m_rename = Rename{ instance.id, buf };
    if (m_rename && m_rename->instanceId == instance.id) m_rename->isTyping = ImGui::IsItemActive();
    ImGui::PopID();
}

void PartsPanel::renderPartLocation(const std::string& instanceId, int axis, float center)
{
    const auto isThis = [&]() { return m_placing && m_placing->instanceId == instanceId && m_placing->axis == axis; };
    float value = isThis() ? m_placing->center : center;

    ImGui::PushID(instanceId.c_str());
    ImGui::PushID(axis);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(axis == 0 ? "X" : "Y");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(100.0f);
    if (ImGui::InputFloat("mm##location", &value, 0.0f, 0.0f, "%.2f"))
        m_placing = Placing{ instanceId, axis, value };
    if (isThis()) m_placing->isTyping = ImGui::IsItemActive();
    ImGui::PopID();
    ImGui::PopID();
}

void PartsPanel::finishPlacing()
{
    constexpr float smallestMove = 0.006f;   // mm, less is only the rounding of the text box
    constexpr float furthest = 10000.0f;     // mm

    if (!m_placing || m_placing->isTyping) return;

    const Placing placing = *std::exchange(m_placing, std::nullopt);
    const auto [objectId, component] = domain::v1::splitComponentId(placing.instanceId);
    const auto [part, plate] = findPart(*m_ctx.workspace, objectId);
    if (!part || !std::isfinite(placing.center)) return;
    const glm::vec3 now = partPosition(*part, component);
    const auto bounds = partBounds(*part, component, now);
    if (!bounds) return;

    const float distance = std::clamp(placing.center, -furthest, furthest) - bounds->center()[placing.axis];
    if (std::fabs(distance) < smallestMove) return;

    glm::vec2 position(now);
    position[placing.axis] += distance;
    m_actions.placePart({ placing.instanceId, plate->Id, position });
}

void PartsPanel::finishRename()
{
    if (!m_rename || m_rename->isTyping) return;

    const Rename rename = *std::exchange(m_rename, std::nullopt);
    const auto* part = findPart(*m_ctx.workspace, rename.instanceId).first;
    if (part && !rename.name.empty() && rename.name != part->name)
        m_actions.renamePart(rename.instanceId, rename.name);
}

glm::vec3 PartsPanel::partPosition(const domain::v1::ModelInstance& instance, int component) const
{
    glm::vec3 position = instance.transform.position;
    const auto model = m_ctx.modelCache->getModel(instance.modelHash);
    if (!model || !model->mesh) return position;

    const auto& parts = model->mesh->parts;
    for (int i = component; i >= 0 && i < static_cast<int>(parts.size()); i = parts[i].parent)
        if (const auto moved = instance.movedParts.find(i); moved != instance.movedParts.end())
            position += glm::vec3(moved->second, 0.0f);
    return position;
}

// Empty if the part has no mesh, because its file was not found.
std::optional<domain::v1::BoundingBox> PartsPanel::partBounds(const domain::v1::ModelInstance& instance,
    int component, const glm::vec3& position)
{
    const auto model = m_ctx.modelCache->getModel(instance.modelHash);
    if (!model || !model->mesh) return std::nullopt;

    const Transform& transform = instance.transform;
    if (m_measured.mesh.lock() != model->mesh || m_measured.rotation != transform.rotation
        || m_measured.scale != transform.scale || m_measured.component != component
        || m_measured.movedParts != instance.movedParts)
    {
        Transform atOrigin = transform;
        atOrigin.position = transform.position - partPosition(instance, component);
        m_measured = { model->mesh, transform.rotation, transform.scale, component, instance.movedParts,
            component < 0 && instance.movedParts.empty() ? domain::v1::boundsOnPlate(*model->mesh, atOrigin)
                : domain::v1::boundsWithMoved(*model->mesh, instance.movedParts, component, atOrigin) };
    }

    domain::v1::BoundingBox bounds = m_measured.bounds;
    bounds.min += position;
    bounds.max += position;
    return bounds;
}

void PartsPanel::renderAssetProperties()
{
    if (m_selectedAssets.size() == 0 || m_selectedAssets.size() > 1)
    {
        ImGui::TextDisabled("Select a part or a file to view\nits properties.");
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
