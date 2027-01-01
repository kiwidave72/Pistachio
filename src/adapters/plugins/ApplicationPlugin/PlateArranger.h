#pragma once

#include "domain/ModelCache.h"
#include "domain/Workspace.h"
#include "ports/IWorkspaceService.h"

#include <string>

// Where parts go that do not fit on the plate being arranged.
enum class Overflow
{
    AnyPlate,    // the project's other plates, then new ones
    OwnPlates,   // only new plates, named after this one
};

// What IWorkspaceService::arrange() does, see there. plate must be one of the
// project's build plates.
ports::ArrangeResult arrangeBuildPlate(domain::v1::Project& project, domain::v1::BuildPlate& plate,
    const domain::v1::ModelCache& cache, Overflow overflow = Overflow::AnyPlate);

// Adds an empty plate of the same size at the end of the project.
domain::v1::BuildPlate& addPlateLike(const domain::v1::BuildPlate& original, domain::v1::Project& project,
    const std::string& name, const std::string& label);

// "Skirts 2", or the next number that is not in use, counting from number.
std::string numberedPlateName(const domain::v1::Project& project, const std::string& base, size_t number);
