#pragma once

#include "domain/ComponentFeatures.h"

#include <filesystem>
#include <string>

namespace ports { class IComponentFeatureReader; }

// Reads the holes, pins and flat faces of CAD files and STL and 3MF files, and keeps them on disk,
// because reading a big assembly takes minutes. The copies are in
// %LOCALAPPDATA%\Pistachio\ComponentCache, named after the hash of their file.
// Any of them can be deleted.
class FeatureStore
{
public:
    // Empty if there is no place for it, and then nothing is saved or found.
    static std::filesystem::path defaultFolder();

    explicit FeatureStore(std::filesystem::path folder = defaultFolder()) : m_folder(std::move(folder)) {}

    enum class Known { Nothing, Features, IsPrinter };
    // What can be said about a file, or a ZIP file with a STEP file in it, without reading
    // all of it: from its copy, or because it is a whole printer, see WholePrinter.h.
    // Takes seconds at most.
    Known find(const std::string& path, const ports::IComponentFeatureReader& reader, domain::v1::ComponentFile& file) const;

    // Reads the file, and saves what was found. Returns why it did not work, in words
    // for the user, or an empty text.
    std::string read(const std::string& path, ports::IComponentFeatureReader& reader, domain::v1::ComponentFile& file) const;

private:
    std::filesystem::path m_folder;
};
