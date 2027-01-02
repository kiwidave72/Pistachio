#pragma once
#include "adapters/rendering/RenderCameraContext.h"
#include "domain/DataContext.h"
#include <glad/glad.h>
#include <glm/glm.hpp>
#include <cstdint>
#include <map>
#include <memory>
#include <set>
#include <vector>

// Draws the edges of parts as lines: sharp corners, and the outline of round
// shapes as seen from the camera. The build plate does not use this.
//
// Call beginSurfaces()/endSurfaces() around drawing the parts and the build
// plate, and begin()/draw()/end() for the edges once all of them are drawn.
class PartEdgeRenderer
{
public:
    static inline const glm::vec3 kEdgeColor{ 0.0f, 0.0f, 0.0f };
    static constexpr float kEdgeWidthPixels = 1.5f;
    static constexpr float kSharpAngleDegrees = 30.0f;

    PartEdgeRenderer() = default;
    ~PartEdgeRenderer();
    PartEdgeRenderer(const PartEdgeRenderer&) = delete;
    PartEdgeRenderer& operator=(const PartEdgeRenderer&) = delete;

    // Needs OpenGL to be loaded. Throws std::runtime_error if the shader fails.
    void create();

    // Moves the surfaces back a little in depth, so that lines on them are not
    // hidden by them. The build plate has to move along with the parts, or it
    // would cover the parts that are very thin.
    void beginSurfaces() const;
    void endSurfaces() const;

    void begin(uint32_t width, uint32_t height);
    // hiddenParts are nested parts of the mesh, as in ModelInstance. With
    // nestedPart, only the edges of that one are drawn.
    void draw(const std::shared_ptr<domain::v1::Mesh>& mesh, const glm::mat4& modelMatrix,
        const domain::v1::RenderCameraContext& cameraContext, float opacity, const std::set<int>& hiddenParts = {}, int nestedPart = -1);
    void end();

private:
    struct EdgeBuffer
    {
        GLuint vao = 0, vbo = 0;
        GLsizei edgeCount = 0;
        std::vector<domain::v1::IndexRange> partRanges;   // the edges of each of Mesh::parts
    };
    const EdgeBuffer& bufferFor(const std::shared_ptr<domain::v1::Mesh>& mesh);

    // Makes draw calls start with this edge. Needs the vertex array and buffer to be bound.
    static void startAtEdge(size_t edge);

    GLuint m_program = 0;
    GLint m_uModelViewProj = -1, m_uCamPosLocal = -1, m_uViewport = -1;
    GLint m_uWidth = -1, m_uSharpCosine = -1, m_uColor = -1;
    bool m_blendWasEnabled = false;

    // Shared by all copies of a part, and kept when the scene is laid out again.
    std::map<std::weak_ptr<domain::v1::Mesh>, EdgeBuffer, std::owner_less<>> m_buffers;
};
