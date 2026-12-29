
#pragma once
 

#include <functional>
#include "rootstock/core/IUIPort.h"
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>
#include "imgui.h" 

#include "rootstock/ui/IGuiHost.h"

#include "rootstock/core/TaskRunner.h"
#include <thread>
#include <chrono>

// NOTE: ImGuiHost should prefer to depend on ImGui/GLFW only.
// Some legacy code still uses Walnut::Image for the app header icon.
#include "Image.h"

#include "rootstock/ui/ContributionRegistry.h"

struct GLFWwindow;

namespace adapters {

// What the window shows of the program it belongs to.
struct WindowOptions
{
    std::string windowTitle; // in the taskbar, while no document is open
    std::string title;       // in the title bar the host draws

    // A PNG file in memory that outlives the host. No logo if it is null.
    const uint8_t* logoPng = nullptr;
    size_t logoPngSize = 0;
};

class ImGuiHost final : public ports::IUIPort, public IGuiHost {
public:
    explicit ImGuiHost(WindowOptions options);
    ~ImGuiHost() override;

    bool initialize() override;
    void shutdown() override;
    bool shouldClose() const override;
    void beginFrame() override;
    void endFrame() override;
    void showWaitCursor() override;
    void render() override;
    void setMenubarCallback(const std::function<void()>& menubarCallback) override;
    void setRibbonbarCallback(const std::function<void()>& ribbonbarCallback) override;

    
    
    void* nativeWindowHandle() const override;


    // IUIPort plugin controls (host-level stubs; real plugin manager lives elsewhere)
    ports::UiPluginStatus getUiPluginStatus() const override;
    void setUiPluginEnabled(bool enabled) override;
    void requestHotReloadUiPlugin() override;

    adapters::ContributionRegistry& contributionRegistry() { return m_registry; }

    // IGuiHost
    void setWindowControlIcons(
        ImTextureID minimize,
        ImTextureID maximize,
        ImTextureID restore,
        ImTextureID close,
        ImVec2 size
    ) override;
    bool wasWindowOpen(const char* title, bool fallback) const override;
    void rememberWindowOpen(const char* title, bool open) override;
    void setDocumentName(const char* name) override;
    ImGuiID mainDockspaceId() const override { return m_mainDockspaceId; }

    bool m_initialized = false;

    

    // Diagnostics
    // When enabled, the host prints ImGui/GLFW/OpenGL information to stdout.
    // Useful when the UI is not visible and you need a text-only breadcrumb trail.
    void setStdoutDiagnostics(bool enabled) { m_diagStdout = enabled; }

    GLFWwindow* window() const { return m_window; }
    
   

private:
 
    // beginFrame helpers — each responsible for one logical section
    adapters::ContributionRegistry m_registry;

    void loadIniSettings();

    void loadWindowIcons();
    void freeWindowIcons();
    void beginFrame_PollAndNewFrame();
    void beginFrame_RenderTitlebar();
    void beginFrame_RenderLogo(ImDrawList* fg, const ImVec2& windowPadding, float titlebarVerticalOffset);
    void beginFrame_HandleDragZone(float titlebarHeight);
    void beginFrame_RenderMenuAndRibbon(const ImVec2& windowPadding, float titlebarVerticalOffset);
    void beginFrame_RenderWindowTitle(const ImVec2& windowPadding, float titlebarVerticalOffset);
    void beginFrame_RenderWindowButtons();
    void beginFrame_RenderDockSpace();
    void beginFrame_RenderStatusBar();
    void updateFps();

    WindowOptions m_options;
    std::string m_documentName;

    // The program's name, and the document's if there is one.
    std::string titleText() const;

    void diagPrintInitState();
    void diagPrintFrameState(const char* stage);
    void diagCheckAndRestoreGlfwContext(const char* stage);
    void diagCheckOpenGLErrors(const char* stage);

    bool IsMaximized() const;

    

    GLFWwindow* m_window = nullptr;

    // Window title -> open. Saved in the [WindowOpen] sections of imgui.ini.
    std::map<std::string, bool> m_windowOpen;

    ImGuiID m_mainDockspaceId = 0;

    // Files dropped on the window since the last frame: UTF-8 paths, one per line.
    std::string m_droppedFiles;

   
    std::function<void()> m_menubarCallback;
    std::function<void()> m_ribbonbarCallback;

    bool m_TitleBarHovered = false;

    bool IsTitleBarHovered() const { return m_TitleBarHovered; }
    // ---- diagnostics ----
    bool m_diagStdout = false;
    uint64_t m_frameIndex = 0;

    // ---- FPS readout (status bar) ----
    double m_fpsWindowStart = 0.0;   // glfwGetTime() when the current sample began
    int    m_fpsFrameCount = 0;      // frames counted in the current sample
    float  m_fps = 0.0f;             // last completed sample

    uint32_t m_diagOnceMask = 0;


    std::shared_ptr<Walnut::Image> m_AppHeaderIcon;

    bool m_windowIconsLoaded = false;   // or tried, once is enough
    unsigned int m_glTexMinimize = 0;
    unsigned int m_glTexMaximize = 0;
    unsigned int m_glTexRestore = 0;
    unsigned int m_glTexClose = 0;

    ImTextureID m_iconMinimize = nullptr;
    ImTextureID m_iconMaximize = nullptr;
    ImTextureID m_iconRestore  = nullptr;
    ImTextureID m_iconClose    = nullptr;
    ImVec2      m_iconSize     = ImVec2(16.0f, 16.0f);
   

    bool m_uiPluginEnabled = true;
    mutable bool m_uiPluginHotReloadRequested = false;

};

} // namespace adapters