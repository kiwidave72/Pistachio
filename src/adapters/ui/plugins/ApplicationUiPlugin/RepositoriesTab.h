#pragma once

#include "adapters/ui/plugins/ApplicationUiPlugin/ApplicationContext.h"
#include "adapters/ui/plugins/ApplicationUiPlugin/ReadmeText.h"
#include "ports/IRepositoryService.h"

#include <imgui.h>

#include <functional>
#include <map>
#include <optional>
#include <string>

// The tab of the splash screen with the git repositories: the list with what can
// be done with the selected one, or the page to add another.
class RepositoriesTab
{
public:
    RepositoriesTab(ApplicationContext& ctx, std::function<std::optional<std::string>()> browseFolder)
        : m_ctx(ctx), m_browseFolder(std::move(browseFolder)) {}

    // From the top left corner.
    void render(ImVec2 topLeft, ImVec2 size);
    // Does what was clicked. Call it after the panel is drawn, because it can open
    // a native dialog or change the list.
    void runAction();

private:
    void renderGit(const ports::GitProgram& git);
    void renderListPage(ports::IRepositoryService& service, ImVec2 size);
    void renderList(ports::IRepositoryService& service, ImVec2 size);
    void renderSelected(ports::IRepositoryService& service, const ports::RepositoryInfo& info);
    void renderPlainFolder(const ports::RepositoryInfo& info);   // ends the id of renderSelected()
    void renderRemove(const ports::RepositoryInfo& info);
    static void renderFieldMenu(char* text, std::size_t size);
    void renderButtons(ports::IRepositoryService& service, const ports::RepositoryInfo& info);
    void renderBranch(ports::IRepositoryService& service, const ports::RepositoryInfo& info);
    void renderLog(const ports::GitLog& log);
    void renderAddPage(ports::IRepositoryService& service, ImVec2 size);
    void renderChoices(ports::IRepositoryService& service, const ports::RepositoryPreview& preview);

    void openAddPage();
    // Fills in the name, folder and tickboxes for what was found at the address.
    void startChoices(const ports::IRepositoryService& service, const ports::RepositoryPreview& preview);

    ApplicationContext& m_ctx;
    std::function<std::optional<std::string>()> m_browseFolder;
    std::function<void()> m_action;

    std::string m_selected;   // the id
    std::string m_removing;   // the id that Remove was clicked for, once
    ReadmeText m_readme;

    // The page to add one.
    bool m_isAdding = false;
    bool m_focusUrl = false;
    char m_url[512] = {};
    char m_folder[1024] = {};
    std::string m_chosenFor;                // the address and branch the choices are for
    std::map<std::string, bool> m_folders;  // in the repository, and whether to fetch them
    std::string m_addProblem;
};
