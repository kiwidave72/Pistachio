#include "rootstock/core/ServiceModuleApi.h"
#include "adapters/plugins/PrusaSlicerPlugin/PrusaSettings.h"
#include "adapters/plugins/PrusaSlicerPlugin/PrusaSlicer.h"
#include "rootstock/core/ServiceRegistry.h"

#include <cstdio>
#include <memory>

// -----------------------------------------------------------------------
// PrusaSlicerPlugin (pistachio_prusa)
//
// Runs PrusaSlicer to compare it with our own engine. Nothing outside this
// plugin should know a PrusaSlicer setting.
// -----------------------------------------------------------------------

class PrusaSlicerPlugin final : public IServiceModule
{
public:
    void onLoad(core::IApplication& app) override
    {
        auto& services = app.services();
        auto* cache = services.resolve<domain::v1::ModelCache>();
        auto* config = services.resolve<ports::IConfigPort>();
        if (!cache || !config)
        {
            printf("[PrusaSlicer] no model cache or config, service not registered\n");
            return;
        }

        prusa::registerPrusaSettings(*config);
        m_slicer = std::make_unique<PrusaSlicer>(*cache, *config);
        services.registerService<ports::IExternalSlicer>(m_slicer.get());
    }

    void onUnload(core::IApplication& app) override
    {
        app.services().unregisterService<ports::IExternalSlicer>(m_slicer.get());
        m_slicer.reset();
    }

private:
    std::unique_ptr<PrusaSlicer> m_slicer;
};

// -----------------------------------------------------------------------
// Required exports
// -----------------------------------------------------------------------
IServiceModule* rootstock_create_service_module()
{
    return new PrusaSlicerPlugin();
}

void rootstock_destroy_service_module(IServiceModule* m) { delete m; }

static const ServicePluginManifestV1 g_manifest = {
    sizeof(ServicePluginManifestV1), 1,
    "pistachio.prusa", "PrusaSlicer", "0.1.0", "Slicing"
};

const ServicePluginManifestV1* rootstock_get_service_manifest() { return &g_manifest; }
