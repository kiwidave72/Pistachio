#include "rootstock/ui/ContributionRegistry.h"
#include "rootstock/ui/IconsFontAwesomeRegular.h"
#include "adapters/loaders/PartMeshLoader.h"
#include "adapters/ui/plugins/ApplicationUiPlugin/ApplicationContext.h"
#include "adapters/ui/plugins/ApplicationUiPlugin/AssemblyPanel.h"
#include "adapters/ui/plugins/ApplicationUiPlugin/BuildPlateViewport.h"
#include "adapters/ui/plugins/ApplicationUiPlugin/BuildPlateViews.h"
#include "adapters/ui/plugins/ApplicationUiPlugin/DistributePartsDialog.h"
#include "adapters/ui/plugins/ApplicationUiPlugin/PartsPanel.h"
#include "adapters/ui/plugins/ApplicationUiPlugin/PlateCycler.h"
#include "adapters/ui/plugins/ApplicationUiPlugin/ProfilePanel.h"
#include "adapters/ui/plugins/ApplicationUiPlugin/RepositoriesTab.h"
#include "adapters/ui/plugins/ApplicationUiPlugin/StartupSplash.h"
#include "adapters/ui/plugins/ApplicationUiPlugin/WorkspaceActions.h"
#include "rootstock/ui/UiModuleApi.h"
#include "core/PathEncoding.h"
#include "rootstock/ui/Contributions.h"
#include "rootstock/core/EventSubscriptions.h"
#include "rootstock/core/ITaskProgressReporter.h"

#include <GLFW/glfw3.h>
#include <imgui.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

// -----------------------------------------------------------------------
// ApplicationUiPlugin (pistachio_application_ui)
//
// The UI for what ApplicationPlugin provides: 3D views, panels, menus and
// the splash screen. ImGui and OpenGL are allowed here. Business logic
// belongs in ApplicationPlugin, reached through the service registry.
//
// This file creates the parts of the UI and connects them to the menus, the
// ribbon and events. Each part has its own file.
// -----------------------------------------------------------------------

namespace {

    // The parts refer to each other, so the order matters.
    struct Ui
    {
        Ui(core::IApplication& app, adapters::ContributionRegistry* registry, GLFWwindow* window, IGuiHost& host)
            : ctx(app)
            , views(ctx)
            , actions(ctx, views, splash, window)
            , parts(ctx, actions, views, host)
            , profile(ctx, actions, host)
            , assembly(ctx, views, actions, host,
                [this]() { splash.open(StartupSplash::Tab::Repositories); })
            , viewport(ctx, views, actions, parts, profile, assembly, registry, host)
            , cycler(ctx, views)
            , repositories(ctx, [this]() { return actions.browseFolder(L"Choose a Folder"); })
        {
        }

        ApplicationContext ctx;
        StartupSplash splash;
        DistributePartsDialog distributeDialog;
        BuildPlateViews views;
        WorkspaceActions actions;
        PartsPanel parts;
        ProfilePanel profile;
        AssemblyPanel assembly;
        BuildPlateViewport viewport;
        PlateCycler cycler;
        RepositoriesTab repositories;
    };

}

class ApplicationUiPlugin final : public IUiModule
{
public:
    void onLoad(UiHostServices& svc) override
    {
        printf("[ApplicationUi] onLoad\n");

        if (!ApplicationContext(*svc.application).isComplete())
        {
            printf("[ApplicationUi] pistachio_application is not loaded, nothing to show\n");
            return;
        }

        m_registry = static_cast<adapters::ContributionRegistry*>(svc.registry);
        m_taskReporter = svc.application->services().resolve<ports::ITaskProgressReporter>();
        m_ui = std::make_unique<Ui>(*svc.application, m_registry, static_cast<GLFWwindow*>(svc.window), *svc.guiHost);
        auto& ctx = m_ui->ctx;

        // Keeps what is open if this plugin is reloaded.
        bool isEmpty = false;
        ctx.workspace->read([&](const domain::v1::Workspace& ws) { isEmpty = ws.projects.empty(); });
        if (isEmpty) ctx.workspaces()->createNew(*ctx.workspace);

        subscribe();
        if (m_registry)
        {
            addMenus();
            addRibbon();
            addDropTargets();
        }

        ctx.library()->scan();
        ctx.repositories()->start();
        m_ui->splash.open();

        printf("[ApplicationUi] onLoad done\n");
    }

