#include "adapters/plugins/ApplicationPlugin/StlLibrary.h"

#include "adapters/scanning/CachedFolderScanner.h"
#include "core/TaskRunner.h"

#include <nlohmann/json.hpp>

#include <cstdio>
#include <filesystem>
#include <system_error>

using namespace adapters::scanning;

StlLibrary::StlLibrary(domain::v1::ModelCache& cache, ports::IConfigPort& config, TaskRunner& taskRunner,
    ports::IEventBus* eventBus)
    : m_cache(cache)
    , m_config(config)
    , m_taskRunner(taskRunner)
    , m_eventBus(eventBus)
    , m_scanned(std::make_shared<domain::v1::Project>())
{
    m_config.registerNamespace(ports::NamespaceInfo(k_ns, "slicer", "STL Library"));
    m_config.registerSetting(ports::SettingInfo(
        k_ns, k_key, "STL Folder",
        "Folder scanned for STL files at startup (restart to apply, or scan it from the splash screen)",
        "Library", ports::SettingType::String, k_defaultFolder, "", false));
}

StlLibrary::~StlLibrary()
{
    m_cache.assets.clear();
    m_cache.assetsByPath.clear();
}

std::string StlLibrary::folder() const
{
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

// Scans on a worker thread, then swaps the result in on the main thread.
void StlLibrary::scan()
{
    if (m_status.scanning) return;

    m_status.scanning = true;
    m_status.failed = false;
    const std::string path = folder();

    struct Scan
    {
        ScanResult result;
        std::shared_ptr<domain::v1::Project> project = std::make_shared<domain::v1::Project>();
        domain::v1::ModelCache cache;   // only its assets, which point into project
    };
    auto scan = std::make_shared<Scan>();

    m_taskRunner.group("STL Library")
        .sequential()
        .stopOnFailure(true)
        .step("Scanning asset library", [scan, path](std::shared_ptr<TaskProgress> progress)
            {
                progress->setMessage("Scanning " + path);

                CachedFolderScanner scanner;
                ScanOptions opts;
                opts.recursive = true;
                opts.includeHidden = false;
                opts.maxDepth = 10;

                // The setting is UTF-8, the scanner takes the system encoding.
                scan->result = scanner.scan(std::filesystem::u8path(path).string(), opts);

                if (!scan->result.success)
                {
                    printf("[StlLibrary] scan failed: %s\n", scan->result.errorMessage.c_str());
                    progress->failed = true;
                    return;
                }
                printf("Scanned: %s, %d files, %d folders\n", scan->result.rootPath.c_str(),
                    scan->result.totalFiles, scan->result.totalFolders);
                scan->project->fromScanResult(scan->result, scan->cache);
            })
        .completed([this, scan](bool success)
            {
                m_status.scanning = false;
                m_status.failed = !success;

                if (success)
                {
                    m_cache.assets.swap(scan->cache.assets);
                    m_cache.assetsByPath.swap(scan->cache.assetsByPath);
                    m_scanned = scan->project;
                    m_status.fileCount = scan->result.totalFiles;
                }
                else
                {
                    printf("[StlLibrary] no STL library: check slicer.library / folder in pistachio.config.json\n");
                }

                if (m_eventBus) m_eventBus->publish(ports::k_stlLibraryScanFinished, "");
            })
        .submit();
}
