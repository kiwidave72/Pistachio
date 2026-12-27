#pragma once

#include "domain/ModelCache.h"

#include <glm/glm.hpp>

#include <memory>

// The 3D model of a build plate, Assets/STL/BuildPlate.stl made to this width
// and depth in mm. Null if the file can't be read.
std::shared_ptr<domain::v1::Model> loadBuildPlateModel(domain::v1::ModelCache& cache, glm::vec2 size);