    void onUnload(UiHostServices& svc) override
    {
        printf("[ApplicationUi] onUnload\n");
        svc.guiHost->setDocumentName("");
        m_subscriptions.clear();
        if (m_registry) m_registry->removeAllContributions(k_pluginId);
        m_registry = nullptr;
        m_ui.reset();
    }

    void render(UiHostServices& svc) override
    {
        if (!m_ui) return;
        showFileName(*svc.guiHost);

        using Clock = std::chrono::high_resolution_clock;
        const auto renderStart = Clock::now();

        if (m_taskReporter) m_taskReporter->display();
        const auto afterTaskRunner = Clock::now();

        const bool isModalOpen = m_ui->splash.isOpen() || m_ui->distributeDialog.isOpen();
        m_ui->viewport.render(!isModalOpen);
        if (!isModalOpen) m_ui->cycler.update();
        if (!isModalOpen) handleShortcuts();
        renderSplash();
        m_ui->distributeDialog.render(
            [this](const std::vector<std::string>& paths, const DistributePartsDialog::Choice& choice)
            { m_ui->actions.distributeParts(paths, choice); });

        const auto renderEnd = Clock::now();
        if (++m_frameCount % 30 == 0)
        {
            auto ms = [](auto a, auto b) { return std::chrono::duration<double, std::milli>(b - a).count(); };
            printf("[perf] TOTAL=%.2fms | taskRunnerUI=%.2fms | buildPlatePanel=%.2fms\n",
                ms(renderStart, renderEnd), ms(renderStart, afterTaskRunner), ms(afterTaskRunner, renderEnd));
        }
    }

private:
    static constexpr const char* k_pluginId = "pistachio.application_ui";

    // In the title bar. Load, save, new, undo and redo can all change it.
    void showFileName(IGuiHost& host) const
    {
        std::string filePath;
        m_ui->ctx.workspace->read([&](const domain::v1::Workspace& ws) { filePath = ws.filePath; });
        host.setDocumentName(std::filesystem::u8path(filePath).filename().u8string().c_str());
    }

    void subscribe()
    {
        auto& bus = *m_ui->ctx.eventBus;

        m_subscriptions.add(bus, "viewcontroler.setactive.toolpath_ribbon",
            [this](const std::string&) { m_ui->views.showToolpath(); });

        // The views are needed whether or not the scan found anything: without
        // them Load, Arrange and the viewport have nothing to draw into.
        m_subscriptions.add(bus, ports::k_stlLibraryScanFinished, [this](const std::string&)
            {
                if (m_ui->views.ready()) return;
                m_ui->views.create();
                m_ui->views.refresh();
                m_ui->views.showPlateNow(m_ui->ctx.navigation().currentBuildPlate());
            });

        // Undo, redo and load replace the plates the views hold raw pointers to.
        m_subscriptions.add(bus, ports::k_workspaceHistoryChanged,
            [this](const std::string&) { m_ui->views.refresh(); });
    }

    void addMenus()
    {
        auto* file = m_registry->contributeMenu(k_pluginId, "File", 100);
        // Like the splash screen, not until the startup library scan has finished.
        file->addItem("new_workspace", "New Workspace", 0, [this]() { m_ui->actions.newWorkspace(); },
            {}, nullptr, [this]() { return m_ui->views.ready(); });
        file->addSubMenu(
            "recent_workspaces", "Recent Files", 10,
            [this](ports::MenuContribution& menu) { m_ui->actions.populateRecentMenu(menu); },
            nullptr,
            [this]() { return m_ui->views.ready() && !m_ui->ctx.recentWorkspaces()->paths().empty(); });

        file->addItem("repositories", "Repositories...", 20,
            [this]() { m_ui->splash.open(StartupSplash::Tab::Repositories); });

        file->addSeparator(25);
        file->addItem("open_assembly", "Open Assembly...", 30, [this]() { m_ui->actions.openAssemblyDialog(); },
            {}, nullptr, [this]() { return m_ui->views.ready(); });
        file->addItem("save_assembly", "Save Assembly As...", 31, [this]() { m_ui->actions.saveAssembly(true); },
            {}, nullptr, [this]() { return m_ui->views.isAssemblyActive() && !m_ui->ctx.assembly()->assembly().files.empty(); });

        auto* views = m_registry->contributeMenu(k_pluginId, "Views", 200);
        const auto isReady = [this]() { return m_ui->views.ready(); };
        views->addItem("view_plates", "Plates", 0, [this]() { m_ui->views.showPlates(); }, "Ctrl+1", nullptr, isReady);
        views->addItem("view_toolpath", "Toolpath", 1, [this]() { m_ui->views.showToolpath(); }, "Ctrl+2", nullptr,
            [this]() { return m_ui->views.ready() && m_ui->views.canShowToolpath(); });
        views->addItem("view_assembly", "Assembly", 2, [this]() { m_ui->views.showAssembly(); }, "Ctrl+3", nullptr, isReady);
        views->addSeparator(5);
        views->addToggle("build_volume", "Build Volume", 10, m_ui->views.buildVolumeShown());
        views->addItem("assembly_panel", "Assembly Panel", 20, [this]() { m_ui->assembly.toggle(); }, {}, nullptr,
            [this]() { return m_ui->views.isAssemblyActive(); });

        m_registry->contributeMenu(k_pluginId, "Help", 900)->addItem(
            "splash_screen", "Splash Screen", 10,
            [this]() { m_ui->splash.open(); });

        auto* slicer = m_registry->contributeMenu(k_pluginId, "Slicer", 300);
        // The shortcut text is only a label, see handleShortcuts().
        slicer->addItem("slice_now", "Slice Now", 10, [this]() { m_ui->actions.slice(); }, "Ctrl+Shift+S");
        slicer->addSeparator(90);
    }

