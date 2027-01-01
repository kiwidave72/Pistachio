#pragma once

// -----------------------------------------------------------------------
// IStepReader.h
//
// Reads STEP files, which hold exact surfaces, into meshes. Implemented by the
// pistachio_step plugin, which is missing in builds without OpenCASCADE.
// Resolve it from core::ServiceRegistry at the point of use. Most code wants
// adapters::loadPartMesh(), which also reads STL and 3MF files and uses the cache.
// -----------------------------------------------------------------------

#include "domain/ModelCache.h"

#include <memory>
#include <string>

namespace ports {

    struct StepReadResult
    {
        std::shared_ptr<domain::v1::Mesh> mesh;   // null if it did not work

        // Why it did not work, in words for the user. Empty if it did.
        std::string problem;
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
    };

} // namespace ports
