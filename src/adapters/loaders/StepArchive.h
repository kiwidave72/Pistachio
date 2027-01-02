#pragma once

// -----------------------------------------------------------------------
// StepArchive.h
//
// Big CAD files are often shared as a ZIP file with one STEP file in it. This
// takes that file out, and finds the files that the component resolver can use.
// -----------------------------------------------------------------------

#include <cstdint>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace adapters {

    // A file that is deleted when it is no longer needed.
    struct TemporaryFile
    {
        TemporaryFile() = default;
        explicit TemporaryFile(std::filesystem::path file) : path(std::move(file)) {}
        ~TemporaryFile();
        TemporaryFile(const TemporaryFile&) = delete;
        TemporaryFile& operator=(const TemporaryFile&) = delete;

        std::filesystem::path path;   // empty if there is none
    };

    bool isZipFile(const std::filesystem::path& path);

    // Saves the biggest STEP file in a ZIP file as a temporary file. Returns why it
    // did not work, in words for the user, or an empty text.
    std::string unpackStep(const std::filesystem::path& archive, TemporaryFile& unpacked);

    // In bytes, of a STEP file or the one in a ZIP file. 0 if it can't be read.
    std::uintmax_t stepSize(const std::filesystem::path& path);

    // All STEP files in a folder and the folders in it, and the ZIP files with one in
    // them, in alphabetical order. Also the STL and 3MF files of what has no STEP files:
    // a git repository, or else each folder right in this one. Skips what can't be read
    // and hidden folders.
    std::vector<std::filesystem::path> findComponentFiles(const std::filesystem::path& folder);

}
