#include "adapters/rendering/MeshEdges.h"

#include "domain/MeshParts.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <unordered_map>
#include <utility>

namespace {
    // Triangles thinner than this (mm) have no reliable normal.
    constexpr double kMinTriangleHeight = 1e-4;

    // Faces whose normals differ less than this (cosine, about 0.5 degrees)
    // are one flat face.
    constexpr float kFlatCosine = 0.99996f;

    struct PositionHash
    {
        size_t operator()(const glm::vec3& p) const noexcept
        {
            uint32_t bits[3];
            std::memcpy(bits, &p, sizeof(bits));
            uint64_t h = 14695981039346656037ull;
            for (uint32_t b : bits) { h ^= b; h *= 1099511628211ull; h ^= h >> 32; }
            return (size_t)h;
        }
    };

    struct EdgeFaces
    {
        glm::vec3 normalA{ 0.0f }, normalB{ 0.0f };
        int triangles = 0;   // all triangles with this edge
        int normals = 0;     // those with a reliable normal
    };

void addEdges(const domain::v1::Mesh& mesh, size_t firstIndex, size_t endIndex, std::vector<MeshEdge>& result)
{
    const size_t triangleCount = (endIndex - firstIndex) / 3;

    // The STL loader gives every triangle its own three vertices, so find out
    // which ones are the same point before looking for shared edges.
    std::unordered_map<glm::vec3, uint32_t, PositionHash> pointIds;
    pointIds.reserve(triangleCount);
    std::vector<glm::vec3> points;
    points.reserve(triangleCount);
    const auto pointAt = [&](size_t index)
        {
            const glm::vec3 p = mesh.vertices[mesh.indices[index]].position + 0.0f;   // turns -0 into 0, which hash differently
            const auto found = pointIds.emplace(p, (uint32_t)points.size());
            if (found.second) points.push_back(p);
            return found.first->second;
        };

    std::unordered_map<uint64_t, EdgeFaces> edges;
    edges.reserve(triangleCount * 3 / 2);
    double volume = 0.0;
    for (size_t t = 0; t < triangleCount; ++t)
    {
        const size_t corner = firstIndex + t * 3;
        const uint32_t ids[3] = { pointAt(corner), pointAt(corner + 1), pointAt(corner + 2) };
        const glm::dvec3 p0(points[ids[0]]), p1(points[ids[1]]), p2(points[ids[2]]);

        // From the corners and not from the file, where normals are often missing.
        const glm::dvec3 cross = glm::cross(p1 - p0, p2 - p0);
        const double area2 = glm::length(cross);
        const double longest = (std::max)({ glm::length(p1 - p0), glm::length(p2 - p1), glm::length(p0 - p2) });
        const bool hasNormal = area2 > longest * kMinTriangleHeight;
        const glm::vec3 normal = hasNormal ? glm::vec3(cross / area2) : glm::vec3(0.0f);
        volume += glm::dot(p0, glm::cross(p1, p2));

        for (int i = 0; i < 3; ++i)
        {
            uint32_t from = ids[i], to = ids[(i + 1) % 3];
            if (from == to) continue;
            if (from > to) std::swap(from, to);

            EdgeFaces& e = edges[((uint64_t)from << 32) | to];
            e.triangles++;
            if (!hasNormal) continue;
            if (e.normals == 0) e.normalA = e.normalB = normal;
            // More than two faces can meet at an edge: keep the sharpest pair.
            else if (glm::dot(e.normalA, normal) < glm::dot(e.normalA, e.normalB)) e.normalB = normal;
            e.normals++;
        }
    }

    // Some files have every triangle inside out. The shader skips edges that
    // face away from the camera, so the normals have to point outwards.
    const float outwards = volume < 0.0 ? -1.0f : 1.0f;

    for (const auto& entry : edges)
    {
        const EdgeFaces& e = entry.second;
        if (e.normals == 0) continue;

        const bool border = e.triangles == 1;   // a hole in the mesh
        if (!border && glm::dot(e.normalA, e.normalB) > kFlatCosine) continue;

        const glm::vec3 normalA = e.normalA * outwards;
        result.push_back({ points[(uint32_t)(entry.first >> 32)], points[(uint32_t)entry.first],
            normalA, border ? -normalA : e.normalB * outwards });
    }
}
}

std::vector<MeshEdge> buildMeshEdges(const domain::v1::Mesh& mesh, std::vector<uint32_t>& boundaries)
{
    std::vector<MeshEdge> result;
    const std::vector<uint32_t> places = domain::v1::partBoundaries(mesh);
    boundaries.assign(1, 0);
    for (size_t i = 0; i + 1 < places.size(); ++i)
    {
        addEdges(mesh, places[i], places[i + 1], result);
        boundaries.push_back((uint32_t)result.size());
    }
    return result;
}
