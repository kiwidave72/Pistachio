#pragma once

#include "adapters/plugins/ApplicationPlugin/SelectionManager.h"
#include "ports/INavigation.h"

#include <memory>
#include <unordered_map>

class NavigationManager final : public ports::INavigation
{
public:
    explicit NavigationManager(domain::v1::WorkspaceStore& store);

    void setProject(const std::string& projectId) override;
    void setBuildPlate(const std::string& plateId) override;

    const std::string& currentProjectId() const override;
    const std::string& currentBuildPlateId() const override;
    ports::ISelection& selection() override;

    domain::v1::Project* currentProject() override;
    domain::v1::BuildPlate* currentBuildPlate() override;

private:
    domain::v1::WorkspaceStore& m_store;
    std::string m_currentProjectId;
    std::string m_currentBuildPlateId;
    SelectionManager m_selection;
};

class NavigationService final : public ports::INavigationService
{
public:
    ports::INavigation& forWorkspace(domain::v1::WorkspaceStore& store) override;

private:
    // There is one store for now, and it lives as long as the app. Once
    // workspaces can be closed, their entry has to be dropped here too.
    std::unordered_map<domain::v1::WorkspaceStore*, std::unique_ptr<NavigationManager>> m_navigations;
};
