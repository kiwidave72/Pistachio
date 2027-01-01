#pragma once
#include "domain/ModelCache.h"
#include <glad/glad.h>
#include <memory>
#include <vector>

// A mesh on the graphics card, for SceneShader.h. Needs OpenGL to be loaded.
class MeshBuffers
{
public:
    explicit MeshBuffers(const domain::v1::Mesh& mesh);
    ~MeshBuffers();
    MeshBuffers(const MeshBuffers&) = delete;
    MeshBuffers& operator=(const MeshBuffers&) = delete;

    // The one for this mesh, made if there is none in use. All copies of a part
    // share it.
    static std::shared_ptr<const MeshBuffers> shared(const std::shared_ptr<domain::v1::Mesh>& mesh);

    bool hasColors() const { return m_colors != 0; }

    void draw() const;
    // Only these indices.
    void draw(const std::vector<domain::v1::IndexRange>& ranges) const;

private:
    GLuint m_vao = 0, m_vbo = 0, m_ebo = 0, m_colors = 0;
    GLsizei m_indexCount = 0;
};
