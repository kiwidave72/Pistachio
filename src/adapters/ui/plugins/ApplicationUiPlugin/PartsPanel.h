#pragma once

#include "adapters/ui/plugins/ApplicationUiPlugin/ApplicationContext.h"
#include "adapters/ui/plugins/ApplicationUiPlugin/FloatingPanel.h"
#include "adapters/ui/plugins/ApplicationUiPlugin/StlPreviewRenderer.h"
#include "adapters/ui/plugins/ApplicationUiPlugin/WorkspaceActions.h"

#include <imgui.h>

#include <functional>
#include <string>
#include <unordered_set>
#include <vector>

// Plates, parts and the STL library (the source for dragging parts onto a
// plate). Toggled from the ribbon, and off until it is first opened.
class PartsPanel
{
public:
    PartsPanel(ApplicationContext& ctx, WorkspaceActions& actions, IGuiHost& host)
        : m_ctx(ctx), m_actions(actions)
        // The name is from when this was a window of its own.
        , m_panel(host, "Slicer", "Close, the Parts button opens it again", 340.0f, false) {}

    bool isOpen() const { return m_panel.isOpen(); }
    void toggle() { m_panel.setOpen(!m_panel.isOpen()); }

    // See FloatingPanel.
    float coveredWidth(float maxWidth, float height) const { return m_panel.coveredWidth(maxWidth, height); }
    void render(ImVec2 topLeft, float maxWidth, float height);

private:
    void renderSplitView();
    void renderTree();
    void renderProject(const domain::v1::Project& project);
    void renderBuildPlates(const domain::v1::Project& project, const domain::v1::BuildPlate& plate);
    const domain::v1::ModelInstance* renderPlateParts(const domain::v1::Project& project,
        const domain::v1::BuildPlate& plate);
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
    void renderProperties();
    void renderPreview();

    ApplicationContext& m_ctx;
    WorkspaceActions& m_actions;
    FloatingPanel m_panel;

    // By file path, because identical files in two folders share an asset Id.
    std::unordered_set<std::string> m_selectedAssets;
    std::string m_rangeStart;   // where a Shift+click range starts

    // What was clicked in the tree. Done once it is drawn, because it changes
    // the workspace.
    std::function<void()> m_pendingChange;

    // Only valid while the tree is being drawn.
    std::vector<const domain::v1::ImportedAsset*> m_shownAssets;   // top to bottom
    const domain::v1::ImportedAsset* m_clickedAsset = nullptr;

    float m_treeHeight = 800.0f;
    float m_previewHeight = 180.0f;
    slicer::StlPreviewRenderer m_preview;
};
