#include "rootstock/core/ServiceModuleApi.h"

#include <STEPControl_Reader.hxx>
#include <Standard_Failure.hxx>
#include <Standard_VersionInfo.hxx>

#include <cstdio>

// -----------------------------------------------------------------------
// StepPlugin (pistachio_step)
//
// The only place that may include OpenCASCADE headers. It will load STEP
// files and hand them over in our own data types, see
// docs/Pistachio-STEP.md. For now it only checks that OpenCASCADE and its
// STEP reader work, and registers no services.
// -----------------------------------------------------------------------

class StepPlugin final : public IServiceModule
{
public:
    void onLoad(core::IApplication&) override
    {
        try
        {
            STEPControl_Reader reader;
            printf("[Step] OpenCASCADE %s, STEP reader ready\n", OCCT_Version_String_Complete());
        }
        catch (const Standard_Failure& failure)
        {
            printf("[Step] the OpenCASCADE STEP reader does not start: %s\n", failure.GetMessageString());
        }
    }

    void onUnload(core::IApplication&) override {}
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
    "pistachio.step", "STEP files", "0.1.0", "Files"
};

const ServicePluginManifestV1* rootstock_get_service_manifest() { return &g_manifest; }
