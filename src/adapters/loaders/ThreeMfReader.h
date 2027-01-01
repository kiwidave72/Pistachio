#pragma once

// -----------------------------------------------------------------------
// ThreeMfReader.h
//
// Reads 3MF files: a ZIP archive with the triangles, colors and names in XML.
// Most code wants adapters::loadPartMesh(), which also reads STL and STEP files
// and uses the cache. See docs/Pistachio-3MF.md.
// -----------------------------------------------------------------------

#include "ports/IStepReader.h"

#include <string>

namespace adapters {

    // Everything that the file places on the plate becomes one mesh, in millimetres
    // and in the coordinates of the file. The path is in the system encoding. Can
    // be called on any thread.
    ports::StepReadResult read3mf(const std::string& path);

}
