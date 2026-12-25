#pragma once

#include "domain/ModelCache.h"
#include "domain/Workspace.h"
#include "ports/IWorkspaceService.h"

// What IWorkspaceService::arrange() does, see there. plate must be one of the
// project's build plates.
ports::ArrangeResult arrangeBuildPlate(domain::v1::Project& project, domain::v1::BuildPlate& plate,
    const domain::v1::ModelCache& cache);
