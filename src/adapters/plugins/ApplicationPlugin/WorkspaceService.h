#pragma once

#include "domain/ModelCache.h"
#include "ports/IWorkspaceService.h"

class WorkspaceService final : public ports::IWorkspaceService
{
public:
    explicit WorkspaceService(domain::v1::ModelCache& cache);

    void createNew(domain::v1::WorkspaceStore& store) override;
    bool load(domain::v1::WorkspaceStore& store, const std::filesystem::path& filePath) override;
    bool save(const domain::v1::WorkspaceStore& store, const std::filesystem::path& filePath) override;
    void addParts(domain::v1::WorkspaceStore& store, const std::string& buildPlateId,
        const std::vector<std::string>& stlPaths) override;
    void arrange(domain::v1::WorkspaceStore& store, const std::string& buildPlateId) override;

private:
    void arrangePlate(domain::v1::BuildPlate& plate);

    domain::v1::ModelCache& m_cache;
};
