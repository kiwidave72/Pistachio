#pragma once

#include "domain/ModelCache.h"
#include "domain/Workspace.h"

// Gives every build plate that has no mesh yet its mesh. The plate mesh is
// never serialized, so every deserialized workspace (load, undo and redo)
// needs this before a plate can be arranged or drawn.
void attachBuildPlateModels(domain::v1::Workspace& ws, domain::v1::ModelCache& cache);
