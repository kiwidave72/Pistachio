#pragma once

#include "rootstock/core/IConfigPort.h"

// Registers the settings that describe the printer: the bed, the toolheads and
// the filaments. They are here and not in a slicing plugin, because the build
// plates and every slicing plugin use them.
void registerPrinterSettings(ports::IConfigPort& config);
