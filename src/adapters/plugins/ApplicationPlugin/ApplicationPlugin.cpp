#include "rootstock/core/ServiceModuleApi.h"
#include "adapters/plugins/ApplicationPlugin/AssemblyService.h"
#include "adapters/plugins/ApplicationPlugin/MeshLodService.h"
#include "adapters/plugins/ApplicationPlugin/NavigationManager.h"
#include "adapters/plugins/ApplicationPlugin/PartFileCache.h"
#include "adapters/plugins/ApplicationPlugin/PrinterSettings.h"
#include "adapters/plugins/ApplicationPlugin/RecentWorkspaces.h"
#include "adapters/plugins/ApplicationPlugin/FormerStlFolder.h"
#include "adapters/plugins/ApplicationPlugin/RepositoryList.h"
#include "adapters/plugins/ApplicationPlugin/RepositoryService.h"
#include "adapters/plugins/ApplicationPlugin/SliceService.h"
#include "adapters/plugins/ApplicationPlugin/StlLibrary.h"
#include "adapters/plugins/ApplicationPlugin/WorkspaceHistory.h"
#include "adapters/plugins/ApplicationPlugin/WorkspaceService.h"
#include "adapters/loaders/PartMeshLoader.h"
#include "rootstock/core/ServiceRegistry.h"
#include "rootstock/core/TaskRunner.h"
#include "domain/ModelCache.h"
#include "rootstock/core/IConfigPort.h"
#include "rootstock/core/IEventBus.h"

#include <cstdio>
#include <memory>

// -----------------------------------------------------------------------
// ApplicationPlugin (pistachio_application)
//
// Home of Pistachio's business logic: workspaces, build plates, parts and
// the library they come from. It is a service plugin, so it must not use ImGui or
// OpenGL and has to work without a window. Anything that draws belongs in
// ApplicationUiPlugin.
//
// See "Splitting SlicerCorePlugin" in docs/Pistachio-Core.md.
// -----------------------------------------------------------------------

class ApplicationPlugin final : public IServiceModule
{
public:
    void onLoad(core::IApplication& app) override
    {
        printf("[Application] onLoad\n");

        auto& services = app.services();
        auto* cache = services.resolve<domain::v1::ModelCache>();
        auto* config = services.resolve<ports::IConfigPort>();
        auto* taskRunner = services.resolve<TaskRunner>();
        auto* eventBus = services.resolve<ports::IEventBus>();
        if (!cache || !config || !taskRunner)
        {
            printf("[Application] no model cache, config or task runner, services not registered\n");
            return;
        }

        registerPrinterSettings(*config);
        adapters::registerPartFileSettings(*config);

        m_workspaces = std::make_unique<WorkspaceService>(*cache, *config, services);
        m_history = std::make_unique<WorkspaceHistory>(*cache, *config, eventBus);
        m_navigation = std::make_unique<NavigationService>();
        // Relative to the working directory, like the other settings files.
        m_repositoryList = std::make_unique<RepositoryList>("pistachio.library.json");
        m_formerStlFolder = std::make_unique<FormerStlFolder>(*config);
        m_library = std::make_unique<StlLibrary>(*m_repositoryList, *cache, *m_formerStlFolder, *taskRunner, eventBus);
        m_repositories = std::make_unique<RepositoryService>(*m_repositoryList, *m_formerStlFolder, *m_library, *taskRunner, services, eventBus);
        m_recent = std::make_unique<RecentWorkspaces>(*config);
        m_slicing = std::make_unique<SliceService>(services);
        m_meshLod = std::make_unique<MeshLodService>();
        m_partFiles = std::make_unique<PartFileCache>(*cache, services);
        m_assembly = std::make_unique<AssemblyService>(*m_repositories, *config, *taskRunner, services);

        services.registerService<ports::IWorkspaceService>(m_workspaces.get());
        services.registerService<ports::IWorkspaceHistory>(m_history.get());
        services.registerService<ports::INavigationService>(m_navigation.get());
        services.registerService<ports::IStlLibrary>(m_library.get());
        services.registerService<ports::IRepositoryService>(m_repositories.get());
        services.registerService<ports::IRecentWorkspaces>(m_recent.get());
        services.registerService<ports::ISliceService>(m_slicing.get());
        services.registerService<ports::IMeshLodService>(m_meshLod.get());
        services.registerService<ports::IPartFileCache>(m_partFiles.get());
        services.registerService<ports::IAssemblyService>(m_assembly.get());
    }

    void onUnload(core::IApplication& app) override
    {
        printf("[Application] onUnload\n");

        auto& services = app.services();
        services.unregisterService<ports::IWorkspaceService>(m_workspaces.get());
        services.unregisterService<ports::IWorkspaceHistory>(m_history.get());
        services.unregisterService<ports::INavigationService>(m_navigation.get());
        services.unregisterService<ports::IStlLibrary>(m_library.get());
        services.unregisterService<ports::IRepositoryService>(m_repositories.get());
        services.unregisterService<ports::IRecentWorkspaces>(m_recent.get());
        services.unregisterService<ports::ISliceService>(m_slicing.get());
        services.unregisterService<ports::IMeshLodService>(m_meshLod.get());
        services.unregisterService<ports::IPartFileCache>(m_partFiles.get());
        services.unregisterService<ports::IAssemblyService>(m_assembly.get());

        m_assembly.reset();
        m_partFiles.reset();
        m_meshLod.reset();
        m_slicing.reset();
        m_recent.reset();
        m_repositories.reset();
        m_library.reset();
        m_formerStlFolder.reset();
        m_repositoryList.reset();
        m_navigation.reset();
        m_history.reset();
        m_workspaces.reset();
    }

private:
    std::unique_ptr<WorkspaceService> m_workspaces;
    std::unique_ptr<WorkspaceHistory> m_history;
    std::unique_ptr<NavigationService> m_navigation;
    std::unique_ptr<RepositoryList> m_repositoryList;
    std::unique_ptr<FormerStlFolder> m_formerStlFolder;
    std::unique_ptr<StlLibrary> m_library;
    std::unique_ptr<RepositoryService> m_repositories;
    std::unique_ptr<RecentWorkspaces> m_recent;
    std::unique_ptr<SliceService> m_slicing;
    std::unique_ptr<MeshLodService> m_meshLod;
    std::unique_ptr<PartFileCache> m_partFiles;
    std::unique_ptr<AssemblyService> m_assembly;
};

// -----------------------------------------------------------------------
// Required exports
// -----------------------------------------------------------------------
IServiceModule* rootstock_create_service_module()
{
    return new ApplicationPlugin();
}

void rootstock_destroy_service_module(IServiceModule* m) { delete m; }

static const ServicePluginManifestV1 g_manifest = {
    sizeof(ServicePluginManifestV1), 1,
    "pistachio.application", "Pistachio Application", "0.1.0", "Application"
};

const ServicePluginManifestV1* rootstock_get_service_manifest() { return &g_manifest; }
