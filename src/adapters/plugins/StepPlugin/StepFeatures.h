#pragma once

#include "domain/ComponentFeatures.h"

#include <string>

namespace step {

    // See ports::IComponentFeatureReader. Can throw what OpenCASCADE throws.
    std::string readFeatures(const std::string& path, domain::v1::ComponentFile& file);

}
