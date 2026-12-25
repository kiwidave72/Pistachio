#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

// Panel shown over the workspace at startup: banner, STL library folder,
// new/open and the recent workspaces. Modal: the rest of the app is blocked
// until a workspace is picked or the X is clicked.
//
// Only draws and reports what was clicked; the plugin owns the settings, the
// library scan and the workspaces. All strings are UTF-8.
class StartupSplash
{
public:
    struct State
    {
        bool        scanning = false;        // library scan running
        bool        libraryFailed = false;   // last scan failed
        std::string libraryStatus;           // line under the folder field
        const std::vector<std::string>* recentPaths = nullptr;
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
    };

    // `libraryFolder` fills the folder field.
    void open(const std::string& libraryFolder);
    void close() { m_open = false; }

    // While open, code that reads the mouse or keyboard directly, rather than
    // through ImGui items, must ignore it.
    bool isOpen() const { return m_open; }

    // One line in the panel, for errors. Cleared by the next click.
    void setMessage(const std::string& message) { m_message = message; }

    void render(const State& state, const Actions& actions);

private:
    static constexpr std::size_t k_maxRecentShown = 5;

    void setFolder(const std::string& folder);
    void loadBanner();
    void drawBanner(float width, float height);

    bool         m_open = false;
    char         m_folder[1024] = {};
    std::string  m_message;
    bool         m_bannerTried = false;
    unsigned int m_bannerTexture = 0;
};
