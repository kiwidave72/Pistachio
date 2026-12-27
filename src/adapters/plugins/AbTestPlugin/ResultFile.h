#pragma once

#include "ports/IAbTestService.h"
#include "rootstock/core/IConfigPort.h"

#include <filesystem>

namespace abtest {

    // Pistachio's own slicing settings, for the result file.
    nlohmann::json slicingSettings(const ports::IConfigPort& config);

    // Saves the numbers of a test as JSON, without the toolpaths.
    // Throws std::runtime_error if the file can't be written.
    void saveResult(const ports::AbTestResult& result, const nlohmann::json& settings,
        const std::filesystem::path& file);

} // namespace abtest
