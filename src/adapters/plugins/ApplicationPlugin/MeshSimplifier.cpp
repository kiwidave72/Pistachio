#include "adapters/plugins/ApplicationPlugin/MeshSimplifier.h"

#include "domain/MeshParts.h"

#include <meshoptimizer.h>

#include <glm/glm.hpp>

#include <cstddef>
#include <cstdint>
#include <vector>

using domain::v1::Mesh;
using domain::v1::Vertex;

namespace {
    // A copy with more triangles than this part of the original is not worth
    // the memory.
    constexpr float k_worthwhile = 0.8f;

    // Points with another color stay apart, so that the border between two
    // colors stays where it is.
    struct Point
    {
        glm::vec3 position{ 0.0f };
        domain::v1::VertexColor color{};
    };
    static_assert(sizeof(Point) == 16, "compared byte by byte, so without padding");

    // Simplifies the triangles from firstIndex up to endIndex, and adds the
    // corners of those that are left to `result`.
    void addSimplified(const Mesh& original, size_t firstIndex, size_t endIndex, float maxError,
        std::vector<Point>& result)
    {
        const size_t indexCount = endIndex - firstIndex;

        // STL files have no connections between triangles, and only triangles that
        // share their corners can be merged.
        const bool hasColors = original.colors.size() == original.vertices.size();
        std::vector<Point> corners;
        corners.reserve(indexCount);
        for (size_t i = firstIndex; i < endIndex; ++i)
        {
            const uint32_t index = original.indices[i];
            corners.push_back({ original.vertices[index].position,
                hasColors ? original.colors[index] : domain::v1::VertexColor{} });
        }

        std::vector<unsigned int> indices(indexCount);
        const size_t pointCount = meshopt_generateVertexRemap(indices.data(), nullptr, indexCount,
            corners.data(), corners.size(), sizeof(Point));
        std::vector<Point> points(pointCount);
        meshopt_remapVertexBuffer(points.data(), corners.data(), corners.size(), sizeof(Point), indices.data());

        // 0 triangles as the target, so that only the error decides when it stops.
        std::vector<unsigned int> simplified(indexCount);
        simplified.resize(meshopt_simplify(simplified.data(), indices.data(), indexCount,
            &points[0].position.x, pointCount, sizeof(Point), 0, maxError, meshopt_SimplifyErrorAbsolute, nullptr));

        // A part that is smaller than the error would disappear.
        if (simplified.empty()) simplified = indices;

        for (size_t i = 0; i + 2 < simplified.size(); i += 3)
        {
            const Point& a = points[simplified[i]];
            const Point& b = points[simplified[i + 1]];
            const Point& c = points[simplified[i + 2]];
            if (glm::length(glm::cross(b.position - a.position, c.position - a.position)) <= 0.0f) continue;
            result.insert(result.end(), { a, b, c });
        }
    }
}

std::shared_ptr<Mesh> simplifyMesh(const std::shared_ptr<Mesh>& original, float maxError)
{
    const size_t indexCount = original->indices.size();
    if (indexCount < 3 || indexCount % 3 != 0) return original;

    // Nested parts one by one, so that each of them can still be hidden.
    const std::vector<uint32_t> boundaries = domain::v1::partBoundaries(*original);
    std::vector<uint32_t> moved{ 0 };
    std::vector<Point> corners;
    for (size_t i = 0; i + 1 < boundaries.size(); ++i)
    {
        addSimplified(*original, boundaries[i], boundaries[i + 1], maxError, corners);
        moved.push_back(static_cast<uint32_t>(corners.size()));
    }
    if (corners.empty() || corners.size() > indexCount * k_worthwhile) return original;

    // Starts as an empty mesh, because copying the original would copy all of
    // its triangles too.
    Mesh header;
    header.Id = original->Id;
    header.name = original->name;
    header.fileName = original->fileName;
    header.fileLocation = original->fileLocation;
    header.bounds = original->bounds;
    header.center = original->center;
    header.cameradistance = original->cameradistance;
    header.radius = original->radius;
    header.parts = original->parts;
    header.partRanges = domain::v1::movedPartRanges(*original, boundaries, moved);
    auto mesh = domain::v1::createMesh(header);

    const bool hasColors = original->colors.size() == original->vertices.size();
    mesh->vertices.reserve(corners.size());
    mesh->indices.reserve(corners.size());
    if (hasColors) mesh->colors.reserve(corners.size());
    for (size_t i = 0; i < corners.size(); i += 3)
    {
        const glm::vec3 a = corners[i].position;
        const glm::vec3 normal = glm::normalize(glm::cross(corners[i + 1].position - a, corners[i + 2].position - a));
        for (size_t corner = i; corner < i + 3; ++corner)
        {
            mesh->indices.push_back(static_cast<uint32_t>(corner));
            Vertex vertex;
            vertex.position = corners[corner].position;
            vertex.normal = normal;
            mesh->vertices.push_back(vertex);
            if (hasColors) mesh->colors.push_back(corners[corner].color);
        }
    }
    return mesh;
}
