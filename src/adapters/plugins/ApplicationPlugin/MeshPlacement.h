#pragma once

#include "domain/ModelCache.h"

// The height that puts the lowest point of a mesh on the plate. A mesh's
// own origin can be anywhere, for example at the top of the part. Ignores
// rotation and scale, as arrange does.
inline float restingHeight(const domain::v1::Mesh& mesh)
{
    return -mesh.bounds.min.z;
}
