#pragma once

#include "domain/ComponentFeatures.h"

#include <filesystem>
#include <string>

namespace ports { class IComponentFeatureReader; }

// Reads the holes, pins and flat faces of CAD files, and keeps them on disk,
// because reading a big assembly takes minutes. The copies are in
// %LOCALAPPDATA%\Pistachio\ComponentCache, named after the hash of their file.
// Any of them can be deleted.
class FeatureStore
{
public:
    // Empty if there is no place for it, and then nothing is saved or found.
    static std::filesystem::path defaultFolder();

    explicit FeatureStore(std::filesystem::path folder = defaultFolder()) : m_folder(std::move(folder)) {}

    // A STEP file, or a ZIP file with one in it. Returns why it did not work, in
    // words for the user, or an empty text.
    std::string load(const std::string& path, ports::IComponentFeatureReader& reader, domain::v1::ComponentFile& file) const;

private:
    std::filesystem::path m_folder;
};
