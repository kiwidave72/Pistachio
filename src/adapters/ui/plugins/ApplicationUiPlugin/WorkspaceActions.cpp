#include "adapters/ui/plugins/ApplicationUiPlugin/WorkspaceActions.h"

#include "core/FileDialog.h"

#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3.h>
#include <GLFW/glfw3native.h>

#include <algorithm>
#include <cstdio>
#include <system_error>

namespace {

    std::string partCount(size_t count)
    {
        return std::to_string(count) + (count == 1 ? " part" : " parts");
    }

    // One indented line for each name, up to a few.
    std::string listed(const std::vector<std::string>& names)
    {
        constexpr size_t k_maxNames = 5;

        std::string text;
        for (size_t i = 0; i < names.size() && i < k_maxNames; ++i)
            text += "\n  " + names[i];
        if (names.size() > k_maxNames)
            text += "\n  and " + std::to_string(names.size() - k_maxNames) + " more";
        return text;
    }

    // One line for each thing worth knowing, or empty.
    std::string describe(const ports::ArrangeResult& result)
    {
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
            text += partCount(result.tooBig.size()) + " bigger than the build plate, left beside it:"
                + listed(result.tooBig);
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
    const auto selectedPath = core::showSaveFileDialog(
        L"Save Workspace",
        { { L"Workspace Files (*.json)", L"*.json" } },
        L"json",
        glfwGetWin32Window(m_window));
    if (!selectedPath) return;   // user cancelled the dialog

    const std::filesystem::path filePath(*selectedPath);
    if (m_ctx.workspaces()->save(*m_ctx.workspace, filePath))
        m_ctx.recentWorkspaces()->add(filePath.u8string());
    else
        showNotice("Could not save " + filePath.filename().u8string());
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
            const auto unreadable = m_ctx.workspaces()->addParts(*m_ctx.workspace, buildPlate->Id, stlPaths);
            arrangeWithoutUndo();
            addUnreadableToNotice(unreadable);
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
                const auto result = m_ctx.workspaces()->addPartsByFolder(*m_ctx.workspace, buildPlate->Id, stlPaths);
                m_notice = describe(result);
                addUnreadableToNotice(result.unreadable);
            }
            else
            {
                const auto unreadable = m_ctx.workspaces()->addParts(*m_ctx.workspace, buildPlate->Id, stlPaths);
                arrangeWithoutUndo();
                addUnreadableToNotice(unreadable);
            }
        });

    m_views.showAllPlates();
}

void WorkspaceActions::addUnreadableToNotice(const std::vector<std::string>& fileNames)
{
    if (fileNames.empty()) return;

    if (!m_notice.empty()) m_notice += "\n";
    m_notice += "Not added, because Pistachio could not read a model from:" + listed(fileNames);
}

void WorkspaceActions::moveParts(const std::vector<ports::PartMove>& moves)
{
    if (moves.empty()) return;

    dismissNotice();
    // Scenes are refreshed by k_workspaceHistoryChanged.
    m_ctx.history()->execute(*m_ctx.workspace, moves.size() == 1 ? "Move Part" : "Move Parts",
        [&]() { m_ctx.workspaces()->moveParts(*m_ctx.workspace, moves); });

    auto& navigation = m_ctx.navigation();
    const std::string& current = navigation.currentBuildPlateId();
    if (std::none_of(moves.begin(), moves.end(),
        [&](const ports::PartMove& move) { return move.buildPlateId == current; }))
    {
        navigation.setBuildPlate(moves.front().buildPlateId);   // clears the selection
        for (const auto& move : moves) navigation.selection().select(move.instanceId, true);
    }
}

void WorkspaceActions::setPartVisible(const std::string& instanceId, bool visible)
{
    dismissNotice();
    // Scenes are refreshed by k_workspaceHistoryChanged.
    m_ctx.history()->execute(*m_ctx.workspace, visible ? "Show Part" : "Hide Part",
        [&]() { m_ctx.workspaces()->setPartVisible(*m_ctx.workspace, instanceId, visible); });
}

void WorkspaceActions::setPlateVisible(const std::string& buildPlateId, bool visible)
{
    dismissNotice();
    // Scenes are refreshed by k_workspaceHistoryChanged.
    m_ctx.history()->execute(*m_ctx.workspace, visible ? "Show Plate" : "Hide Plate",
        [&]() { m_ctx.workspaces()->setPlateVisible(*m_ctx.workspace, buildPlateId, visible); });
}

void WorkspaceActions::slice()
{
    auto* buildPlate = m_ctx.navigation().currentBuildPlate();
    if (!buildPlate) return;

    if (!buildPlate->visible)
    {
        showNotice("Nothing to slice, because this plate is hidden");
        return;
    }

    const auto& parts = buildPlate->modelInstances;
    if (!parts.empty() && std::none_of(parts.begin(), parts.end(),
        [](const auto& part) { return part && part->visible; }))
    {
        showNotice("Nothing to slice, because every part on this plate is hidden");
        return;
    }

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
