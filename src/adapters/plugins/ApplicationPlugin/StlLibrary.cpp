#include "adapters/plugins/ApplicationPlugin/StlLibrary.h"

#include "adapters/loaders/PartMeshLoader.h"
#include "adapters/scanning/CachedFolderScanner.h"
#include "core/PathEncoding.h"
#include "rootstock/core/TaskRunner.h"

#include <cstdio>
#include <filesystem>
#include <system_error>
#include <utility>

using namespace adapters::scanning;

StlLibrary::StlLibrary(const RepositoryList& repositories, domain::v1::ModelCache& cache, const FormerStlFolder& formerFolder, TaskRunner& taskRunner,
    ports::IEventBus* eventBus)
    : m_repositories(repositories)
    , m_cache(cache)
    , m_formerFolder(formerFolder)
    , m_taskRunner(taskRunner)
    , m_eventBus(eventBus)
    , m_scanned(std::make_shared<domain::v1::Project>())
{
}

StlLibrary::~StlLibrary()
{
    m_cache.clearAssets();
}

std::vector<StlLibrary::Source> StlLibrary::sources() const
{
    namespace fs = std::filesystem;
    if (!m_onlyFolder.empty()) return { { {}, fs::u8path(m_onlyFolder), {} } };

    const fs::path stlFolder = fs::u8path(m_formerFolder.folder());
    std::vector<Source> found;
    bool isStlFolderFound = false;

    // Whether the former STL folder is this one or in it. Used as it is written
    // in the config then, because older workspaces have its files with that path.
    const auto known = [&](const fs::path& scanned)
        {
            std::error_code error;
            if (fs::equivalent(scanned, stlFolder, error))
            {
                isStlFolderFound = true;
                return stlFolder;
            }
            const fs::path relative = fs::relative(stlFolder, scanned, error);
            if (!error && !relative.empty() && *relative.begin() != "..") isStlFolderFound = true;
            return scanned;
        };

    std::error_code ignored;
    for (const auto& repository : m_repositories.all())
    {
        Source source{ repository.name, fs::u8path(repository.folder), {} };
        if (!fs::is_directory(source.folder, ignored)) continue;   // not cloned yet, or on a drive that is gone
        for (const std::string& name : repository.partFolders)
            if (fs::is_directory(source.folder / fs::u8path(name), ignored))
                source.only.push_back(known(source.folder / fs::u8path(name)));
        if (repository.partFolders.empty()) source.folder = known(source.folder);
        found.push_back(std::move(source));
    }
    // Until it is on the list.
    if (!isStlFolderFound && !m_formerFolder.isMoved() && fs::is_directory(stlFolder, ignored))
        found.push_back({ {}, stlFolder, {} });
    return found;
}

ScanResult StlLibrary::scanSource(const Source& source)
{
    const auto scan = [](const std::filesystem::path& folder, bool recursive)
        {
            ScanOptions options = adapters::partFileOptions();
            options.recursive = recursive;
            options.includeHidden = false;
            options.maxDepth = 10;

            // The scanner takes the system encoding.
            const auto path = core::toSystemPath(folder.u8string());
            if (path) return CachedFolderScanner().scan(*path, options);
            ScanResult unreadable;
            unreadable.errorMessage = "Pistachio can't read the characters in " + folder.u8string();
            return unreadable;
        };

    ScanResult result = scan(source.folder, source.only.empty());
    for (const auto& folder : source.only)
    {
        if (!result.success) break;
        ScanResult part = scan(folder, true);
        if (!part.success) return part;
        result.totalFiles += part.totalFiles;
        result.totalFolders += part.totalFolders + 1;
        if (!part.root->isEmpty()) result.root->subFolders.push_back(part.root);
    }
    if (result.success && !source.name.empty()) result.root->name = source.name;
    return result;
}

// Scans on a worker thread, then swaps the result in on the main thread.
void StlLibrary::scan()
{
    if (m_status.scanning)
    {
        m_scanAgain = true;
        return;
    }

    m_status.scanning = true;
    m_status.failed = false;

    struct Scan
    {
        int fileCount = 0;
        std::shared_ptr<domain::v1::Project> project = std::make_shared<domain::v1::Project>();
        domain::v1::ModelCache cache;   // only its assets, which point into project
        std::vector<std::pair<std::string, std::string>> files;   // path and hash
    };
    auto scan = std::make_shared<Scan>();

    m_taskRunner.group("STL Library")
        .sequential()
        .stopOnFailure(true)
        .step("Scanning asset library", [scan, sources = sources()](std::shared_ptr<TaskProgress> progress)
            {
                int nextId = 1;
                bool isAnyScanned = false;
                for (const Source& source : sources)
                {
                    const std::string folder = source.folder.u8string();
                    progress->setMessage("Scanning " + (source.name.empty() ? folder : source.name));
                    const ScanResult result = scanSource(source);
                    if (!result.success)
                    {
                        // The others can still be used.
                        printf("[StlLibrary] scan failed: %s\n", result.errorMessage.c_str());
                        continue;
                    }
                    isAnyScanned = true;
                    printf("Scanned: %s, %d files, %d folders\n", folder.c_str(), result.totalFiles, result.totalFolders);
                    scan->fileCount += result.totalFiles;
                    scan->project->addScanResult(result, scan->cache, nextId);
                    for (const auto* file : result.allFiles()) scan->files.emplace_back(file->fullPath, file->fileHash);
                }
                if (!isAnyScanned && !sources.empty()) progress->failed = true;
            })
        .completed([this, scan](bool success)
            {
                m_status.scanning = false;
                m_status.failed = !success;

                if (success)
                {
                    // A pull can change a file. Its mesh is kept by path, so read it
                    // again the next time. Parts on a plate keep the mesh they have.
                    for (const auto& [path, hash] : scan->files)
                        if (const auto* before = m_cache.getAssetByPath(path); before && before->Id != hash)
                            m_cache.removeMesh(path);

                    m_cache.swapAssets(scan->cache);
                    m_scanned = scan->project;
                    m_status.fileCount = scan->fileCount;
                }
                else
                {
                    printf("[StlLibrary] none of the folders with parts could be read\n");
                }

                if (m_eventBus) m_eventBus->publish(ports::k_stlLibraryScanFinished, "");
                if (std::exchange(m_scanAgain, false)) this->scan();
            })
        .submit();
}
