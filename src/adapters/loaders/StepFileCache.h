#pragma once

// -----------------------------------------------------------------------
// StepFileCache.h
//
// Reading a big STEP file takes minutes, almost all of it to work out the exact
// surfaces and make triangles of them. This keeps the result on disk, with the
// colors and the nested parts, so that it takes seconds the next time.
//
// The copies are in %LOCALAPPDATA%\Pistachio\StepCache, one for each STEP file,
// named after its hash. Any of them can be deleted: the STEP file is then read
// again. See "Saved copies" in docs/Pistachio-STEP.md.
// -----------------------------------------------------------------------

#include "domain/ModelCache.h"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>

namespace adapters {

    class StepFileCache
    {
    public:
        // Which result to look for. A copy is only used if all of it matches.
        struct Key
        {
            std::string fileHash;        // of the STEP file, from FolderScanner
            std::uintmax_t fileSize = 0; // same
            std::string readerVersion;   // ports::IStepReader::version()
        };

        // Empty if there is no place for it, and then nothing is saved or found.
        static std::filesystem::path defaultFolder();

        explicit StepFileCache(std::filesystem::path folder = defaultFolder()) : m_folder(std::move(folder)) {}

        // Null if there is no copy, or if it is damaged or from an earlier version. The
        // caller then reads the STEP file, and save() replaces the copy.
        // The name and location of the file are left empty.
        std::shared_ptr<domain::v1::Mesh> load(const Key& key) const;

        // Is there a copy of this file that load() can't use, because it is from another
        // version of Pistachio or of the reader? Quick, only reads the start of it.
        bool isOutdated(const Key& key) const;

        // Also deletes the copies that were not used for longest, once all of
        // them together are over mostBytes.
        bool save(const Key& key, const domain::v1::Mesh& mesh, std::uintmax_t mostBytes = k_mostBytes) const;

    private:
        static constexpr std::uintmax_t k_mostBytes = 5'000'000'000;

        std::filesystem::path pathOf(const Key& key) const;
        void makeRoom(const std::filesystem::path& newest, std::uintmax_t mostBytes) const;

        std::filesystem::path m_folder;
    };

}
