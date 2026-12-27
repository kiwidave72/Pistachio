#pragma once

// -----------------------------------------------------------------------
// IExternalSlicer.h
//
// A slicer that is a separate program, to compare with Pistachio's own engine
// (A/B testing). It writes a G-code file. It is not an ISlicingEngine, which
// makes the toolpath that Pistachio shows.
//
// Implemented by the pistachio_prusa plugin.
// Resolve it from core::ServiceRegistry at the point of use.
// -----------------------------------------------------------------------

#include "domain/WorkspaceStore.h"

#include <string>

namespace ports {

    struct ExternalSliceResult
    {
        // Why it did not work, in words for the user. Empty if it did.
        std::string problem;

        // Every setting that the slicer used, so that the test can be repeated.
        std::string settingsFile;
    };

    enum class ExternalSettings
    {
        // The slicer's own profile, unchanged.
        Own,

        // The same walls as Pistachio: our layer heights, line width and
        // number of walls, and nothing else is printed. For comparing walls.
        OurWallsOnly
    };

    class IExternalSlicer
    {
    public:
        virtual ~IExternalSlicer() = default;

        // The name of the program, for the user.
        virtual std::string name() const = 0;

        // Slices the plate without its hidden parts, and waits until that is
        // done. Can take minutes, so don't call it on the UI thread.
        // gcodeFile is UTF-8, has to end in .gcode, and is replaced if it
        // exists.
        virtual ExternalSliceResult slice(const domain::v1::WorkspaceStore& store, const std::string& buildPlateId,
            const std::string& gcodeFile, ExternalSettings settings) = 0;
    };

} // namespace ports
