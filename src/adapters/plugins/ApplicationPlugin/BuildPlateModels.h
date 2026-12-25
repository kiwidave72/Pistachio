#pragma once

#include "domain/ModelCache.h"
#include "domain/Workspace.h"

#include <glm/glm.hpp>

// Gives every build plate that has no mesh, or one of another size, a mesh of
// this width and depth. The plate mesh is never serialized, so every
// deserialized workspace (load, undo and redo) needs this before a plate can
// be arranged or drawn.
void attachBuildPlateModels(domain::v1::Workspace& ws, domain::v1::ModelCache& cache, glm::vec2 size);

// Whether a plate has a mesh of another size.
bool hasOtherPlateSize(const domain::v1::Workspace& ws, glm::vec2 size);
