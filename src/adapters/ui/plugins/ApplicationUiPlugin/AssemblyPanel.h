#pragma once

#include "adapters/ui/plugins/ApplicationUiPlugin/ApplicationContext.h"
#include "adapters/ui/plugins/ApplicationUiPlugin/BuildPlateViews.h"
#include "adapters/ui/plugins/ApplicationUiPlugin/FloatingPanel.h"
#include "adapters/ui/plugins/ApplicationUiPlugin/WorkspaceActions.h"

#include <imgui.h>

#include <functional>
#include <utility>

// On the left of the assembly view: which printer it is, and the toolheads and mods
// that fit on it. Clicking one shows it.
class AssemblyPanel
{
public:
    // openRepositories shows where to add them.
    AssemblyPanel(ApplicationContext& ctx, BuildPlateViews& views, WorkspaceActions& actions, IGuiHost& host,
        std::function<void()> openRepositories)
        : m_ctx(ctx), m_views(views), m_actions(actions), m_openRepositories(std::move(openRepositories))
        , m_panel(host, "Assembly", "Hide this panel. Get it back with Views > Assembly Panel", 340.0f, true) {}

    bool isOpen() const { return m_panel.isOpen(); }
    void toggle() { m_panel.setOpen(!m_panel.isOpen()); }

    // See FloatingPanel.
    float coveredWidth(float maxWidth, float height) const { return m_panel.coveredWidth(maxWidth, height); }
    void render(ImVec2 topLeft, float maxWidth, float height);

private:
    void renderFile(const ports::Assembly& assembly);
    void renderPrinter(const ports::Assembly& assembly);
    void renderChoosePrinter(const ports::Assembly& assembly);
    void renderWork(const ports::Assembly& assembly);
    void renderSources(const ports::Assembly& assembly);
    void renderCombinations(const ports::Assembly& assembly);
    void renderCombination(const ports::Assembly& assembly, int index);
    void renderMods(const ports::Assembly& assembly);
    void renderMod(const ports::Assembly& assembly, int index);
    void renderPlacing(const ports::Assembly& assembly, int index);
    void renderDetails(const ports::Assembly& assembly);
    void renderReplaced(const ports::Assembly& assembly);
    void renderOthers(const ports::Assembly& assembly);
    void renderSelected(const ports::Assembly& assembly);

    ApplicationContext& m_ctx;
    BuildPlateViews& m_views;
    WorkspaceActions& m_actions;
    std::function<void()> m_openRepositories;
    FloatingPanel m_panel;
    bool m_isChoosing = false;   // another printer than the one that is open
};
