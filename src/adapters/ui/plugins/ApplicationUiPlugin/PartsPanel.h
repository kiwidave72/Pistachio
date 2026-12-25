#pragma once

#include "adapters/ui/IGuiHost.h"
#include "adapters/ui/plugins/ApplicationUiPlugin/ApplicationContext.h"
#include "adapters/ui/plugins/ApplicationUiPlugin/StlPreviewRenderer.h"

#include <string>
#include <unordered_set>

// Plates, parts and the STL library (the source for dragging parts onto a
// plate). Toggled from the ribbon, and off until it is first opened. After that
// the host remembers whether it was open.
class PartsPanel
{
public:
    PartsPanel(ApplicationContext& ctx, IGuiHost& host)
        : m_ctx(ctx), m_host(host), m_open(host.wasWindowOpen(k_title, false)) {}

    void toggle() { m_open = !m_open; }
    void render();

private:
    static constexpr const char* k_title = "Slicer";

    void renderWindow();
    void renderSplitView();
    void renderTree();
    void renderBuildPlates(domain::v1::BuildPlate* plate);
    void renderFolder(const domain::v1::ProjectFolder& folder);
    void renderAsset(const domain::v1::ImportedAsset& asset);
    void renderProperties();
    void renderPreview();

    ApplicationContext& m_ctx;
    IGuiHost& m_host;
    bool m_open;
    std::unordered_set<std::string> m_selectedAssets;

    float m_treeHeight = 800.0f;
    float m_previewHeight = 180.0f;
    slicer::StlPreviewRenderer m_preview;
};
