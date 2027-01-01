#pragma once
#include "domain/DataContext.h"
#include <glm/glm.hpp>
#include <cstdint>
#include <vector>

// One edge of a mesh with the normals of the two faces that meet there.
// Uploaded to the GPU as is, see PartEdgeRenderer.
struct MeshEdge
{
    glm::vec3 a, b;
    glm::vec3 normalA, normalB;   // opposite each other where only one face has this edge
};

// The edges that can be visible as a line: every one except those between two
// triangles of the same flat face. Which of them are drawn depends on the
// camera, so that is decided in the shader.
//
// Each piece of the mesh between two of the partBoundaries() is done on its own,
// so that nested parts that touch each other keep their own edges. `boundaries`
// gets the place in the result where each of those pieces starts, and the end.
std::vector<MeshEdge> buildMeshEdges(const domain::v1::Mesh& mesh, std::vector<uint32_t>& boundaries);
