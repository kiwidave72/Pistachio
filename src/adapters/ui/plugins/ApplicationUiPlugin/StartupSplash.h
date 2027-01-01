#pragma once

#include <imgui.h>

#include <functional>
#include <optional>
#include <string>
#include <vector>

// Panel shown over the workspace at startup: a banner, and tabs for the
// workspaces (STL folder, new, open and recent files) and the git
// repositories. It fills the app window between the title and status bars.
// Modal: the rest of the app is blocked until a workspace is picked or the X is
// clicked.
//
// Only draws and reports what was clicked; the plugin owns the settings, the
// library scan and the workspaces. All strings are UTF-8.
class StartupSplash
{
public:
    enum class Tab { Workspaces, Repositories };

    struct State
    {
        bool        scanning = false;        // library scan running
        bool        libraryFailed = false;   // last scan failed
        std::string libraryStatus;           // under the folder field
        const std::vector<std::string>* recentPaths = nullptr;
        std::string gitProblem;              // why git can't be used, or empty
        int newCommits = 0;                  // that can be pulled, in all repositories
    };

    // Run after the panel has been drawn, so they may open native dialogs.
    struct Actions
    {
        std::function<void(const std::string& folder)>     scanFolder;
        std::function<std::optional<std::string>()>        browseFolder;
        // These return whether to close the splash.
        std::function<bool()>                              newWorkspace;
        std::function<bool()>                              openWorkspace;
        std::function<bool(const std::string& path)>       openRecent;
        // Draws the repositories tab. Not run later, like the others.
        std::function<void(ImVec2 topLeft, ImVec2 size)>   drawRepositories;
    };

    // `libraryFolder` fills the folder field.
    void open(const std::string& libraryFolder, Tab tab = Tab::Workspaces);
    void close() { m_open = false; }

    // While open, code that reads the mouse or keyboard directly, rather than
    // through ImGui items, must ignore it.
    bool isOpen() const { return m_open; }

    // One line in the panel, for errors. Cleared by the next click.
    void setMessage(const std::string& message) { m_message = message; }

    void render(const State& state, const Actions& actions);

private:
    void setFolder(const std::string& folder);
    void loadBanner();
    void drawBanner(float width, float height);
    void drawTabs(const State& state);
    // Returns what was clicked, if anything.
    std::function<void()> drawWorkspaces(const State& state, const Actions& actions, ImVec2 topLeft, ImVec2 size);

    bool         m_open = false;
    Tab          m_tab = Tab::Workspaces;
    char         m_folder[1024] = {};
    std::string  m_message;
    bool         m_bannerTried = false;
    unsigned int m_bannerTexture = 0;
};
