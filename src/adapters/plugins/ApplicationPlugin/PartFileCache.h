#pragma once

#include "domain/ModelCache.h"
#include "ports/IPartFileCache.h"

#include <filesystem>
#include <mutex>
#include <utility>

// The extracted parts are binary STL files named after the hash of their contents,
// as FolderScanner gives it. Next to them is one JSON file for each object that
// parts were extracted from, named after the hash of its file, with the name and
// the place of every part.
//
// Unlike the saved copies of StepFileCache, nothing is deleted to make room:
// workspaces can use these files.
class PartFileCache final : public ports::IPartFileCache
{
public:
    // Empty if there is no place for it, and then nothing can be extracted.
    static std::filesystem::path defaultFolder();

    explicit PartFileCache(const domain::v1::ModelCache& models, std::filesystem::path folder = defaultFolder())
        : m_models(models), m_folder(std::move(folder)) {}

    ports::ExtractResult extract(const std::string& modelHash, int nestedPart, ports::ExtractAs as,
        const std::function<void(float)>& progress) override;

private:
    const domain::v1::ModelCache& m_models;
    std::filesystem::path m_folder;
    std::mutex m_mutex;   // one at a time, because they can share files
};
