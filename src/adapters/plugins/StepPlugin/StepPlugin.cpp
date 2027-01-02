#include "rootstock/core/ServiceModuleApi.h"
#include "adapters/plugins/StepPlugin/StepReader.h"
#include "rootstock/core/ServiceRegistry.h"

#include <Standard_VersionInfo.hxx>

#include <cstdio>
#include <memory>

// -----------------------------------------------------------------------
// StepPlugin (pistachio_step)
//
// Reads STEP files. The only place that may include OpenCASCADE headers: it
// hands the models over in our own data types, see docs/Pistachio-STEP.md.
// -----------------------------------------------------------------------

class StepPlugin final : public IServiceModule
{
public:
    void onLoad(core::IApplication& app) override
    {
        m_reader = std::make_unique<StepReader>();
        app.services().registerService<ports::IStepReader>(m_reader.get());
        app.services().registerService<ports::IComponentFeatureReader>(m_reader.get());
        printf("[Step] OpenCASCADE %s, STEP reader ready\n", OCCT_Version_String_Complete());
    }

    void onUnload(core::IApplication& app) override
    {
        app.services().unregisterService<ports::IComponentFeatureReader>(m_reader.get());
        app.services().unregisterService<ports::IStepReader>(m_reader.get());
        m_reader.reset();
    }

private:
    std::unique_ptr<StepReader> m_reader;
};

// -----------------------------------------------------------------------
// Required exports
// -----------------------------------------------------------------------
IServiceModule* rootstock_create_service_module()
{
    return new StepPlugin();
}

void rootstock_destroy_service_module(IServiceModule* m) { delete m; }

static const ServicePluginManifestV1 g_manifest = {
    sizeof(ServicePluginManifestV1), 1,
    "pistachio.step", "STEP files", "0.2.0", "Files"
};

const ServicePluginManifestV1* rootstock_get_service_manifest() { return &g_manifest; }
