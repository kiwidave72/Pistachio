#pragma once

#include "domain/ModelCache.h"

#include <memory>

// A copy with fewer triangles, whose surface stays about maxError (in mm)
// or less away from the original. Has flat faces, like the meshes of the STL loader.
// Returns the original itself if the copy would hardly be smaller.
std::shared_ptr<domain::v1::Mesh> simplifyMesh(const std::shared_ptr<domain::v1::Mesh>& original, float maxError);
