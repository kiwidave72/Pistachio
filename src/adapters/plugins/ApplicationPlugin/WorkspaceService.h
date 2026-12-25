#pragma once

#include "domain/ModelCache.h"
#include "ports/IWorkspaceService.h"

#include <memory>
#include <string>
#include <vector>

class WorkspaceService final : public ports::IWorkspaceService
{
public:
    explicit WorkspaceService(domain::v1::ModelCache& cache);

    void createNew(domain::v1::WorkspaceStore& store) override;
    bool load(domain::v1::WorkspaceStore& store, const std::filesystem::path& filePath) override;
    bool save(const domain::v1::WorkspaceStore& store, const std::filesystem::path& filePath) override;
    void addParts(domain::v1::WorkspaceStore& store, const std::string& buildPlateId,
        const std::vector<std::string>& stlPaths) override;
    ports::ArrangeResult addPartsByFolder(domain::v1::WorkspaceStore& store, const std::string& buildPlateId,
        const std::vector<std::string>& stlPaths) override;
    ports::ArrangeResult arrange(domain::v1::WorkspaceStore& store, const std::string& buildPlateId) override;

private:
    // As many of each as its file name asks for. Skips files that can't be used.
    std::vector<std::unique_ptr<domain::v1::ModelInstance>> createParts(const std::vector<std::string>& stlPaths);

    domain::v1::ModelCache& m_cache;
};
