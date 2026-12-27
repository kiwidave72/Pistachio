#pragma once

// -----------------------------------------------------------------------
// PolygonTools.h
//
// Clipper2 with our polygons and with distances in mm. Used by the phases that
// decide what is filled how.
// -----------------------------------------------------------------------

#include <clipper2/clipper.h>
#include <glm/glm.hpp>

#include <cmath>
#include <vector>

namespace kinetica {

    using Polygons = std::vector<std::vector<glm::vec3>>;

    constexpr double k_polygonScale = 100000.0;

    inline Clipper2Lib::Paths64 toPaths(const Polygons& polygons)
    {
        Clipper2Lib::Paths64 paths;
        paths.reserve(polygons.size());
        for (const auto& polygon : polygons)
        {
            Clipper2Lib::Path64 path;
            path.reserve(polygon.size());
            for (const auto& point : polygon)
                path.push_back(Clipper2Lib::Point64(
                    static_cast<int64_t>(std::llround(point.x * k_polygonScale)),
                    static_cast<int64_t>(std::llround(point.y * k_polygonScale))));
            paths.push_back(std::move(path));
        }
        return paths;
    }

    inline Polygons toPolygons(const Clipper2Lib::Paths64& paths, float z)
    {
        Polygons polygons;
        polygons.reserve(paths.size());
        for (const auto& path : paths)
        {
            std::vector<glm::vec3> polygon;
            polygon.reserve(path.size());
            for (const auto& point : path)
                polygon.push_back(glm::vec3(
                    static_cast<float>(point.x / k_polygonScale),
                    static_cast<float>(point.y / k_polygonScale), z));
            polygons.push_back(std::move(polygon));
        }
        return polygons;
    }

    // Outwards, or inwards if the distance is negative.
    inline Clipper2Lib::Paths64 offset(const Clipper2Lib::Paths64& paths, double distance)
    {
        return Clipper2Lib::InflatePaths(paths, distance * k_polygonScale, Clipper2Lib::JoinType::Miter,
            Clipper2Lib::EndType::Polygon);
    }

    // Leaves out the parts that are narrower than the width.
    inline Clipper2Lib::Paths64 withoutNarrowParts(const Clipper2Lib::Paths64& paths, double width)
    {
        return offset(offset(paths, -width / 2.0), width / 2.0);
    }

} // namespace kinetica
