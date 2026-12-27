#pragma once

// -----------------------------------------------------------------------
// ISliceService.h
//
// Slices a build plate. Everything that wants a plate sliced calls this: the
// UI, the command line, and other plugins. Implemented by the
// pistachio_application plugin, which decides if the plate can be sliced and
// leaves the slicing to the ports::ISlicingEngine that is loaded.
// Resolve it from core::ServiceRegistry at the point of use.
// -----------------------------------------------------------------------

#include "domain/WorkspaceStore.h"
#include "ports/ISlicingEngine.h"

#include <string>

namespace ports {

    class ISliceService
    {
    public:
        virtual ~ISliceService() = default;

        // Why this plate can't be sliced, in words for the user. Empty if it
        // can be. A plate without parts can be sliced, and gives an empty
        // toolpath.
        virtual std::string whyNot(const domain::v1::WorkspaceStore& store, const std::string& buildPlateId) const = 0;

        // Starts slicing the plate in the background, without its hidden
        // parts. Returns whyNot(), and starts nothing, if that is not empty.
        // See ISlicingEngine for how the result arrives.
        virtual std::string start(const domain::v1::WorkspaceStore& store, const std::string& buildPlateId) = 0;

        // The same, but gives the result to onResult instead of showing it.
        // onResult is not called if this returns a reason.
        virtual std::string start(const domain::v1::WorkspaceStore& store, const std::string& buildPlateId,
            SliceCallback onResult) = 0;
    };

} // namespace ports
