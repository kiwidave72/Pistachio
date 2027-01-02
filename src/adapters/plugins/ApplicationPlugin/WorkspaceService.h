#pragma once

#include "adapters/scanning/FolderScanner.h"
#include "domain/ModelCache.h"
#include "rootstock/core/IConfigPort.h"
#include "ports/IWorkspaceService.h"
#include "rootstock/core/ServiceRegistry.h"

#include <memory>
#include <string>
#include <vector>

class WorkspaceService final : public ports::IWorkspaceService
{
public:
    WorkspaceService(domain::v1::ModelCache& cache, const ports::IConfigPort& config,
        const core::ServiceRegistry& services);

    void createNew(domain::v1::WorkspaceStore& store) override;
    std::string addProject(domain::v1::WorkspaceStore& store) override;
    void setProjectProfile(domain::v1::WorkspaceStore& store, const std::string& projectId,
        const domain::v1::ProjectProfile& profile) override;
    bool load(domain::v1::WorkspaceStore& store, const std::filesystem::path& filePath) override;
    bool save(domain::v1::WorkspaceStore& store, const std::filesystem::path& filePath) override;
    std::vector<ports::UnreadableFile> readParts(const std::vector<std::string>& paths) override;
    std::vector<std::string> withOutdatedCopy(const std::vector<std::string>& paths) override;
    std::vector<std::string> withOutdatedCopy(const std::filesystem::path& workspaceFile) override;
    ports::ArrangeResult addParts(domain::v1::WorkspaceStore& store, const std::string& buildPlateId,
        const std::vector<std::string>& paths) override;
    ports::ArrangeResult addPartsByFolder(domain::v1::WorkspaceStore& store, const std::string& buildPlateId,
        const std::vector<std::string>& paths) override;
    ports::ArrangeResult arrange(domain::v1::WorkspaceStore& store, const std::string& buildPlateId) override;
    void moveParts(domain::v1::WorkspaceStore& store, const std::vector<ports::PartMove>& moves) override;
    void renamePart(domain::v1::WorkspaceStore& store, const std::string& instanceId, const std::string& name) override;
    void setPartsVisible(domain::v1::WorkspaceStore& store, const std::vector<ports::PartChoice>& parts, bool visible) override;
    void setPartVisible(domain::v1::WorkspaceStore& store, const std::string& instanceId, bool visible) override;
    void setNestedPartVisible(domain::v1::WorkspaceStore& store, const std::string& instanceId, int nestedPart,
        bool visible) override;
    void setPlateVisible(domain::v1::WorkspaceStore& store, const std::string& buildPlateId, bool visible) override;
    bool updateBedSize(domain::v1::WorkspaceStore& store) override;

private:
    // Puts a component of the object at this position, see ports::PartMove.
    void moveComponent(domain::v1::ModelInstance& instance, int component, glm::vec2 position) const;

    // With one empty plate, which has no mesh yet, and the profile in use.
    domain::v1::Project* createProject(const std::string& name, const std::string& plateName) const;

    // As many of each as its file name asks for. The names of files that can't
    // be used are added to unreadable.
    std::vector<std::unique_ptr<domain::v1::ModelInstance>> createParts(const std::vector<std::string>& paths,
        std::vector<std::string>& unreadable);

    // Puts the model in the cache, with the mesh it has there already if the
    // contents are the same. Null if the file can't be read.
    std::shared_ptr<domain::v1::Model> loadModel(const adapters::scanning::ScanFile& file,
        std::string* problem = nullptr);

    // For a part that was not added from the STL library.
    bool loadFromOwnLocation(const domain::v1::ModelInstance& instance);

    domain::v1::ModelCache& m_cache;
    const ports::IConfigPort& m_config;
    const core::ServiceRegistry& m_services;   // for the STEP reader, which another plugin brings
};
