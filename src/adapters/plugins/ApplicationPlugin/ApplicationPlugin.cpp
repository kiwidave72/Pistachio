#include "adapters/plugins/ServiceModuleApi.h"
#include "adapters/plugins/ApplicationPlugin/WorkspaceHistory.h"
#include "adapters/plugins/ApplicationPlugin/WorkspaceService.h"
#include "core/ServiceRegistry.h"
#include "domain/ModelCache.h"
#include "ports/IEventBus.h"

#include <cstdio>
#include <memory>

// -----------------------------------------------------------------------
// ApplicationPlugin (pistachio_application)
//
// Home of Pistachio's business logic: workspaces, build plates, parts and
// the STL library. It is a service plugin, so it must not use ImGui or
// OpenGL and has to work without a window. Anything that draws belongs in
// ApplicationUiPlugin.
//
// Registers ports::IWorkspaceService and ports::IWorkspaceHistory. More moves
// here from SlicerCorePlugin, see "Splitting SlicerCorePlugin" in
// docs/Pistachio-Core.md.
// -----------------------------------------------------------------------

class ApplicationPlugin final : public IServiceModule
{
public:
    void onLoad(core::IApplication& app) override
    {
        printf("[Application] onLoad\n");

        auto* cache = app.services().resolve<domain::v1::ModelCache>();
        if (!cache)
        {
            printf("[Application] no model cache, services not registered\n");
            return;
        }

        m_workspaces = std::make_unique<WorkspaceService>(*cache);
        m_history = std::make_unique<WorkspaceHistory>(*cache, app.services().resolve<ports::IEventBus>());
        app.services().registerService<ports::IWorkspaceService>(m_workspaces.get());
        app.services().registerService<ports::IWorkspaceHistory>(m_history.get());
    }

    void onUnload(core::IApplication& app) override
    {
        printf("[Application] onUnload\n");

        app.services().unregisterService<ports::IWorkspaceService>(m_workspaces.get());
        app.services().unregisterService<ports::IWorkspaceHistory>(m_history.get());
        m_history.reset();
        m_workspaces.reset();
    }

private:
    std::unique_ptr<WorkspaceService> m_workspaces;
    std::unique_ptr<WorkspaceHistory> m_history;
};

// -----------------------------------------------------------------------
// Required exports
// -----------------------------------------------------------------------
IServiceModule* pistachio_create_service_module()
{
    return new ApplicationPlugin();
}

void pistachio_destroy_service_module(IServiceModule* m) { delete m; }

static const ServicePluginManifestV1 g_manifest = {
    sizeof(ServicePluginManifestV1), 1,
    "pistachio.application", "Pistachio Application", "0.1.0", "Application"
};

const ServicePluginManifestV1* pistachio_get_service_manifest() { return &g_manifest; }
