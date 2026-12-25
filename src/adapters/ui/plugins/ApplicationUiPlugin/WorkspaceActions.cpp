#include "adapters/ui/plugins/ApplicationUiPlugin/WorkspaceActions.h"

#include "core/FileDialog.h"

#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3.h>
#include <GLFW/glfw3native.h>

#include <cstdio>
#include <system_error>

namespace {

    constexpr const char* k_savePath = "c:\\temp\\workspace.json";

    std::string partCount(size_t count)
    {
        return std::to_string(count) + (count == 1 ? " part" : " parts");
    }

    // One line for each thing worth knowing, or empty.
    std::string describe(const ports::ArrangeResult& result)
    {
        constexpr size_t k_maxNames = 5;

        std::string text;
        if (result.movedToOtherPlates > 0)
        {
            text = partCount(result.movedToOtherPlates) + " did not fit and moved to other plates";
            if (result.platesAdded > 0)
                text += " (" + std::to_string(result.platesAdded) + " added)";
        }
        if (!result.tooBig.empty())
        {
            if (!text.empty()) text += "\n";
            text += partCount(result.tooBig.size()) + " bigger than the build plate, left beside it:";
            for (size_t i = 0; i < result.tooBig.size() && i < k_maxNames; ++i)
                text += "\n  " + result.tooBig[i];
            if (result.tooBig.size() > k_maxNames)
                text += "\n  and " + std::to_string(result.tooBig.size() - k_maxNames) + " more";
        }
        return text;
    }

}

void WorkspaceActions::newWorkspace()
{
    dismissNotice();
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
                arrangeWithoutUndo();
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

void WorkspaceActions::undo() { dismissNotice(); m_ctx.history()->undo(*m_ctx.workspace); }
void WorkspaceActions::redo() { dismissNotice(); m_ctx.history()->redo(*m_ctx.workspace); }

void WorkspaceActions::arrange()
{
    // Scenes are refreshed by k_workspaceHistoryChanged.
    m_ctx.history()->execute(*m_ctx.workspace, "Arrange", [this]() { arrangeWithoutUndo(); });
}

void WorkspaceActions::arrangeWithoutUndo()
{
    dismissNotice();
    if (auto* buildPlate = m_ctx.navigation().currentBuildPlate())
        m_notice = describe(m_ctx.workspaces()->arrange(*m_ctx.workspace, buildPlate->Id));
}

void WorkspaceActions::addParts(const std::vector<std::string>& stlPaths)
{
    if (!viewsReady()) return;

    m_ctx.history()->execute(*m_ctx.workspace, "Drop Models", [this, &stlPaths]()
        {
            auto* buildPlate = m_ctx.navigation().currentBuildPlate();
            if (!buildPlate) return;

            // Scenes are refreshed by k_workspaceHistoryChanged.
            m_ctx.workspaces()->addParts(*m_ctx.workspace, buildPlate->Id, stlPaths);
            arrangeWithoutUndo();
            save();
        });
}

void WorkspaceActions::distributeParts(const std::vector<std::string>& stlPaths,
    const DistributePartsDialog::Choice& choice)
{
    if (!viewsReady()) return;

    // One undo step, which also brings back a replaced workspace.
    m_ctx.history()->execute(*m_ctx.workspace, "Drop Models", [this, &stlPaths, &choice]()
        {
            if (choice.newWorkspace) m_ctx.workspaces()->createNew(*m_ctx.workspace);

            auto* buildPlate = m_ctx.navigation().currentBuildPlate();
            if (!buildPlate) return;

            // Scenes are refreshed by k_workspaceHistoryChanged.
            if (choice.platePerFolder)
            {
                dismissNotice();
                m_notice = describe(m_ctx.workspaces()->addPartsByFolder(*m_ctx.workspace, buildPlate->Id, stlPaths));
            }
            else
            {
                m_ctx.workspaces()->addParts(*m_ctx.workspace, buildPlate->Id, stlPaths);
                arrangeWithoutUndo();
            }
            save();
        });

    m_views.showAllPlates();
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
