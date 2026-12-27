#include "adapters/plugins/ApplicationPlugin/WorkspaceHistory.h"

#include "adapters/plugins/ApplicationPlugin/BuildPlateModels.h"
#include "core/commands/ICommand.h"
#include "ports/BedSize.h"

#include <nlohmann/json.hpp>

#include <memory>
#include <string>
#include <utility>

namespace {

    // Keeps the whole workspace as JSON from before and after an action.
    class SnapshotCommand final : public core::commands::ICommand
    {
    public:
        SnapshotCommand(domain::v1::WorkspaceStore& store, domain::v1::ModelCache& cache,
            const ports::IConfigPort& config, std::string name, std::function<void()> action)
            : m_store(store)
            , m_cache(cache)
            , m_config(config)
            , m_name(std::move(name))
            , m_action(std::move(action))
        {
        }

        const char* Name() const override { return m_name.c_str(); }

        void Do() override
        {
            if (m_hasRun)
            {
                restore(m_after);
                return;
            }

            m_before = snapshot();
            m_action();
            m_after = snapshot();
            m_hasRun = true;

            // The action is code from the calling plugin's DLL, which can be
            // unloaded before this history is.
            m_action = nullptr;
        }

        void Undo() override { restore(m_before); }

    private:
        struct Snapshot
        {
            nlohmann::json content;
            std::string filePath;
        };

        Snapshot snapshot() const
        {
            Snapshot s;
            m_store.read([&](const domain::v1::Workspace& ws)
                {
                    s.content = ws;
                    s.filePath = ws.filePath;
                });
            return s;
        }

        void restore(const Snapshot& s)
        {
            m_store.commit([&](domain::v1::Workspace& ws)
                {
                    s.content.get_to(ws);
                    // Only if the action opened another file or none. Otherwise
                    // the workspace can have been saved since, and undoing an
                    // edit does not change which file it belongs to.
                    if (m_before.filePath != m_after.filePath) ws.filePath = s.filePath;
                    attachBuildPlateModels(ws, m_cache, ports::bedSize(m_config));
                });
        }

        domain::v1::WorkspaceStore& m_store;
        domain::v1::ModelCache& m_cache;
        const ports::IConfigPort& m_config;
        std::string m_name;
        std::function<void()> m_action;
        Snapshot m_before;
        Snapshot m_after;
        bool m_hasRun = false;
    };

}

WorkspaceHistory::WorkspaceHistory(domain::v1::ModelCache& cache, const ports::IConfigPort& config,
    ports::IEventBus* eventBus)
    : m_cache(cache), m_config(config), m_eventBus(eventBus)
{
}

core::commands::CommandHistory& WorkspaceHistory::historyOf(domain::v1::WorkspaceStore& store)
{
    auto [it, isNew] = m_histories.try_emplace(&store);
    if (isNew)
    {
        it->second.OnHistoryChanged = [this]()
            {
                if (m_eventBus) m_eventBus->publish(ports::k_workspaceHistoryChanged, "");
            };
    }
    return it->second;
}

void WorkspaceHistory::execute(domain::v1::WorkspaceStore& store, const std::string& name,
    std::function<void()> action)
{
    historyOf(store).Execute(
        std::make_unique<SnapshotCommand>(store, m_cache, m_config, name, std::move(action)));
}

void WorkspaceHistory::undo(domain::v1::WorkspaceStore& store) { historyOf(store).Undo(); }
void WorkspaceHistory::redo(domain::v1::WorkspaceStore& store) { historyOf(store).Redo(); }
