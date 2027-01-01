#pragma once

#include "domain/ModelCache.h"

#include <memory>

namespace ports {

    // Makes simplified copies of meshes, for drawing parts that are small on
    // screen. LOD stands for level of detail. The copies are only for drawing:
    // they are never put in the ModelCache, where slicing takes its meshes from.
    // Implemented by the pistachio_application plugin.
    class IMeshLodService
    {
    public:
        // How far the surface can be from the original, in mm. An estimate, it
        // can be up to about twice as much in a few places.
        static constexpr float k_maxError = 0.25f;

        virtual ~IMeshLodService() = default;

        // Null while the copy is not ready. The first call for a mesh starts
        // making it in the background. Returns the original itself if a copy
        // would hardly be smaller. Fast enough to call for every frame.
        virtual std::shared_ptr<domain::v1::Mesh> simplified(const std::shared_ptr<domain::v1::Mesh>& original) = 0;
    };

} // namespace ports
