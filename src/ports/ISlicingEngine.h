#pragma once

// -----------------------------------------------------------------------
// ISlicingEngine.h
//
// What a slicing plugin implements: turns the parts on a build plate into a
// toolpath. Pistachio's own engine is the pistachio_kinetica plugin. Only one
// engine is used at a time, the last one registered in core::ServiceRegistry.
//
// To slice a plate, call ports::ISliceService instead. It checks first if
// the plate can be sliced.
// -----------------------------------------------------------------------

#include "domain/Toolpath.h"
#include "domain/WorkspaceStore.h"

#include <functional>
#include <string>

namespace ports {

    struct SliceResult
    {
        // Why it did not work, in words for the user. Empty if it did.
        std::string problem;
        domain::v1::Toolpath toolpath;
    };
    using SliceCallback = std::function<void(SliceResult)>;

    class ISlicingEngine
    {
    public:
        virtual ~ISlicingEngine() = default;

        // Starts slicing the plate as tasks of the TaskRunner, and returns
        // without waiting for them. Skips hidden parts.
        //
        // If it works, the engine puts the result in domain::v1::ToolpathStore
        // and publishes "toolpathStore.updated" on the UI thread. If not, the
        // task fails with the reason as its message, and nothing is published.
        virtual void start(const domain::v1::WorkspaceStore& store, const std::string& buildPlateId) = 0;

        // The same, but the result goes to onResult only, so what the app
        // shows stays as it is. It is called once, on the UI thread.
        virtual void start(const domain::v1::WorkspaceStore& store, const std::string& buildPlateId,
            SliceCallback onResult) = 0;
    };

} // namespace ports
