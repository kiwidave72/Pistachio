#pragma once

#include "core/commands/CommandHistory.h"
#include "domain/ModelCache.h"
#include "rootstock/core/IConfigPort.h"
#include "rootstock/core/IEventBus.h"
#include "ports/IWorkspaceHistory.h"

#include <unordered_map>

class WorkspaceHistory final : public ports::IWorkspaceHistory
{
public:
    // eventBus may be nullptr, then nothing is published.
    WorkspaceHistory(domain::v1::ModelCache& cache, const ports::IConfigPort& config, ports::IEventBus* eventBus);

    void execute(domain::v1::WorkspaceStore& store, const std::string& name,
        std::function<void()> action) override;
    void undo(domain::v1::WorkspaceStore& store) override;
    void redo(domain::v1::WorkspaceStore& store) override;

private:
    core::commands::CommandHistory& historyOf(domain::v1::WorkspaceStore& store);

    domain::v1::ModelCache& m_cache;
    const ports::IConfigPort& m_config;
    ports::IEventBus* m_eventBus;

    // There is one store for now, and it lives as long as the app. Once
    // workspaces can be closed, their history has to be dropped here too.
    std::unordered_map<domain::v1::WorkspaceStore*, core::commands::CommandHistory> m_histories;
};
