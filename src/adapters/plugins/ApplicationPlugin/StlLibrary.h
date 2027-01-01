#pragma once

#include "adapters/plugins/ApplicationPlugin/RepositoryList.h"
#include "domain/ModelCache.h"
#include "domain/Project.h"
#include "rootstock/core/IConfigPort.h"
#include "rootstock/core/IEventBus.h"
#include "ports/IStlLibrary.h"

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

class TaskRunner;

class StlLibrary final : public ports::IStlLibrary
{
public:
    // eventBus may be nullptr, then nothing is published.
    StlLibrary(const RepositoryList& repositories, domain::v1::ModelCache& cache, ports::IConfigPort& config, TaskRunner& taskRunner,
        ports::IEventBus* eventBus);
    ~StlLibrary() override;

    std::string folder() const override;
    bool setFolder(const std::string& folder) override;
    void scan() override;
    void useOnly(const std::string& folder) override { m_onlyFolder = folder; }
    Status status() const override { return m_status; }
    const std::vector<domain::v1::ProjectFolder>& folders() const override { return m_scanned->projectFolders; }

private:
    static constexpr const char* k_ns = "slicer.library";
    static constexpr const char* k_key = "folder";
    // Expects the Voron-2 repo cloned next to this one.
    static constexpr const char* k_defaultFolder = "../Voron-2/STLs";

    // What is scanned into one folder of the tree.
    struct Source
    {
        std::string name;                          // empty for the name of the folder
        std::filesystem::path folder;
        std::vector<std::filesystem::path> only;   // if not empty, these and the files next to them
    };
    std::vector<Source> sources() const;
    static adapters::scanning::ScanResult scanSource(const Source& source);

    const RepositoryList& m_repositories;
    domain::v1::ModelCache& m_cache;
    ports::IConfigPort& m_config;
    TaskRunner& m_taskRunner;
    ports::IEventBus* m_eventBus;

    // Only touched on the main thread.
    Status m_status;
    bool m_scanAgain = false;
    std::string m_onlyFolder;

    // Owns the assets that m_cache points to. Never null.
    std::shared_ptr<domain::v1::Project> m_scanned;
};
