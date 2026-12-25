#pragma once

#include "adapters/ui/plugins/ApplicationUiPlugin/ApplicationContext.h"
#include "adapters/ui/plugins/ApplicationUiPlugin/BuildPlateViews.h"
#include "adapters/ui/plugins/ApplicationUiPlugin/StartupSplash.h"
#include "ports/Contributions.h"

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

struct GLFWwindow;

// What the menus, the ribbon and the splash screen do to the open workspace.
class WorkspaceActions
{
public:
    // Dialogs are shown on top of window. Problems are shown on the splash.
    WorkspaceActions(ApplicationContext& ctx, BuildPlateViews& views, StartupSplash& splash, GLFWwindow* window)
        : m_ctx(ctx), m_views(views), m_splash(splash), m_window(window) {}

    // Back to the single empty plate the app starts with. Can be undone.
    void newWorkspace();

    // These return whether a workspace was loaded.
    bool openWorkspaceDialog();
    bool openRecentWorkspace(const std::string& path);

    void save();
    void undo();
    void redo();

    // On the current plate.
    void arrange();
    void addParts(const std::vector<std::string>& stlPaths);
    void slice();

    std::optional<std::string> browseStlFolder();

    // Fills File > Recent Files. Called every frame while it is open.
    void populateRecentMenu(ports::MenuContribution& menu);

private:
    bool openWorkspace(const std::filesystem::path& filePath);
    bool viewsReady() const;

    ApplicationContext& m_ctx;
    BuildPlateViews& m_views;
    StartupSplash& m_splash;
    GLFWwindow* m_window;
};
