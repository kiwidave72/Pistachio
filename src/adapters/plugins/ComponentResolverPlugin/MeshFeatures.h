#pragma once

// -----------------------------------------------------------------------
// MeshFeatures.h
//
// Finds the flat faces and round holes of STL and 3MF files. They only have
// triangles, but most parts that people share are not available as anything else.
// -----------------------------------------------------------------------

#include "domain/ComponentFeatures.h"

#include <string>
#include <vector>

namespace resolver {

    // Different whenever the same file could give another result than before.
    constexpr const char* k_meshFeaturesVersion = "mesh 1";

    // Three corners for each triangle.
    domain::v1::PartShape describeTriangles(const std::vector<glm::dvec3>& corners);

    // The path is in the system encoding. Returns why it did not work, in words for the
    // user, or an empty text.
    std::string readMeshFeatures(const std::string& path, domain::v1::ComponentFile& file);

}
