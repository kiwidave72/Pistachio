#pragma once

// -----------------------------------------------------------------------
// IComponentFeatureReader.h
//
// Finds the holes, pins and flat faces of the parts in a CAD file. Implemented
// by the pistachio_step plugin, which is missing in builds without OpenCASCADE.
// Resolve it from core::ServiceRegistry at the point of use.
// -----------------------------------------------------------------------

#include "domain/ComponentFeatures.h"

#include <string>

namespace ports {

    class IComponentFeatureReader
    {
    public:
        virtual ~IComponentFeatureReader() = default;

        // The path is in the system encoding. Takes as long as opening the file, so
        // minutes for a big assembly. Can be called on any thread, but reads one file
        // at a time. Returns why it did not work, in words for the user, or an empty text.
        virtual std::string readFeatures(const std::string& path, domain::v1::ComponentFile& file) = 0;

        // Different whenever the same file could give another result than before.
        virtual std::string featureVersion() const = 0;
    };

} // namespace ports
