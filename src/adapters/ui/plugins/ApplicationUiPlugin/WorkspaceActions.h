#pragma once

#include "adapters/ui/plugins/ApplicationUiPlugin/ApplicationContext.h"
#include "adapters/ui/plugins/ApplicationUiPlugin/BuildPlateViews.h"
#include "adapters/ui/plugins/ApplicationUiPlugin/DistributePartsDialog.h"
#include "adapters/ui/plugins/ApplicationUiPlugin/StartupSplash.h"
#include "rootstock/ui/Contributions.h"

#include <filesystem>
#include <functional>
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

    // Back to the single empty plate the app starts with. Can be undone. Leaves
    // the toolpath view, because its toolpath is not of the new workspace.
    void newWorkspace();

    // These return whether a workspace was loaded, or will be once the saved copies of its
    // STEP files are made again.
    bool openWorkspaceDialog();
    bool openRecentWorkspace(const std::string& path);

    // Asks where to save with a file dialog, like Load does.
    void save();
    void undo();
    void redo();

    // On the current plate. What does not fit goes to other plates, see
    // IWorkspaceService::arrange().
    void arrange();
    void addParts(const std::vector<std::string>& paths);
    // Adds them as chosen in the dialog, then shows all plates.
    void distributeParts(const std::vector<std::string>& paths, const DistributePartsDialog::Choice& choice);
    // One undo step. If none of the parts is on the current plate any more, the
    // plate they went to becomes the current one. They stay selected.
    void moveParts(const std::vector<ports::PartMove>& moves);
    // The same for one part that stays on its plate. Changes neither the current
    // plate nor the selection.
    void placePart(const ports::PartMove& move);
    void renamePart(const std::string& instanceId, const std::string& name);
    void setPartVisible(const std::string& instanceId, bool visible);
    void setNestedPartVisible(const std::string& instanceId, int nestedPart, bool visible);
    // All of them in one undo step.
    void setPartsVisible(const std::vector<ports::PartChoice>& parts, bool visible);
    void setPlateVisible(const std::string& buildPlateId, bool visible);
    // Saves a part nested in an object, or those in it, as files of their own in the
    // file cache, in the background. Then shows a notice with what was saved and
    // where. The workspace stays as it is, so there is nothing to undo.
    void extractParts(const std::string& modelHash, int nestedPart, ports::ExtractAs as);
    // Adds a project with one empty plate, and makes it the current one.
    void addProject();
    // The printer, toolheads and print profile of the project.
    void setProjectProfile(const std::string& projectId, const domain::v1::ProjectProfile& profile);
    // Slices the current plate without its hidden parts, or shows a notice that
    // says why it can't be sliced.
    void slice();

    std::optional<std::string> browseFolder(const std::wstring& title);
    // A STEP file, or a ZIP file, UTF-8.
    std::optional<std::string> browsePrinter();

    // The assembly has a JSON file of its own, see ports::IAssemblyService.
    void openAssemblyDialog();
    void openAssembly(const std::filesystem::path& filePath);
    // In the file that it is from. Asks for a file if there is none, or to save a copy.
    void saveAssembly(bool isInNewFile);

    // What the last arrange did beyond the current plate, or what went wrong
    // with a drop. Empty if nothing.
    // Shown over the viewport until dismissed or the next action.
    const std::string& notice() const { return m_notice; }
    void showNotice(const std::string& text) { m_notice = text; }
    void dismissNotice() { m_notice.clear(); }

    // Fills File > Recent Files. Called every frame while it is open.
    void populateRecentMenu(ports::MenuContribution& menu);

private:
    // Calls add with the files that can be read. STEP and 3MF files are read in the
    // background first, and add is then called later. Shows a notice about the
    // rest.
    void whenRead(const std::vector<std::string>& paths,
        const std::function<void(const std::vector<std::string>& readable)>& add);
    bool openWorkspace(const std::filesystem::path& filePath);
    bool openWorkspaceNow(const std::filesystem::path& filePath);
    bool viewsReady() const;

    ApplicationContext& m_ctx;
    BuildPlateViews& m_views;
    StartupSplash& m_splash;
    GLFWwindow* m_window;
    std::string m_notice;
    std::filesystem::path m_openingLater;   // once its STEP files are read, empty if none
};
