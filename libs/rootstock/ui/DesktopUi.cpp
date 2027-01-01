#include "rootstock/ui/DesktopUi.h"
#include "rootstock/ui/TaskProgressReporterImGui.h"

#include <imgui.h>
#include <backends/imgui_impl_opengl3.h>

#include <cstdio>
#include <memory>
#include <utility>

namespace adapters {

    // Plugins can add fonts and icons when they load, so the texture has to be
    // made again before the next frame.
    static void rebuildFontsTexture()
    {
        ImGuiIO& io = ImGui::GetIO();
        if (!io.Fonts->IsBuilt())
            io.Fonts->Build();

        ImGui_ImplOpenGL3_DestroyFontsTexture();
        ImGui_ImplOpenGL3_CreateFontsTexture();
    }

    DesktopUi::DesktopUi(core::Runtime& runtime, WindowOptions window, std::vector<std::string> excludedPlugins)
        : m_runtime(runtime)
        , m_host(std::move(window))
    {
        m_plugins.setExcluded(std::move(excludedPlugins));
    }

    bool DesktopUi::initialize()
    {
        if (!m_host.initialize())
            return false;

        m_svc.application = &m_runtime;
        m_svc.window = m_host.window();
        m_svc.guiHost = &m_host;
        m_svc.config = &m_runtime.config();
        m_svc.registry = &m_host.contributionRegistry();
        m_svc.taskRunner = &m_runtime.taskRunner();

        m_runtime.attachTaskProgressReporter(
            std::make_unique<ui::TaskProgressReporterImGui>(m_runtime.taskRunner()));

        const int loaded = m_plugins.loadAll(m_svc);
        printf("[HotReload] initialize: %d plugin(s) loaded\n", loaded);

        rebuildFontsTexture();
        return true;
    }

    void DesktopUi::shutdown()
    {
        m_plugins.unloadAll(m_svc);
        m_host.shutdown();
        m_plugins.removeOldCopies();   // the window is gone, so nobody waits for it
    }

    bool DesktopUi::shouldClose() const { return m_host.shouldClose(); }

    void DesktopUi::beginFrame()
    {
        // Reload first, for the changes found in the last frame.
        if (m_enabled && (m_reloadPending || m_plugins.hasReloadPending()))
        {
            printf("[HotReload] beginFrame: reloading\n");
            m_plugins.reloadAll(m_svc);
            m_reloadPending = false;
            m_plugins.clearReloadPending();
            printf("[HotReload] beginFrame: reload done\n");
        }

        // Then look for changes, for the next frame.
        if (m_enabled)
            m_plugins.tickAutoReload(m_svc);

        m_host.beginFrame();
    }

    void DesktopUi::render()
    {
        if (m_enabled) m_plugins.renderAll(m_svc);
    }

    void DesktopUi::endFrame()
    {
        m_host.endFrame();

        if (m_disableRequested)
        {
            printf("[HotReload] endFrame: disabling plugins\n");
            m_disableRequested = false;
            m_plugins.unloadAll(m_svc);
            m_enabled = false;
        }

        if (m_enableRequested)
        {
            printf("[HotReload] endFrame: enabling plugins\n");
            m_enableRequested = false;
            m_plugins.loadAll(m_svc);
            m_enabled = true;
        }
    }

    void DesktopUi::showWaitCursor() { m_host.showWaitCursor(); }

    void DesktopUi::setMenubarCallback(const std::function<void()>& menubarCallback)
    {
        m_host.setMenubarCallback(menubarCallback);
    }

    void DesktopUi::setRibbonbarCallback(const std::function<void()>& ribbonbarCallback)
    {
        m_host.setRibbonbarCallback(ribbonbarCallback);
    }

    ports::UiPluginStatus DesktopUi::getUiPluginStatus() const
    {
        ports::UiPluginStatus status;
        status.enabled = m_enabled;
        status.loaded = m_plugins.loadedCount() > 0;
        return status;
    }

    void DesktopUi::setUiPluginEnabled(bool enabled)
    {
        m_enabled = enabled;
        m_enableRequested = enabled;
        m_disableRequested = !enabled;
    }

    void DesktopUi::requestHotReloadUiPlugin()
    {
        m_plugins.requestReloadAll();
        m_reloadPending = true;
    }

} // namespace adapters
