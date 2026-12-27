#pragma once

// -----------------------------------------------------------------------
// SolidLayersPhase.h - P6c, solid top and bottom layers
//
// Splits the space inside the walls of a layer into parts to fill completely
// and a rest for infill, and keeps both beside the innermost wall. A part is solid if one of the next layers above or
// below has no material or a wall there, because it is then close to a surface.
// -----------------------------------------------------------------------

#include "adapters/plugins/ToolpathEnginePlugin/LayerHeights.h"
#include "domain/InfillRegion.h"
#include "domain/Toolpath.h"
#include "domain/WallGenerationResult.h"
#include "rootstock/core/IConfigPort.h"

#include <vector>

namespace kinetica {

    class SolidLayersPhase
    {
    public:
        explicit SolidLayersPhase(const ports::IConfigPort& config);

        // Moves the solid parts of the region out of region.polygons. `layers`
        // are all layers of the part, from the bottom up.
        void run(const std::vector<domain::v1::WallGenerationResult>& layers, size_t layerIndex,
            domain::v1::InfillRegion& region) const;

        // The lines for region.solid and region.topSkin.
        std::vector<domain::v1::ToolpathSegment> fill(const domain::v1::InfillRegion& region,
            int layerIndex, float z) const;

    private:
        float spacing(size_t layerIndex) const;

        int m_topLayers = 0;
        int m_bottomLayers = 0;
        LayerHeights m_heights;
        float m_extrusionWidth = 0.0f;
        float m_angle = 0.0f;
    };

} // namespace kinetica
