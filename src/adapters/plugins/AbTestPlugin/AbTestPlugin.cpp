#include "rootstock/core/ServiceModuleApi.h"
#include "adapters/plugins/AbTestPlugin/AbTestService.h"
#include "rootstock/core/ServiceRegistry.h"

#include <memory>

// -----------------------------------------------------------------------
// AbTestPlugin (pistachio_abtest)
//
// Runs A/B tests of slicers and compares the results. It only knows the other
// slicer by its interface, ports::IExternalSlicer.
// -----------------------------------------------------------------------

class AbTestPlugin final : public IServiceModule
{
public:
    void onLoad(core::IApplication& app) override
    {
        m_service = std::make_unique<AbTestService>(app);
        app.services().registerService<ports::IAbTestService>(m_service.get());
    }

    void onUnload(core::IApplication& app) override
    {
        app.services().unregisterService<ports::IAbTestService>(m_service.get());
        m_service.reset();
    }

private:
    std::unique_ptr<AbTestService> m_service;
};

// -----------------------------------------------------------------------
// Required exports
// -----------------------------------------------------------------------
IServiceModule* rootstock_create_service_module()
{
    return new AbTestPlugin();
}

void rootstock_destroy_service_module(IServiceModule* m) { delete m; }

static const ServicePluginManifestV1 g_manifest = {
    sizeof(ServicePluginManifestV1), 1,
    "pistachio.abtest", "A/B Tests", "0.1.0", "Slicing"
};

const ServicePluginManifestV1* rootstock_get_service_manifest() { return &g_manifest; }
