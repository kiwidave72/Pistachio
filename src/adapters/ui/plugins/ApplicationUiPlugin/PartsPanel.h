#pragma once

#include "adapters/ui/plugins/ApplicationUiPlugin/ApplicationContext.h"
#include "adapters/ui/plugins/ApplicationUiPlugin/StlPreviewRenderer.h"

#include <string>
#include <unordered_set>

// Plates, parts and the STL library (the source for dragging parts onto a
// plate). Off by default; toggled from the ribbon.
class PartsPanel
{
public:
    explicit PartsPanel(ApplicationContext& ctx) : m_ctx(ctx) {}

    void toggle() { m_open = !m_open; }
    void render();

private:
    void renderSplitView();
    void renderTree();
    void renderBuildPlates(domain::v1::BuildPlate* plate);
    void renderFolder(const domain::v1::ProjectFolder& folder);
    void renderAsset(const domain::v1::ImportedAsset& asset);
    void renderProperties();
    void renderPreview();

    ApplicationContext& m_ctx;
    bool m_open = false;
    std::unordered_set<std::string> m_selectedAssets;

    float m_treeHeight = 800.0f;
    float m_previewHeight = 180.0f;
    slicer::StlPreviewRenderer m_preview;
};
