#include "adapters/plugins/ServiceModuleApi.h"

#include <cstdio>

// -----------------------------------------------------------------------
// ApplicationPlugin (pistachio_application)
//
// Home of Pistachio's business logic: workspaces, build plates, parts and
// the STL library. It is a service plugin, so it must not use ImGui or
// OpenGL and has to work without a window. Anything that draws belongs in
// ApplicationUiPlugin.
//
// It registers no services yet. They move here from SlicerCorePlugin, see
// "Splitting SlicerCorePlugin" in docs/Pistachio-Core.md.
// -----------------------------------------------------------------------

class ApplicationPlugin final : public IServiceModule
{
public:
    void onLoad(core::IApplication&) override
    {
        printf("[Application] onLoad\n");
    }

    void onUnload(core::IApplication&) override
    {
        printf("[Application] onUnload\n");
    }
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
