#pragma once

#include "rootstock/ui/IGuiHost.h"
#include "adapters/ui/plugins/ApplicationUiPlugin/ApplicationContext.h"
#include "adapters/ui/plugins/ApplicationUiPlugin/StlPreviewRenderer.h"
#include "adapters/ui/plugins/ApplicationUiPlugin/WorkspaceActions.h"

#include <imgui.h>

#include <functional>
#include <string>
#include <unordered_set>
#include <vector>

// Plates, parts and the STL library (the source for dragging parts onto a
// plate). Floats over the left side of the 3D view, which shows through it.
// Toggled from the ribbon, and off until it is first opened. After that the
// host remembers whether it was open.
class PartsPanel
{
public:
    PartsPanel(ApplicationContext& ctx, WorkspaceActions& actions, IGuiHost& host)
        : m_ctx(ctx), m_actions(actions), m_host(host), m_open(host.wasWindowOpen(k_name, false)) {}

    void toggle() { setOpen(!m_open); }

    // How much of the left side of a view it takes up, 0 if it is not shown.
    float coveredWidth(ImVec2 viewSize) const;

    // Draws the panel in the current window, on top of what the window itself
    // draws.
    void render(ImVec2 viewTopLeft, ImVec2 viewSize);

private:
    // Only the name in imgui.ini. From when this was a window of its own.
    static constexpr const char* k_name = "Slicer";

    void setOpen(bool open);
    void renderHeader();
    void renderWidthHandle(ImVec2 topLeft, float height, float maxWidth);
    void renderSplitView();
    void renderTree();
    void renderProject(const domain::v1::Project& project);
    void renderProfile(const domain::v1::Project& project);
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
    IGuiHost& m_host;
    bool m_open;

    // By file path, because identical files in two folders share an asset Id.
    std::unordered_set<std::string> m_selectedAssets;
    std::string m_rangeStart;   // where a Shift+click range starts

    // What was clicked in the tree. Done once it is drawn, because it changes
    // the workspace.
    std::function<void()> m_pendingChange;

    // Only valid while the tree is being drawn.
    std::vector<const domain::v1::ImportedAsset*> m_shownAssets;   // top to bottom
    const domain::v1::ImportedAsset* m_clickedAsset = nullptr;

    float m_width = 340.0f;
    float m_treeHeight = 800.0f;
    float m_previewHeight = 180.0f;
    slicer::StlPreviewRenderer m_preview;
};
