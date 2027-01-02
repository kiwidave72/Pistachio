#pragma once

#include "domain/ModelCache.h"
#include "ports/IPartFileCache.h"
#include "rootstock/core/ServiceRegistry.h"

#include <filesystem>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <unordered_map>
#include <utility>

// A part of a STEP file is extracted to a STEP file, by the STEP reader plugin. Any
// other is extracted to a binary STL file. Each is named after the hash of its contents,
// as FolderScanner gives it. Next to them is one JSON file for each object that parts
// were extracted from, named after the hash of its file, with the name and the place of
// every part.
//
// Unlike the saved copies of StepFileCache, nothing is deleted to make room:
// workspaces can use these files.
class PartFileCache final : public ports::IPartFileCache
{
public:
    // Empty if there is no place for it, and then nothing can be extracted.
    static std::filesystem::path defaultFolder();

    PartFileCache(const domain::v1::ModelCache& models, const core::ServiceRegistry& services,
        std::filesystem::path folder = defaultFolder())
        : m_models(models), m_services(services), m_folder(std::move(folder)) {}

    ports::ExtractResult extract(const std::string& modelHash, int nestedPart, ports::ExtractAs as,
        const std::function<void(float)>& progress) override;
    std::shared_ptr<const std::set<int>> extractedParts(const std::string& modelHash) override;

private:
    const domain::v1::ModelCache& m_models;
    const core::ServiceRegistry& m_services;   // for the STEP reader, which another plugin brings
    std::filesystem::path m_folder;
    std::mutex m_mutex;   // one at a time, because they can share files

    // What extractedParts() found, until something else is extracted.
    std::unordered_map<std::string, std::shared_ptr<const std::set<int>>> m_extracted;
    std::mutex m_extractedMutex;   // not m_mutex, which is taken for as long as it extracts
};
