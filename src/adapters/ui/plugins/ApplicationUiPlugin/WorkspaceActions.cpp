#include "adapters/ui/plugins/ApplicationUiPlugin/WorkspaceActions.h"

#include "core/FileDialog.h"

#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3.h>
#include <GLFW/glfw3native.h>

#include <cstdio>
#include <system_error>

namespace {

    constexpr const char* k_savePath = "c:\\temp\\workspace.json";

}

void WorkspaceActions::newWorkspace()
{
    m_ctx.history()->execute(*m_ctx.workspace, "New Workspace",
        [this]() { m_ctx.workspaces()->createNew(*m_ctx.workspace); });
}

bool WorkspaceActions::openWorkspaceDialog()
{
    if (!viewsReady()) return false;

    const auto selectedPath = core::showOpenFileDialog(
        L"Load Workspace",
        { { L"Workspace Files (*.json)", L"*.json" } },
        glfwGetWin32Window(m_window));
    if (!selectedPath) return false;   // user cancelled the dialog

    return openWorkspace(std::filesystem::path(*selectedPath));
}

bool WorkspaceActions::openRecentWorkspace(const std::string& path)
{
    const std::filesystem::path filePath = std::filesystem::u8path(path);

    std::error_code ec;
    if (!std::filesystem::exists(filePath, ec) && !ec)
    {
        printf("[ApplicationUi] %s no longer exists, removed from Recent Files\n", path.c_str());
        m_splash.setMessage(filePath.filename().u8string() + " no longer exists, removed from Recent Files");
        m_ctx.recentWorkspaces()->remove(path);
        return false;
    }
    return openWorkspace(filePath);
}

// False until the startup library scan has finished.
bool WorkspaceActions::viewsReady() const
{
    if (m_views.ready()) return true;
    printf("[ApplicationUi] still scanning the STL library, try again when it has finished\n");
    return false;
}

bool WorkspaceActions::openWorkspace(const std::filesystem::path& filePath)
{
    if (!viewsReady()) return false;

    bool loaded = false;
    m_ctx.history()->execute(*m_ctx.workspace, "Load Workspace", [this, &filePath, &loaded]()
        {
            // Scenes are refreshed by k_workspaceHistoryChanged.
            loaded = m_ctx.workspaces()->load(*m_ctx.workspace, filePath);
            if (loaded)
                arrange();
        });

    if (loaded)
    {
        m_ctx.recentWorkspaces()->add(filePath.u8string());
    }
    else
    {
        m_splash.setMessage("Could not load " + filePath.filename().u8string());
    }
    return loaded;
}

void WorkspaceActions::save()
{
    m_ctx.workspaces()->save(*m_ctx.workspace, k_savePath);
}

void WorkspaceActions::undo() { m_ctx.history()->undo(*m_ctx.workspace); }
void WorkspaceActions::redo() { m_ctx.history()->redo(*m_ctx.workspace); }

void WorkspaceActions::arrange()
{
    if (auto* buildPlate = m_ctx.navigation().currentBuildPlate())
        m_ctx.workspaces()->arrange(*m_ctx.workspace, buildPlate->Id);
}

void WorkspaceActions::addParts(const std::vector<std::string>& stlPaths)
{
    if (!viewsReady()) return;

    m_ctx.history()->execute(*m_ctx.workspace, "Drop Models", [this, &stlPaths]()
        {
            auto* buildPlate = m_ctx.navigation().currentBuildPlate();
            if (!buildPlate) return;

            // Scenes are refreshed by k_workspaceHistoryChanged.
            const std::string plateId = buildPlate->Id;
            m_ctx.workspaces()->addParts(*m_ctx.workspace, plateId, stlPaths);
            m_ctx.workspaces()->arrange(*m_ctx.workspace, plateId);
            save();
        });
}

void WorkspaceActions::slice()
{
    auto* buildPlate = m_ctx.navigation().currentBuildPlate();
    if (!buildPlate) return;

    printf("[ApplicationUi] publishing run.pipeline for plate %s\n", buildPlate->Id.c_str());
    m_ctx.eventBus->publish("run.pipeline", buildPlate->Id);
}

std::optional<std::string> WorkspaceActions::browseStlFolder()
{
    const auto folder = core::showOpenFolderDialog(L"Choose STL Folder", glfwGetWin32Window(m_window));
    if (!folder) return std::nullopt;
    return std::filesystem::path(*folder).u8string();
}

void WorkspaceActions::populateRecentMenu(ports::MenuContribution& menu)
{
    int priority = 0;
    for (const std::string& path : m_ctx.recentWorkspaces()->paths())
    {
        const std::filesystem::path filePath = std::filesystem::u8path(path);

        // The folder goes in the dimmed shortcut column, to tell apart
        // files with the same name.
        menu.addItem(
            path, filePath.filename().u8string(), priority++,
            [this, path]() { openRecentWorkspace(path); },
            filePath.parent_path().u8string());
    }
}
