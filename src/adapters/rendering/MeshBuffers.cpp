#include "adapters/rendering/MeshBuffers.h"

#include <cstddef>
#include <cstdint>
#include <iterator>
#include <map>

using domain::v1::Vertex;

namespace {

// Puts the colors of the mesh in the vertex array that is bound now. Returns the
// buffer, or 0 if the mesh has no colors.
GLuint uploadMeshColors(const domain::v1::Mesh& mesh)
{
    if (mesh.colors.empty() || mesh.colors.size() != mesh.vertices.size()) return 0;

    GLuint buffer = 0;
    glGenBuffers(1, &buffer);
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(mesh.colors.size() * sizeof(domain::v1::VertexColor)), mesh.colors.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(domain::v1::VertexColor), nullptr);
    return buffer;
}

}

std::shared_ptr<const MeshBuffers> MeshBuffers::shared(const std::shared_ptr<domain::v1::Mesh>& mesh)
{
    static std::map<std::weak_ptr<domain::v1::Mesh>, std::weak_ptr<const MeshBuffers>, std::owner_less<>> inUse;

    for (auto it = inUse.begin(); it != inUse.end();)
        it = it->second.expired() ? inUse.erase(it) : std::next(it);

    if (const auto found = inUse.find(mesh); found != inUse.end()) return found->second.lock();
    auto buffers = std::make_shared<const MeshBuffers>(*mesh);
    inUse.emplace(mesh, buffers);
    return buffers;
}

MeshBuffers::MeshBuffers(const domain::v1::Mesh& mesh)
    : m_indexCount((GLsizei)mesh.indices.size())
{
    glGenVertexArrays(1, &m_vao);
    glGenBuffers(1, &m_vbo);
    glGenBuffers(1, &m_ebo);

    glBindVertexArray(m_vao);
    glBindBuffer(GL_ARRAY_BUFFER, m_vbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(mesh.vertices.size() * sizeof(Vertex)), mesh.vertices.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m_ebo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)(mesh.indices.size() * sizeof(uint32_t)), mesh.indices.data(), GL_STATIC_DRAW);

    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)offsetof(Vertex, position));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)offsetof(Vertex, normal));
    m_colors = uploadMeshColors(mesh);
    glBindVertexArray(0);
}

MeshBuffers::~MeshBuffers()
{
    glDeleteVertexArrays(1, &m_vao);
    glDeleteBuffers(1, &m_vbo);
    glDeleteBuffers(1, &m_ebo);
    if (m_colors) glDeleteBuffers(1, &m_colors);
}

void MeshBuffers::draw(const std::vector<domain::v1::IndexRange>& ranges) const
{
    glBindVertexArray(m_vao);
    for (const auto& range : ranges)
        glDrawElements(GL_TRIANGLES, (GLsizei)range.count, GL_UNSIGNED_INT, (void*)(range.first * sizeof(uint32_t)));
    glBindVertexArray(0);
}

void MeshBuffers::draw() const
{
    glBindVertexArray(m_vao);
    glDrawElements(GL_TRIANGLES, m_indexCount, GL_UNSIGNED_INT, nullptr);
    glBindVertexArray(0);
}
