#include "rootstock/core/ServiceModuleApi.h"
#include "adapters/plugins/ComponentResolverPlugin/ComponentResolver.h"
#include "ports/IComponentFeatureReader.h"
#include "rootstock/core/ServiceRegistry.h"

#include <memory>

// -----------------------------------------------------------------------
// ComponentResolverPlugin (pistachio_component_resolver)
//
// Finds how toolheads fit on a printer. Needs the STEP plugin to read the files.
// See docs/Pistachio-Mating.md.
// -----------------------------------------------------------------------

class ComponentResolverPlugin final : public IServiceModule
{
public:
    void onLoad(core::IApplication& app) override
    {
        // The STEP plugin can be loaded later than this one, or again.
        core::ServiceRegistry& services = app.services();
        m_resolver = std::make_unique<ComponentResolver>([&services] { return services.resolve<ports::IComponentFeatureReader>(); });
        services.registerService<ports::IComponentResolver>(m_resolver.get());
    }

    void onUnload(core::IApplication& app) override
    {
        app.services().unregisterService<ports::IComponentResolver>(m_resolver.get());
        m_resolver.reset();
    }

private:
    std::unique_ptr<ComponentResolver> m_resolver;
};

// -----------------------------------------------------------------------
// Required exports
// -----------------------------------------------------------------------
IServiceModule* rootstock_create_service_module()
{
    return new ComponentResolverPlugin();
}

void rootstock_destroy_service_module(IServiceModule* m) { delete m; }

static const ServicePluginManifestV1 g_manifest = {
    sizeof(ServicePluginManifestV1), 1,
    "pistachio.component_resolver", "Component resolver", "0.1.0", "Assembly"
};

const ServicePluginManifestV1* rootstock_get_service_manifest() { return &g_manifest; }
