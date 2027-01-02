#include "adapters/ui/plugins/ApplicationUiPlugin/WorkspaceActions.h"

#include "adapters/loaders/PartMeshLoader.h"
#include "core/FileDialog.h"
#include "rootstock/core/TaskRunner.h"

#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3.h>
#include <GLFW/glfw3native.h>

#include <algorithm>
#include <cstdio>
#include <iterator>
#include <memory>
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

    // For files with a saved copy from another version, see withOutdatedCopy().
    std::string regenerating(const std::vector<std::string>& paths)
    {
        std::vector<std::string> names;
        for (const std::string& path : paths) names.push_back(std::filesystem::path(path).filename().u8string());
        return "The cache needs regenerating, because it is from another version of Pistachio:" + listed(names)
            + "\nReading the STEP " + (paths.size() == 1 ? "file" : "files")
            + " again now. This is only needed once, and can take minutes for a big file.";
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
            text += partCount(result.tooBig.size()) + " bigger than the build plate:"
                + listed(result.tooBig);
        }
        if (!result.unreadable.empty())
        {
            if (!text.empty()) text += "\n";
            text += "Not added, because Pistachio could not read a model from:" + listed(result.unreadable);
        }
        return text;
    }

}

namespace {

    const std::pair<std::wstring, std::wstring> k_assemblyFiles{ L"Assembly Files (*.assembly.json)", L"*.assembly.json" };

    bool isAssemblyFile(const std::filesystem::path& path)
    {
        return path.extension() == ".json" && path.stem().extension() == ".assembly";
    }

}

void WorkspaceActions::newWorkspace()
{
    m_openingLater.clear();
    dismissNotice();
    m_ctx.history()->execute(*m_ctx.workspace, "New Workspace",
        [this]() { m_ctx.workspaces()->createNew(*m_ctx.workspace); });

    // The other views follow the workspace, but a toolpath would stay on screen.
    if (!m_views.isEditableActive() && !m_views.isMultiPlateActive()) m_views.showAllPlates();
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
    if (isAssemblyFile(filePath))
    {
        // The dialog for workspaces lists them too.
        openAssembly(filePath);
        return true;
    }
    m_openingLater.clear();   // the last one that is opened counts

    const std::vector<std::string> outdated = m_ctx.workspaces()->withOutdatedCopy(filePath);
    auto* taskRunner = m_ctx.app.services().resolve<TaskRunner>();
    if (outdated.empty() || !taskRunner) return openWorkspaceNow(filePath);

    m_openingLater = filePath;
    showNotice(regenerating(outdated));
    taskRunner->group("Part files")
        .sequential()
        .step("Regenerating the cache", [workspaces = m_ctx.workspaces(), outdated](std::shared_ptr<TaskProgress>)
            {
                workspaces->readParts(outdated);
            })
        .completed([this, filePath](bool)
            {
                if (m_openingLater != filePath) return;
                m_openingLater.clear();
                if (!openWorkspaceNow(filePath)) showNotice("Could not load " + filePath.filename().u8string());
            })
        .submit();
    return true;
}

