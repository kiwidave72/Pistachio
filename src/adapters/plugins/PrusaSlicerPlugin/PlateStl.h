#pragma once

#include "domain/ModelCache.h"
#include "domain/WorkspaceStore.h"

#include <filesystem>
#include <string>

namespace prusa {

    // Writes the visible parts of a plate as one binary STL, where they are on
    // the plate: the front left corner of the bed is 0, 0. Returns why it did
    // not work, or nothing.
    std::string savePlateAsStl(const domain::v1::WorkspaceStore& store, const domain::v1::ModelCache& cache,
        const std::string& buildPlateId, const std::filesystem::path& file);

} // namespace prusa
