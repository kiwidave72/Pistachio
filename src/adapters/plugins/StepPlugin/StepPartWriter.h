#pragma once

#include "ports/IStepReader.h"

namespace step {

    // See ports::IStepReader::saveParts(). Can throw.
    std::string saveParts(const std::string& path, const domain::v1::Mesh& mesh,
        const std::vector<ports::StepPart>& wanted, const std::function<void(std::size_t)>& saved);

}
