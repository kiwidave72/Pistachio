#include "adapters/plugins/ApplicationPlugin/MeshSimplifier.h"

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
}

std::shared_ptr<Mesh> simplifyMesh(const std::shared_ptr<Mesh>& original, float maxError)
{
    const size_t indexCount = original->indices.size();
    if (indexCount < 3 || indexCount % 3 != 0) return original;

    // STL files have no connections between triangles, and only triangles that
    // share their corners can be merged.
    const bool hasColors = original->colors.size() == original->vertices.size();
    std::vector<Point> corners;
    corners.reserve(indexCount);
    for (const uint32_t index : original->indices)
        corners.push_back({ original->vertices[index].position,
            hasColors ? original->colors[index] : domain::v1::VertexColor{} });

    std::vector<unsigned int> indices(indexCount);
    const size_t pointCount = meshopt_generateVertexRemap(indices.data(), nullptr, indexCount,
        corners.data(), corners.size(), sizeof(Point));
    std::vector<Point> points(pointCount);
    meshopt_remapVertexBuffer(points.data(), corners.data(), corners.size(), sizeof(Point), indices.data());

    // 0 triangles as the target, so that only the error decides when it stops.
    std::vector<unsigned int> simplified(indexCount);
    simplified.resize(meshopt_simplify(simplified.data(), indices.data(), indexCount,
        &points[0].position.x, pointCount, sizeof(Point), 0, maxError, meshopt_SimplifyErrorAbsolute, nullptr));

    if (simplified.empty() || simplified.size() > indexCount * k_worthwhile) return original;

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
    auto mesh = domain::v1::createMesh(header);

    mesh->vertices.reserve(simplified.size());
    mesh->indices.reserve(simplified.size());
    for (size_t i = 0; i < simplified.size(); i += 3)
    {
        const glm::vec3 a = points[simplified[i]].position;
        const glm::vec3 b = points[simplified[i + 1]].position;
        const glm::vec3 c = points[simplified[i + 2]].position;
        const glm::vec3 cross = glm::cross(b - a, c - a);
        const float length = glm::length(cross);
        if (length <= 0.0f) continue;

        for (const glm::vec3& position : { a, b, c })
        {
            mesh->indices.push_back(static_cast<uint32_t>(mesh->vertices.size()));
            Vertex vertex;
            vertex.position = position;
            vertex.normal = cross / length;
            mesh->vertices.push_back(vertex);
            if (hasColors) mesh->colors.push_back(points[simplified[i]].color);
        }
    }
    return mesh->indices.empty() ? original : mesh;
}