bool WorkspaceActions::openWorkspaceNow(const std::filesystem::path& filePath)
{
    bool loaded = false;
    m_ctx.history()->execute(*m_ctx.workspace, "Load Workspace", [this, &filePath, &loaded]()
        {
            // Scenes are refreshed by k_workspaceHistoryChanged.
            loaded = m_ctx.workspaces()->load(*m_ctx.workspace, filePath);
        });

    if (loaded)
    {
        dismissNotice();
        m_ctx.recentWorkspaces()->add(filePath.u8string());
        m_views.showAllPlates();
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
    m_ctx.history()->execute(*m_ctx.workspace, "Arrange", [this]()
        {
            dismissNotice();
            if (auto* buildPlate = m_ctx.navigation().currentBuildPlate())
                m_notice = describe(m_ctx.workspaces()->arrange(*m_ctx.workspace, buildPlate->Id));
        });
}

void WorkspaceActions::whenRead(const std::vector<std::string>& paths,
    const std::function<void(const std::vector<std::string>& readable)>& add)
{
    std::vector<std::string> slowPaths;
    std::copy_if(paths.begin(), paths.end(), std::back_inserter(slowPaths),
        [](const std::string& path) { return adapters::isStepFile(path) || adapters::is3mfFile(path); });

    auto* taskRunner = m_ctx.app.services().resolve<TaskRunner>();
    if (slowPaths.empty() || !taskRunner)
    {
        add(paths);
        return;
    }

    dismissNotice();
    const std::vector<std::string> outdated = m_ctx.workspaces()->withOutdatedCopy(slowPaths);
    if (!outdated.empty()) showNotice(regenerating(outdated));
    auto unreadable = std::make_shared<std::vector<ports::UnreadableFile>>();
    const std::string label = !outdated.empty() ? "Regenerating the cache"
        : slowPaths.size() == 1
        ? "Reading " + std::filesystem::path(slowPaths.front()).filename().u8string()
        : "Reading " + std::to_string(slowPaths.size()) + " files";
    taskRunner->group("Part files")
        .sequential()
        .step(label, [workspaces = m_ctx.workspaces(), slowPaths, unreadable](std::shared_ptr<TaskProgress>)
            {
                *unreadable = workspaces->readParts(slowPaths);
            })
        .completed([this, paths, unreadable, add](bool)
            {
                dismissNotice();
                std::vector<std::string> readable;
                std::copy_if(paths.begin(), paths.end(), std::back_inserter(readable), [&](const std::string& path)
                    {
                        return std::none_of(unreadable->begin(), unreadable->end(),
                            [&](const ports::UnreadableFile& file) { return file.path == path; });
                    });
                if (!readable.empty()) add(readable);
                if (unreadable->empty()) return;

                std::vector<std::string> problems;
                for (const ports::UnreadableFile& file : *unreadable)
                    problems.push_back(std::filesystem::path(file.path).filename().u8string() + ": " + file.problem);
                m_notice += (m_notice.empty() ? "Not added:" : "\nNot added:") + listed(problems);
            })
        .submit();
}

void WorkspaceActions::addParts(const std::vector<std::string>& paths)
{
    if (!viewsReady()) return;

    whenRead(paths, [this](const std::vector<std::string>& readable)
        {
            m_ctx.history()->execute(*m_ctx.workspace, "Drop Models", [this, &readable]()
                {
                    auto* buildPlate = m_ctx.navigation().currentBuildPlate();
                    if (!buildPlate) return;

                    // Scenes are refreshed by k_workspaceHistoryChanged.
                    m_notice = describe(m_ctx.workspaces()->addParts(*m_ctx.workspace, buildPlate->Id, readable));
                });
        });
}

void WorkspaceActions::distributeParts(const std::vector<std::string>& paths,
    const DistributePartsDialog::Choice& choice)
{
    if (!viewsReady()) return;

    whenRead(paths, [this, choice](const std::vector<std::string>& readable)
        {
            // One undo step, which also brings back a replaced workspace.
            m_ctx.history()->execute(*m_ctx.workspace, "Drop Models", [this, &readable, &choice]()
                {
                    if (choice.newWorkspace) m_ctx.workspaces()->createNew(*m_ctx.workspace);

                    auto* buildPlate = m_ctx.navigation().currentBuildPlate();
                    if (!buildPlate) return;

                    // Scenes are refreshed by k_workspaceHistoryChanged.
                    auto* workspaces = m_ctx.workspaces();
                    m_notice = describe(choice.platePerFolder
                        ? workspaces->addPartsByFolder(*m_ctx.workspace, buildPlate->Id, readable)
                        : workspaces->addParts(*m_ctx.workspace, buildPlate->Id, readable));
                });

            m_views.showAllPlates();
        });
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

void WorkspaceActions::placePart(const ports::PartMove& move)
{
    dismissNotice();
    // Scenes are refreshed by k_workspaceHistoryChanged.
    m_ctx.history()->execute(*m_ctx.workspace, "Move Part",
        [&]() { m_ctx.workspaces()->moveParts(*m_ctx.workspace, { move }); });
}

void WorkspaceActions::renamePart(const std::string& instanceId, const std::string& name)
{
    dismissNotice();
    m_ctx.history()->execute(*m_ctx.workspace, "Rename Part",
        [&]() { m_ctx.workspaces()->renamePart(*m_ctx.workspace, instanceId, name); });
}

void WorkspaceActions::setPartVisible(const std::string& instanceId, bool visible)
{
    dismissNotice();
    // Scenes are refreshed by k_workspaceHistoryChanged.
    m_ctx.history()->execute(*m_ctx.workspace, visible ? "Show Part" : "Hide Part",
        [&]() { m_ctx.workspaces()->setPartVisible(*m_ctx.workspace, instanceId, visible); });
}

void WorkspaceActions::setNestedPartVisible(const std::string& instanceId, int nestedPart, bool visible)
{
    dismissNotice();
    // Scenes are refreshed by k_workspaceHistoryChanged.
    m_ctx.history()->execute(*m_ctx.workspace, visible ? "Show Part" : "Hide Part",
        [&]() { m_ctx.workspaces()->setNestedPartVisible(*m_ctx.workspace, instanceId, nestedPart, visible); });
}

void WorkspaceActions::setPartsVisible(const std::vector<ports::PartChoice>& parts, bool visible)
{
    dismissNotice();
    // Scenes are refreshed by k_workspaceHistoryChanged.
    m_ctx.history()->execute(*m_ctx.workspace, visible ? "Show Found Parts" : "Hide Found Parts",
        [&]() { m_ctx.workspaces()->setPartsVisible(*m_ctx.workspace, parts, visible); });
}

void WorkspaceActions::setPlateVisible(const std::string& buildPlateId, bool visible)
{
    dismissNotice();
    // Scenes are refreshed by k_workspaceHistoryChanged.
    m_ctx.history()->execute(*m_ctx.workspace, visible ? "Show Plate" : "Hide Plate",
        [&]() { m_ctx.workspaces()->setPlateVisible(*m_ctx.workspace, buildPlateId, visible); });
}

void WorkspaceActions::extractParts(const std::string& modelHash, int nestedPart, ports::ExtractAs as)
{
    auto* taskRunner = m_ctx.app.services().resolve<TaskRunner>();
    if (!taskRunner) return;

    dismissNotice();
    auto result = std::make_shared<ports::ExtractResult>();
    taskRunner->group("File cache")
        .sequential()
        .step("Extracting parts", [cache = m_ctx.partFiles(), modelHash, nestedPart, as, result](std::shared_ptr<TaskProgress> progress)
            {
                *result = cache->extract(modelHash, nestedPart, as, [&](float done) { progress->fraction = done; });
            })
        .completed([this, result](bool)
            {
                std::string text = "Extracted " + partCount(result->parts) + " to the file cache: " + std::to_string(result->files)
                    + (result->files == 1 ? " file, " : " files, ") + std::to_string(result->newFiles) + " new";
                if (!result->problem.empty()) text += "\nStopped: " + result->problem;
                if (!result->folder.empty()) text += "\n" + result->folder;
                m_views.refresh();   // what was extracted is a component now
                showNotice(text);
            })
        .submit();
}

void WorkspaceActions::addProject()
{
    dismissNotice();
    std::string id;
    m_ctx.history()->execute(*m_ctx.workspace, "Add Project",
        [&]() { id = m_ctx.workspaces()->addProject(*m_ctx.workspace); });
    m_ctx.navigation().setProject(id);
}

void WorkspaceActions::setProjectProfile(const std::string& projectId, const domain::v1::ProjectProfile& profile)
{
    dismissNotice();
    // Scenes are refreshed by k_workspaceHistoryChanged.
    m_ctx.history()->execute(*m_ctx.workspace, "Change Project Profile",
        [&]() { m_ctx.workspaces()->setProjectProfile(*m_ctx.workspace, projectId, profile); });
}

void WorkspaceActions::slice()
{
    auto* buildPlate = m_ctx.navigation().currentBuildPlate();
    if (!buildPlate) return;

    printf("[ApplicationUi] slicing plate %s\n", buildPlate->Id.c_str());
    const std::string problem = m_ctx.slicing()->start(*m_ctx.workspace, buildPlate->Id);
    if (!problem.empty()) showNotice(problem);
}

std::optional<std::string> WorkspaceActions::browseFolder(const std::wstring& title)
{
    const auto folder = core::showOpenFolderDialog(title, glfwGetWin32Window(m_window));
    if (!folder) return std::nullopt;
    return std::filesystem::path(*folder).u8string();
}

std::optional<std::string> WorkspaceActions::browsePrinter()
{
    const auto file = core::showOpenFileDialog(L"Choose the CAD File of a Printer",
        { { L"STEP files, also in a ZIP file", L"*.step;*.stp;*.zip" } }, glfwGetWin32Window(m_window));
    if (!file) return std::nullopt;
    return std::filesystem::path(*file).u8string();
}

void WorkspaceActions::openAssemblyDialog()
{
    if (!viewsReady()) return;
    const auto file = core::showOpenFileDialog(L"Open Assembly", { k_assemblyFiles, { L"All JSON Files (*.json)", L"*.json" } }, glfwGetWin32Window(m_window));
    if (file) openAssembly(std::filesystem::path(*file));
}

void WorkspaceActions::openAssembly(const std::filesystem::path& filePath)
{
    // First, or the view starts with the printer of last time.
    m_ctx.assembly()->openSaved(filePath.u8string());
    m_views.showAssembly();
}

void WorkspaceActions::saveAssembly(bool isInNewFile)
{
    const std::string known = m_ctx.assembly()->assembly().savedFile;
    if (!known.empty() && !isInNewFile)
    {
        m_ctx.assembly()->save(known);
        return;
    }
    const auto file = core::showSaveFileDialog(L"Save Assembly", { k_assemblyFiles }, L"assembly.json", glfwGetWin32Window(m_window));
    if (!file) return;
    std::filesystem::path path(*file);
    // The dialog may only add the last part of the extension. It asked about
    // replacing the file under the name without it, so never replace another one.
    std::error_code error;
    if (!isAssemblyFile(path) && !std::filesystem::exists(path, error))
    {
        std::filesystem::path full = path;
        full.replace_extension(".assembly.json");
        if (!std::filesystem::exists(full, error)) path = full;
    }
    m_ctx.assembly()->save(path.u8string());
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
