#pragma once

// -----------------------------------------------------------------------
// IStepReader.h
//
// Reads STEP files, which hold exact surfaces, into meshes, and saves parts of
// them as STEP files. Implemented by the
// pistachio_step plugin, which is missing in builds without OpenCASCADE.
// Resolve it from core::ServiceRegistry at the point of use. Most code wants
// adapters::loadPartMesh(), which also reads STL and 3MF files and uses the cache.
// -----------------------------------------------------------------------

#include "domain/ModelCache.h"

#include <cstddef>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace ports {

    struct StepReadResult
    {
        std::shared_ptr<domain::v1::Mesh> mesh;   // null if it did not work

        // Why it did not work, in words for the user. Empty if it did.
        std::string problem;
    };

    // A part to save as a STEP file.
    struct StepPart
    {
        int part = -1;                // its place in Mesh::parts, or -1 for the whole file
        bool isWithNested = false;    // or else only what is in no part nested in it
        std::filesystem::path file;   // where to save it
    };

    class IStepReader
    {
    public:
        virtual ~IStepReader() = default;

        // All bodies in the file become one mesh, in millimetres. The path is in
        // the system encoding, like in the STL loaders. Can take minutes for a
        // big assembly. Can be called on any thread, but reads one file at a time.
        virtual StepReadResult read(const std::string& path) = 0;

        // Different whenever the same file could give another mesh than before,
        // so that saved copies are not used any more. See adapters::StepFileCache.
        virtual std::string version() const = 0;

        // Saves parts of the STEP file that this mesh was read from as STEP files, with
        // the exact surfaces, names and colors. They are in their own coordinates,
        // without MeshPart::placement. The same part always gives the same bytes. Reads
        // the STEP file again, but without the slow step of making triangles. Calls
        // saved with the index of each one. Returns why it did not work, in words for
        // the user, or an empty text.
        virtual std::string saveParts(const std::string& path, const domain::v1::Mesh& mesh,
            const std::vector<StepPart>& wanted, const std::function<void(std::size_t)>& saved) = 0;
    };

} // namespace ports
