#pragma once

// -----------------------------------------------------------------------
// BridgePhase.h - P6c, bridges
//
// A solid part with nothing or only infill below it is a bridge: its lines
// hang between the places that hold them. Over air, the lines take the
// direction in which both ends rest on something and the way across is short.
// Over infill they cross the lines below.
//
// Runs after SolidLayersPhase has split every layer of the part.
// -----------------------------------------------------------------------

#include "adapters/plugins/ToolpathEnginePlugin/LayerHeights.h"
#include "domain/InfillRegion.h"
#include "domain/Toolpath.h"
#include "domain/WallGenerationResult.h"
#include "rootstock/core/IConfigPort.h"

#include <vector>

namespace kinetica {

    class BridgePhase
    {
    public:
        explicit BridgePhase(const ports::IConfigPort& config);

        // Takes the bridges of every layer out of its solid parts and infill.
        // `layers` and `regions` are those of the whole part, from the bottom
        // up. A bridge also covers some infill and so holds the layer above it,
        // which is why the layers can't be done separately.
        void run(const std::vector<domain::v1::WallGenerationResult>& layers,
            std::vector<domain::v1::InfillRegion>& regions) const;

        // The lines for region.bridges.
        std::vector<domain::v1::ToolpathSegment> fill(const domain::v1::InfillRegion& region, float z) const;

    private:
        void run(const domain::v1::WallGenerationResult& wallsBelow, const domain::v1::InfillRegion& regionBelow,
            domain::v1::InfillRegion& region, int layerIndex) const;

        LayerHeights m_heights;
        float m_extrusionWidth = 0.0f;
        float m_density = 0.0f;   // of the infill, %
        float m_angle = 0.0f;     // of the infill, degrees
    };

} // namespace kinetica
