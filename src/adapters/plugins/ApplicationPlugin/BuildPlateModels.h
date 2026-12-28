#pragma once

#include "domain/ModelCache.h"
#include "domain/Workspace.h"
#include "rootstock/core/IConfigPort.h"

// Gives every build plate that has no mesh, or one of another size, a mesh of
// the size of its project's printer. The plate mesh is never serialized, so every
// deserialized workspace (load, undo and redo) needs this before a plate can
// be arranged or drawn.
void attachBuildPlateModels(domain::v1::Workspace& ws, domain::v1::ModelCache& cache, const ports::IConfigPort& config);

// Whether a plate has a mesh of another size than its project's printer.
bool hasOtherPlateSize(const domain::v1::Workspace& ws, const ports::IConfigPort& config);
