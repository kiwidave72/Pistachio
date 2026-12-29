#pragma once

// -----------------------------------------------------------------------
// PartMeshLoader.h
//
// Every kind of file that a part can come from, STL and STEP, behind one
// function.
// -----------------------------------------------------------------------

#include "adapters/scanning/FolderScanner.h"
#include "domain/ModelCache.h"
#include "rootstock/core/IConfigPort.h"
#include "rootstock/core/ServiceRegistry.h"

#include <filesystem>
#include <memory>
#include <string>

namespace adapters {

    bool isStepFile(const std::filesystem::path& path);

    // STL or STEP, by the end of the name.
    bool isPartFile(const std::filesystem::path& path);

    // Makes the scanner find STEP files as well as STL files.
    scanning::ScanOptions partFileOptions();

    // From the cache, or else from the file, and then it is put in the cache.
    // Null if the file can't be read, and then problem says why, in words for
    // the user. The path is in the system encoding. The hash is that of the file,
    // from FolderScanner. It finds the saved copy of a STEP file, see StepFileCache.
    std::shared_ptr<domain::v1::Mesh> loadPartMesh(const std::string& path, const std::string& fileHash,
        domain::v1::ModelCache& cache, const core::ServiceRegistry& services, std::string* problem = nullptr);

    // Switches the saved copies of STEP files on and off.
    void registerPartFileSettings(ports::IConfigPort& config);

}
