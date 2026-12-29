#pragma once
#include "domain/ModelCache.h"
#include <glad/glad.h>

// Puts the colors of the mesh in the vertex array that is bound now. Returns the
// buffer, or 0 if the mesh has no colors.
GLuint uploadMeshColors(const domain::v1::Mesh& mesh);

// A mesh on the graphics card, for SceneShader.h. Needs OpenGL to be loaded.
class MeshBuffers
{
public:
    explicit MeshBuffers(const domain::v1::Mesh& mesh);
    ~MeshBuffers();
    MeshBuffers(const MeshBuffers&) = delete;
    MeshBuffers& operator=(const MeshBuffers&) = delete;

    void draw() const;

private:
    GLuint m_vao = 0, m_vbo = 0, m_ebo = 0, m_colors = 0;
    GLsizei m_indexCount = 0;
};
