#pragma once

// -----------------------------------------------------------------------
// DesktopUi.h
//
// The UI adapter for a program with a window: the window itself (ImGuiHost)
// and the UI plugins, which it reloads when their DLLs change.
// -----------------------------------------------------------------------

#include "rootstock/core/IUIPort.h"
#include "rootstock/core/Runtime.h"
#include "rootstock/ui/ImGuiHost.h"
#include "rootstock/ui/UiModuleApi.h"
#include "rootstock/ui/UiPluginRegistry.h"

#include <functional>
#include <string>
#include <vector>

namespace adapters {

    class DesktopUi final : public ports::IUIPort
    {
    public:
        // excludedPlugins are the file names in the plugins folder not to load.
        DesktopUi(core::Runtime& runtime, WindowOptions window, std::vector<std::string> excludedPlugins = {});

        bool initialize() override;
        void shutdown() override;
        bool shouldClose() const override;

        void beginFrame() override;
        void render() override;
        void endFrame() override;
        void showWaitCursor() override;

        void setMenubarCallback(const std::function<void()>& menubarCallback) override;
        void setRibbonbarCallback(const std::function<void()>& ribbonbarCallback) override;

        ports::UiPluginStatus getUiPluginStatus() const override;
        void setUiPluginEnabled(bool enabled) override;
        void requestHotReloadUiPlugin() override;

    private:
        core::Runtime& m_runtime;
        ImGuiHost m_host;
        UiHostServices m_svc{};
        UiPluginRegistry m_plugins;

        bool m_enabled = true;
        // Plugins load and unload at the end of a frame, because the font atlas
        // is locked during one.
        bool m_enableRequested = false;
        bool m_disableRequested = false;
        bool m_reloadPending = false;
    };

} // namespace adapters
