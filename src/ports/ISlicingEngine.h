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

#include "domain/WorkspaceStore.h"

#include <string>

namespace ports {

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
    };

} // namespace ports
