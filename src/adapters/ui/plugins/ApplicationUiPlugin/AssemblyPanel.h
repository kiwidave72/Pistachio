#pragma once

#include "adapters/ui/plugins/ApplicationUiPlugin/ApplicationContext.h"
#include "adapters/ui/plugins/ApplicationUiPlugin/AssemblyPictures.h"
#include "adapters/ui/plugins/ApplicationUiPlugin/BuildPlateViews.h"
#include "adapters/ui/plugins/ApplicationUiPlugin/FloatingPanel.h"
#include "adapters/ui/plugins/ApplicationUiPlugin/WorkspaceActions.h"

#include <imgui.h>

#include <functional>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

// Beside the assembly view: which printer it is, and a row of pictures for every place
// on it with the toolheads and mods that fit there. Pointing at a picture shows it on
// the printer, and a click keeps it. Under the view are the details.
class AssemblyPanel
{
public:
    // openRepositories shows where to add them.
    AssemblyPanel(ApplicationContext& ctx, BuildPlateViews& views, WorkspaceActions& actions, IGuiHost& host,
        std::function<void()> openRepositories)
        : m_ctx(ctx), m_views(views), m_actions(actions), m_openRepositories(std::move(openRepositories))
        , m_panel(host, "Assembly", "Hide this panel. Get it back with Views > Assembly Panel", 100000.0f /* as wide as it may be */, true) {}

    bool isOpen() const { return m_panel.isOpen(); }
    void toggle() { m_panel.setOpen(!m_panel.isOpen()); }

    // See FloatingPanel.
    float coveredWidth(float maxWidth, float height) const { return m_panel.coveredWidth(maxWidth, height); }
    // Of the space under the view, if the panel is shown.
    float detailsHeight(float height) const;
    void render(ImVec2 topLeft, float maxWidth, float height, ImVec2 detailsTopLeft, ImVec2 detailsSize);

private:
    void renderFile(const ports::Assembly& assembly);
    void renderPrinter(const ports::Assembly& assembly);
    void renderChoosePrinter(const ports::Assembly& assembly);
    void renderWork(const ports::Assembly& assembly);
    void renderSources(const ports::Assembly& assembly);

    // One picture in a row.
    struct Tile
    {
        ports::AssemblyPick pick;      // for the picture
        std::string name, note, tip;
        ImVec4 noteColor;
        bool isKept = false;
    };
    // The ways to connect one toolhead, by their places in Assembly::found.
    struct Toolhead
    {
        std::string name;
        std::vector<int> combinations;   // the best first
    };
    std::vector<Toolhead> toolheads(const ports::Assembly& assembly) const;
    std::string connectionName(const ports::ComponentCombination& combination) const;
    std::string modName(const ports::Assembly& assembly, int mod) const;
    ports::AssemblyPick pictureOfMod(const ports::Assembly& assembly, int mod) const;

    void renderRows(const ports::Assembly& assembly);
    void renderRow(const char* title, const std::vector<Tile>& tiles);
    void renderTile(const Tile& tile);
    void picture(const ports::AssemblyPick& pick, ImVec2 topLeft, ImVec2 size);
    void click(const Tile& tile);
    void followPointer();

    void renderDetails(const ports::Assembly& assembly, ImVec2 topLeft, ImVec2 size);
    void renderToolhead(const ports::Assembly& assembly, int combination, bool isLooking);
    void renderMod(const ports::Assembly& assembly, int mod, bool isLooking);
    void renderPlacing(const ports::Assembly& assembly, int index);
    void renderKept(const ports::Assembly& assembly);
    void renderReplaced(const ports::Assembly& assembly);
    void renderOthers(const ports::Assembly& assembly);
    void renderSelected(const ports::Assembly& assembly);

    ApplicationContext& m_ctx;
    BuildPlateViews& m_views;
    WorkspaceActions& m_actions;
    std::function<void()> m_openRepositories;
    FloatingPanel m_panel;
    bool m_isChoosing = false;   // another printer than the one that is open

    AssemblyPictures m_pictures;
    std::set<std::string> m_openRows;   // that show more than one line of pictures
    int m_foundVersion = 0;
    int m_lastMod = -1;                 // the one that was clicked last, or -1 for the toolhead
    std::optional<ports::AssemblyPick> m_hovered;    // in this frame
    std::optional<ports::AssemblyPick> m_pointed;    // for long enough to show it
    std::optional<ports::AssemblyPick> m_takenOff;   // and the pointer is still on it
    std::optional<ports::AssemblyPick> m_lastHovered;
    double m_hoveredSince = 0.0;
};
