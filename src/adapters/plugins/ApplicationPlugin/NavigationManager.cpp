#include "adapters/plugins/ApplicationPlugin/NavigationManager.h"

namespace {

    // The item with this id, or else the first one, or null if there is none.
    template<typename T>
    T* findOrFirst(const std::vector<T*>& items, const std::string& id)
    {
        for (auto* item : items)
            if (item && item->Id == id) return item;
        return items.empty() ? nullptr : items[0];
    }

}

NavigationManager::NavigationManager(domain::v1::WorkspaceStore& store)
    : m_store(store)
{
}

void NavigationManager::setProject(const std::string& projectId)
{
    if (m_currentProjectId.empty() || projectId != m_currentProjectId)
    {
        m_currentProjectId = projectId;
        setBuildPlate("");   // switching projects invalidates plate + selection
    }
}

void NavigationManager::setBuildPlate(const std::string& plateId)
{
    if (plateId != m_currentBuildPlateId)
    {
        m_currentBuildPlateId = plateId;
        m_selection.clear();   // instances from the old plate aren't valid anymore
    }
}

const std::string& NavigationManager::currentProjectId() const { return m_currentProjectId; }
const std::string& NavigationManager::currentBuildPlateId() const { return m_currentBuildPlateId; }
ports::ISelection& NavigationManager::selection() { return m_selection; }

domain::v1::Project* NavigationManager::currentProject()
{
    domain::v1::Project* project = nullptr;
    m_store.read([&](const domain::v1::Workspace& ws)
        {
            project = findOrFirst(ws.projects, m_currentProjectId);
        });

    if (project && project->Id != m_currentProjectId) setProject(project->Id);
    return project;
}

domain::v1::BuildPlate* NavigationManager::currentBuildPlate()
{
    auto* project = currentProject();
    if (!project) return nullptr;

    auto* plate = findOrFirst(project->buildPlates, m_currentBuildPlateId);
    if (plate) setBuildPlate(plate->Id);
    return plate;
}

ports::INavigation& NavigationService::forWorkspace(domain::v1::WorkspaceStore& store)
{
    auto& navigation = m_navigations[&store];
    if (!navigation) navigation = std::make_unique<NavigationManager>(store);
    return *navigation;
}
