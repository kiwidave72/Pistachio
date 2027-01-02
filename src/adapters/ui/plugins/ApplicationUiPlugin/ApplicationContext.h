#pragma once

#include "rootstock/core/IApplication.h"
#include "rootstock/core/ServiceRegistry.h"
#include "domain/ModelCache.h"
#include "domain/WorkspaceStore.h"
#include "rootstock/core/IConfigPort.h"
#include "rootstock/core/IEventBus.h"
#include "ports/IAssemblyService.h"
#include "ports/IMeshLodService.h"
#include "ports/INavigation.h"
#include "ports/IPartFileCache.h"
#include "ports/IRecentWorkspaces.h"
#include "ports/IRepositoryService.h"
#include "ports/ISliceService.h"
#include "ports/IStlLibrary.h"
#include "ports/IViewportRendererRegistry.h"
#include "ports/IWorkspaceHistory.h"
#include "ports/IWorkspaceService.h"

// What every part of this plugin works with: the open workspace, and the
// services of the pistachio_application plugin.
struct ApplicationContext
{
    explicit ApplicationContext(core::IApplication& application)
        : app(application)
        , workspace(app.services().resolve<domain::v1::WorkspaceStore>())
        , modelCache(app.services().resolve<domain::v1::ModelCache>())
        , eventBus(app.services().resolve<ports::IEventBus>())
        , config(app.services().resolve<ports::IConfigPort>())
        , renderers(app.services().resolve<ports::IViewportRendererRegistry>())
    {
    }

    // The rest of the plugin relies on this having been checked.
    bool isComplete() const
    {
        return workspace && modelCache && eventBus && config && renderers
            && workspaces() && history() && library() && repositories() && recentWorkspaces() && meshLod() && slicing()
            && partFiles() && assembly()
            && app.services().resolve<ports::INavigationService>();
    }

    // Looked up on every use, so that a pointer into that plugin is never kept.
    ports::IWorkspaceService* workspaces() const { return app.services().resolve<ports::IWorkspaceService>(); }
    ports::IWorkspaceHistory* history() const { return app.services().resolve<ports::IWorkspaceHistory>(); }
    ports::IStlLibrary* library() const { return app.services().resolve<ports::IStlLibrary>(); }
    ports::IRepositoryService* repositories() const { return app.services().resolve<ports::IRepositoryService>(); }
    ports::IRecentWorkspaces* recentWorkspaces() const { return app.services().resolve<ports::IRecentWorkspaces>(); }
    ports::IPartFileCache* partFiles() const { return app.services().resolve<ports::IPartFileCache>(); }
    ports::IAssemblyService* assembly() const { return app.services().resolve<ports::IAssemblyService>(); }
    ports::IMeshLodService* meshLod() const { return app.services().resolve<ports::IMeshLodService>(); }
    ports::ISliceService* slicing() const { return app.services().resolve<ports::ISliceService>(); }
    ports::INavigation& navigation() const
    {
        return app.services().resolve<ports::INavigationService>()->forWorkspace(*workspace);
    }

    core::IApplication& app;
    domain::v1::WorkspaceStore* workspace;
    domain::v1::ModelCache* modelCache;
    ports::IEventBus* eventBus;
    ports::IConfigPort* config;
    ports::IViewportRendererRegistry* renderers;
};
