#pragma once

// -----------------------------------------------------------------------
// Toolpath.h
//
// The shared geometric core for toolpath data — deliberately lean
// (geometry/motion only, no print settings, no start/end gcode). This is
// what makes it genuinely two-directional (only the temperatures and fan
// of a layer are kept with it, because they are planned with the speeds):
//   - GCodeToolpathLoader parses gcode text -> Toolpath (visualizer path)
//   - ToolpathEnginePlugin's P6 produces this same type as its output
//     (Kinetica pipeline path)
// Both feed the identical visualization pipeline (ribbon mesh, layer
// scrubber, camera) unchanged.
//
// No toolhead identity on ToolpathSegment/Toolpath itself — see
// ToolheadToolpath below for how multi-toolhead composes with this.
// -----------------------------------------------------------------------

#include "domain/ModelCache.h"    

#include <glm/glm.hpp>
#include <string>
#include <vector>

namespace domain::v1 {

    enum class ToolpathMoveType
    {
        Unknown,
        Perimeter,
        InnerWall,
        OuterWall,
        Infill,
        Skin,
        Support,
        Skirt,
        Travel,
        // Finer kinds, from slicers that tell them apart. New ones go at the
        // end, because toolpath files hold the number.
        TopSkin,
        Bridge,
        Ironing,
        GapFill,
        SupportInterface,
        WipeTower
    };

    struct ToolpathVertex
    {
        glm::vec3 position{ 0.0f, 0.0f, 0.0f };
        float feedRate = 0.0f;   // resolved, absolute mm/s
    };

    struct ToolpathSegment
    {
        ToolpathVertex start;
        ToolpathVertex end;
        float extrusionDelta = 0.0f;   // 0 = travel, >0 = mm of filament
        float extrusionWidth = 0.0f;   // resolved, absolute mm
        ToolpathMoveType moveType = ToolpathMoveType::Unknown;

        bool isExtruding() const { return extrusionDelta > 0.0f; }
    };

    // What the printer is set to while it prints a layer. All 0 if it is not
    // known, for example for a toolpath from a G-code file.
    struct LayerConditions
    {
        int nozzleTemperature = 0;   // C
        int bedTemperature = 0;
        int fanPercent = 0;          // of the fan that cools the print
        float printSeconds = 0.0f;   // for the printed lines at their feed rates, without travel
    };

    struct ToolpathLayer
    {
        float z = 0.0f;
        LayerConditions conditions;
        std::vector<ToolpathSegment> segments;
        std::vector<std::string> comments;   // raw, unrecognized gcode comments
    };

    class Toolpath
    {
    public:
        std::vector<ToolpathLayer> layers;
        BoundingBox bounds;

        int layerCount() const { return (int)layers.size(); }
    };

    // One Toolpath per toolhead, combined here — not a toolheadId field
    // on ToolpathSegment. Segments belonging to different toolheads
    // aren't really one continuous path; they're separate paths
    // interleaved with tool changes.
    struct ToolheadToolpath
    {
        std::string toolheadId;   // matches slicer.toolheads.N's namespace index, as a string
        Toolpath toolpath;
        float estimatedTime = 0.0f;
        float materialUsed = 0.0f;
    };

    // NOTE: MultiToolheadResult intentionally NOT included here yet —
    // per the design doc's explicit "REVISIT WHEN CODING P6" marker,
    // default to P6 returning std::vector<ToolheadToolpath> directly
    // unless a concrete need for the wrapper struct shows up.

} // namespace domain::v1