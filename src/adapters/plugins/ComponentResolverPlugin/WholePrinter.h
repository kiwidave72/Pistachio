#pragma once

// A whole printer takes minutes to read, and is no toolhead or something that one
// goes on. This tells them apart by the names of their parts, which are in the text
// of a STEP file, so that it takes a second and not minutes.

#include "domain/ComponentFeatures.h"

#include <filesystem>

namespace resolver {

    // Add 1 when the same file could get another answer than before.
    constexpr int k_wholePrinterVersion = 1;

    // A STEP file, not a ZIP file. False if it can't be read.
    bool isWholePrinter(const std::filesystem::path& stepFile);
    // The same for a file that has been read.
    bool isWholePrinter(const domain::v1::ComponentFile& file);

}
