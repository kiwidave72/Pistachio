#pragma once

#include "rootstock/core/IConfigPort.h"

namespace kinetica {

    // Registers the settings of this slicing engine: layers, walls, speed and
    // infill. The printer's own settings, such as the bed size and the nozzles,
    // come from the pistachio_application plugin.
    void registerSlicerSettings(ports::IConfigPort& config);

} // namespace kinetica
