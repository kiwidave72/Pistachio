#pragma once

#include "rootstock/ui/IGuiHost.h"
#include "adapters/ui/plugins/ApplicationUiPlugin/ApplicationContext.h"
#include "adapters/ui/plugins/ApplicationUiPlugin/StlPreviewRenderer.h"
#include "adapters/ui/plugins/ApplicationUiPlugin/WorkspaceActions.h"

#include <string>
#include <unordered_set>
#include <vector>

// Plates, parts and the STL library (the source for dragging parts onto a
// plate). Toggled from the ribbon, and off until it is first opened. After that
// the host remembers whether it was open.
class PartsPanel
{
public:
    PartsPanel(ApplicationContext& ctx, WorkspaceActions& actions, IGuiHost& host)
        : m_ctx(ctx), m_actions(actions), m_host(host), m_open(host.wasWindowOpen(k_title, false)) {}

    void toggle() { m_open = !m_open; }
    void render();

private:
    static constexpr const char* k_title = "Slicer";

    void renderWindow();
    void renderSplitView();
    void renderTree();
    void renderBuildPlates(domain::v1::BuildPlate* plate);
    const domain::v1::ModelInstance* renderPlateParts(const domain::v1::BuildPlate& plate);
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

    // Only valid while the tree is being drawn.
    std::vector<const domain::v1::ImportedAsset*> m_shownAssets;   // top to bottom
    const domain::v1::ImportedAsset* m_clickedAsset = nullptr;

    float m_treeHeight = 800.0f;
    float m_previewHeight = 180.0f;
    slicer::StlPreviewRenderer m_preview;
};
