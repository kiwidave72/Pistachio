#include "adapters/plugins/ApplicationPlugin/StlLibrary.h"

#include "adapters/loaders/PartMeshLoader.h"
#include "adapters/scanning/CachedFolderScanner.h"
#include "core/PathEncoding.h"
#include "rootstock/core/TaskRunner.h"

#include <nlohmann/json.hpp>

#include <cstdio>
#include <filesystem>
#include <system_error>
#include <utility>

using namespace adapters::scanning;

StlLibrary::StlLibrary(const RepositoryList& repositories, domain::v1::ModelCache& cache, ports::IConfigPort& config, TaskRunner& taskRunner,
    ports::IEventBus* eventBus)
    : m_repositories(repositories)
    , m_cache(cache)
    , m_config(config)
    , m_taskRunner(taskRunner)
    , m_eventBus(eventBus)
    , m_scanned(std::make_shared<domain::v1::Project>())
{
    m_config.registerNamespace(ports::NamespaceInfo(k_ns, "slicer", "STL Library"));
    m_config.registerSetting(ports::SettingInfo(
        k_ns, k_key, "STL Folder",
        "For parts that are not in a git repository. Scanned for STL, STEP and 3MF files at startup (restart to apply, or scan it from the splash screen)",
        "Library", ports::SettingType::String, k_defaultFolder, "", false));
}

StlLibrary::~StlLibrary()
{
    m_cache.clearAssets();
}

std::string StlLibrary::folder() const
{
    if (!m_onlyFolder.empty()) return m_onlyFolder;
    const nlohmann::json configured = m_config.get(k_ns, k_key);
    if (configured.is_string() && !configured.get<std::string>().empty())
        return configured.get<std::string>();
    return k_defaultFolder;
}

bool StlLibrary::setFolder(const std::string& folder)
{
    std::error_code ec;
    if (!std::filesystem::is_directory(std::filesystem::u8path(folder), ec))
        return false;

    m_config.set(k_ns, k_key, folder);
    m_config.save();
    return true;
}

std::vector<StlLibrary::Source> StlLibrary::sources() const
{
    namespace fs = std::filesystem;
    const fs::path stlFolder = fs::u8path(folder());
    std::vector<Source> found;
    bool isStlFolderFound = false;

    // Whether the STL folder is this one or in it. Used as it is written in the
    // settings then, because older workspaces have its files with that path.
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

    if (m_onlyFolder.empty())
        for (const auto& repository : m_repositories.all())
        {
            std::error_code ignored;
            Source source{ repository.name, fs::u8path(repository.folder), {} };
            if (!fs::is_directory(source.folder, ignored)) continue;   // not cloned yet
            for (const std::string& name : repository.partFolders)
                if (fs::is_directory(source.folder / fs::u8path(name), ignored))
                    source.only.push_back(known(source.folder / fs::u8path(name)));
            if (repository.partFolders.empty()) source.folder = known(source.folder);
            found.push_back(std::move(source));
        }
    if (!isStlFolderFound) found.push_back({ {}, stlFolder, {} });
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
                if (!isAnyScanned) progress->failed = true;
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
                    printf("[StlLibrary] no STL library: add a repository, or check slicer.library / folder in pistachio.config.json\n");
                }

                if (m_eventBus) m_eventBus->publish(ports::k_stlLibraryScanFinished, "");
                if (std::exchange(m_scanAgain, false)) this->scan();
            })
        .submit();
}
