#pragma once

#include "adapters/ui/plugins/ApplicationUiPlugin/ApplicationContext.h"
#include "adapters/ui/plugins/ApplicationUiPlugin/BuildPlateViews.h"
#include "adapters/ui/plugins/ApplicationUiPlugin/FloatingPanel.h"
#include "adapters/ui/plugins/ApplicationUiPlugin/PartSearch.h"
#include "adapters/ui/plugins/ApplicationUiPlugin/StlPreviewRenderer.h"
#include "adapters/ui/plugins/ApplicationUiPlugin/WorkspaceActions.h"

#include <imgui.h>

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

// Plates, parts and the STL library (the source for dragging parts onto a
// plate). Toggled from the ribbon, and off until it is first opened.
class PartsPanel
{
public:
    PartsPanel(ApplicationContext& ctx, WorkspaceActions& actions, const BuildPlateViews& views, IGuiHost& host)
        : m_ctx(ctx), m_actions(actions), m_views(views)
        // The name is from when this was a window of its own.
        , m_panel(host, "Slicer", "Close, the Parts button opens it again", 340.0f, false) {}

    bool isOpen() const { return m_panel.isOpen(); }
    void toggle() { m_panel.setOpen(!m_panel.isOpen()); }

    // See FloatingPanel.
    float coveredWidth(float maxWidth, float height) const { return m_panel.coveredWidth(maxWidth, height); }
    void render(ImVec2 topLeft, float maxWidth, float height);

private:
    void renderSplitView();
    void renderSearch();
    // Everything on the plates with the text in its name, and whether any of it
    // has its tickbox on.
    std::pair<std::vector<ports::PartChoice>, bool> foundParts();
    void renderTree();
    void renderProject(const domain::v1::Project& project);
    void renderBuildPlates(const domain::v1::Project& project, const domain::v1::BuildPlate& plate);
    const domain::v1::ModelInstance* renderPlateParts(const domain::v1::Project& project,
        const domain::v1::BuildPlate& plate);
    // The parts from `first` up to `end` in the mesh of an instance, with those in them.
    // `finds` is from PartSearch, or null to show all of them.
    void renderNestedParts(const domain::v1::Project& project, const domain::v1::BuildPlate& plate,
        const domain::v1::ModelInstance& instance, const domain::v1::Mesh& mesh, const std::vector<bool>* finds,
        int first, int end, bool isShown);
    // The right mouse button on the row above it, of an object or a part nested in it.
    void renderExtractMenu(const domain::v1::ModelInstance& instance, const domain::v1::Mesh& mesh, int nestedPart);
    // By the id of an object or of a component.
    void selectPart(const domain::v1::Project& project, const domain::v1::BuildPlate& plate, const std::string& id);
    // Switching projects or plates clears the selection, so do that before
    // selecting a part.
    void goToPlate(const domain::v1::Project& project, const domain::v1::BuildPlate& plate);
    bool renderVisibleTickbox(bool visible, const char* hideTip, const char* showTip);
    void renderFolder(const domain::v1::ProjectFolder& folder);
    void renderAsset(const domain::v1::ImportedAsset& asset);
    void selectOnly(const domain::v1::ImportedAsset& asset);
    void handleAssetClick(const domain::v1::ImportedAsset& asset);
    std::vector<domain::v1::ImportedAsset*> selectedAssets() const;
    void collectSelected(const domain::v1::ProjectFolder& folder,
        std::vector<domain::v1::ImportedAsset*>& found) const;
    // Of the selected part on a plate, or else of the selected file.
    void renderProperties();
    void renderAssetProperties();
    void renderPartProperties(const std::string& instanceId);
    void renderPartName(const domain::v1::ModelInstance& instance);
    // axis is 0 for X and 1 for Y, center is the middle of the part on it.
    void renderPartLocation(const std::string& instanceId, int axis, float center);
    // Change the part once its name or location is no longer being typed.
    void finishEdits();
    void finishRename();
    void finishPlacing();
    std::optional<domain::v1::BoundingBox> partBounds(const domain::v1::ModelInstance& instance,
        int component, const glm::vec3& position);
    // Where a component is, for which its object would be there without moving the
    // component. Of the object itself for -1.
    glm::vec3 partPosition(const domain::v1::ModelInstance& instance, int component) const;
    void renderPreview();

    ApplicationContext& m_ctx;
    WorkspaceActions& m_actions;
    const BuildPlateViews& m_views;
    FloatingPanel m_panel;
    PartSearch m_search;

    // By file path, because identical files in two folders share an asset Id.
    std::unordered_set<std::string> m_selectedAssets;
    std::string m_rangeStart;   // where a Shift+click range starts

    // What was clicked in the tree. Done once it is drawn, because it changes
    // the workspace.
    std::function<void()> m_pendingChange;

    // Only valid while the tree is being drawn.
    std::vector<const domain::v1::ImportedAsset*> m_shownAssets;   // top to bottom
    const domain::v1::ImportedAsset* m_clickedAsset = nullptr;

    // What is being typed. Kept apart from the text boxes, because a click on
    // another part takes those away before they could hand over their text.
    struct Rename
    {
        std::string instanceId;
        std::string name;
        bool isTyping = false;
    };
    std::optional<Rename> m_rename;
    struct Placing
    {
        std::string instanceId;
        int axis = 0;
        float center = 0.0f;
        bool isTyping = false;
    };
    std::optional<Placing> m_placing;

    // The box around the part whose properties are shown, as if partPosition() was at
    // 0, 0, 0. Kept, because measuring goes through all vertices.
    struct MeasuredPart
    {
        std::weak_ptr<domain::v1::Mesh> mesh;
        glm::vec3 rotation{ 0.0f };
        glm::vec3 scale{ 0.0f };
        int component = -1;
        std::map<int, glm::vec2> movedParts;
        domain::v1::BoundingBox bounds;
    };
    MeasuredPart m_measured;

    // As set with the two bars between the sections.
    float m_propsHeight = 235.0f;   // fits the properties of a part
    float m_previewHeight = 180.0f;
    slicer::StlPreviewRenderer m_preview;
};