    // Menus show a shortcut but do not run it, so the keys are checked here.
    void handleShortcuts()
    {
        const ImGuiIO& io = ImGui::GetIO();
        // Once, however long the keys are held.
        if (io.KeyCtrl && io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_S, false) && !io.WantTextInput)
            m_ui->actions.slice();

        if (!io.KeyCtrl || io.KeyShift || io.KeyAlt || io.WantTextInput) return;
        if (ImGui::IsKeyPressed(ImGuiKey_1, false)) m_ui->views.showPlates();
        if (ImGui::IsKeyPressed(ImGuiKey_2, false) && m_ui->views.canShowToolpath()) m_ui->views.showToolpath();
        if (ImGui::IsKeyPressed(ImGuiKey_3, false)) m_ui->views.showAssembly();
    }

    // For panels that belong to the plates: the other views don't show them.
    template<typename Panel>
    void togglePlatePanel(Panel& panel)
    {
        if (m_ui->views.isAssemblyActive())
        {
            m_ui->views.showPlates();
            if (panel.isOpen()) return;
        }
        panel.toggle();
    }

    void addRibbon()
    {
        auto* slicer = m_registry->contributeRibbon(k_pluginId, "Slicer", 300);
        slicer->addButton("toggle_viewport", "Toggle View", "", 60, [this]() { m_ui->views.toggle(); });
        slicer->addButton("slice_now", "Slice", ICON_FA_CUBES, 10, [this]() { m_ui->actions.slice(); });
        slicer->addButton("project_panel", "Parts", "", 95, [this]() { togglePlatePanel(m_ui->parts); });
        slicer->addButton("profile_panel", "Profile", "", 96, [this]() { togglePlatePanel(m_ui->profile); });
        slicer->addSeparator(20);
        slicer->addButton("arrange_build_plate", "Arrange", ICON_FA_TH, 20, [this]() { m_ui->actions.arrange(); });
        slicer->addSeparator(30);
        slicer->addButton("load_workspace", "Load", ICON_FA_FOLDER_OPEN, 30, [this]() { m_ui->actions.openWorkspaceDialog(); });
        slicer->addButton("saveWorkspace", "Save", ICON_FA_FILE, 30, [this]() { m_ui->actions.save(); });
        slicer->addSeparator(40);

        auto* undoRedo = m_registry->contributeRibbon(k_pluginId, "UndoRedo", 400);
        undoRedo->addButton("undo", "Undo", ICON_FA_UNDO, 40, [this]() { m_ui->actions.undo(); });
        undoRedo->addButton("redo", "Redo", ICON_FA_REDO, 40, [this]() { m_ui->actions.redo(); });
    }

    void addDropTargets()
    {
        // Parts dragged from the parts panel onto the viewport.
        m_registry->contributeDragDrop(k_pluginId, "ASSET_PATHS", 100)->onDrop =
            [this](const void* data, size_t size) { dropParts(splitLines(data, size)); };

        // Files dragged from Windows Explorer onto the viewport.
        m_registry->contributeDragDrop(k_pluginId, adapters::ContributionRegistry::k_filesPayload, 100)->onDrop =
            [this](const void* data, size_t size) { dropFiles(splitLines(data, size)); };
    }

    static std::vector<std::string> splitLines(const void* data, size_t size)
    {
        std::vector<std::string> result;
        if (!data || size == 0) return result;

        std::istringstream lines(std::string(static_cast<const char*>(data), size));
        for (std::string line; std::getline(lines, line);)
            if (!line.empty()) result.push_back(line);
        return result;
    }

    void dropParts(const std::vector<std::string>& partPaths)
    {
        if (partPaths.size() > 1)
            m_ui->distributeDialog.open(partPaths);
        else if (!partPaths.empty())
            m_ui->actions.addParts(partPaths);
    }

    // Any files, as UTF-8 paths. Files that are not STL, STEP or 3MF files are ignored.
    void dropFiles(const std::vector<std::string>& paths)
    {
        std::vector<std::string> partPaths;
        for (const std::string& path : paths)
        {
            if (!adapters::isPartFile(std::filesystem::u8path(path))) continue;

            const auto partPath = core::toSystemPath(path);
            if (!partPath)
            {
                m_ui->actions.showNotice("Nothing was added, because Pistachio can't read the characters in this path:\n  "
                    + path + "\nRename it and drop the files again");
                return;
            }
            partPaths.push_back(*partPath);
        }

        if (partPaths.empty())
            m_ui->actions.showNotice("Only STL, STEP and 3MF files can be dropped here");
        else
            dropParts(partPaths);
    }

    std::string libraryStatusText() const
    {
        const ports::IStlLibrary::Status status = m_ui->ctx.library()->status();
        if (status.scanning) return "Scanning for STL, STEP and 3MF files...";
        const std::size_t places = m_ui->ctx.repositories()->repositories().size();
        if (places == 0 && status.fileCount == 0) return "Add a git repository or a folder";
        if (status.fileCount == 0) return "No STL, STEP or 3MF files found";
        return std::to_string(status.fileCount) + (status.fileCount == 1 ? " file" : " files")
            + " in " + std::to_string(places) + (places == 1 ? " place" : " places");
    }

    void renderSplash()
    {
        if (!m_ui->splash.isOpen()) return;

        auto* library = m_ui->ctx.library();
        const std::vector<std::string> recentPaths = m_ui->ctx.recentWorkspaces()->paths();

        StartupSplash::State state;
        state.scanning = library->status().scanning;
        state.libraryFailed = library->status().failed;
        state.libraryStatus = libraryStatusText();
        state.recentPaths = &recentPaths;
        state.gitProblem = m_ui->ctx.repositories()->git().problem;
        if (!state.gitProblem.empty()) state.gitProblem += ", see the Repositories tab";
        for (const auto& info : m_ui->ctx.repositories()->repositories()) state.newCommits += info.status.behind;

        StartupSplash::Actions actions;
        actions.newWorkspace = [this]() { m_ui->actions.newWorkspace(); return true; };
        actions.openWorkspace = [this]() { return m_ui->actions.openWorkspaceDialog(); };
        actions.openRecent = [this](const std::string& path) { return m_ui->actions.openRecentWorkspace(path); };
        actions.drawRepositories = [this](ImVec2 topLeft, ImVec2 size) { m_ui->repositories.render(topLeft, size); };

        m_ui->splash.render(state, actions);
        m_ui->repositories.runAction();
    }

    // Null if pistachio_application is missing.
    std::unique_ptr<Ui> m_ui;
    adapters::ContributionRegistry* m_registry = nullptr;
    ports::ITaskProgressReporter* m_taskReporter = nullptr;
    ports::EventSubscriptions m_subscriptions;
    int m_frameCount = 0;
};

// -----------------------------------------------------------------------
// Required exports
// -----------------------------------------------------------------------
IUiModule* rootstock_create_ui_module()
{
    return new ApplicationUiPlugin();
}

void rootstock_destroy_ui_module(IUiModule* m) { delete m; }

static const UiPluginManifestV1 g_manifest = {
    sizeof(UiPluginManifestV1), 1,
    "pistachio.application_ui", "Pistachio Application UI", "0.1.0", "Application"
};

const UiPluginManifestV1* rootstock_get_ui_manifest() { return &g_manifest; }
