#include "rootstock/core/ServiceModuleApi.h"
#include "adapters/plugins/GitPlugin/GitClient.h"
#include "rootstock/core/ServiceRegistry.h"

// -----------------------------------------------------------------------
// GitPlugin (pistachio_git)
//
// Runs the git program for the library of repositories. Nothing outside this
// plugin should know a git command.
// -----------------------------------------------------------------------

class GitPlugin final : public IServiceModule
{
public:
    void onLoad(core::IApplication& app) override { app.services().registerService<ports::IGitClient>(&m_client); }
    void onUnload(core::IApplication& app) override { app.services().unregisterService<ports::IGitClient>(&m_client); }

private:
    GitClient m_client;
};

// -----------------------------------------------------------------------
// Required exports
// -----------------------------------------------------------------------
IServiceModule* rootstock_create_service_module()
{
    return new GitPlugin();
}

void rootstock_destroy_service_module(IServiceModule* m) { delete m; }

static const ServicePluginManifestV1 g_manifest = {
    sizeof(ServicePluginManifestV1), 1,
    "pistachio.git", "Git", "0.1.0", "Library"
};

const ServicePluginManifestV1* rootstock_get_service_manifest() { return &g_manifest; }
