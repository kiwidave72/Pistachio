#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

#include "adapters/rendering/PartEdgeRenderer.h"
#include "adapters/rendering/MeshEdges.h"
#include "domain/MeshParts.h"

#include <glm/gtc/type_ptr.hpp>

#include <cmath>
#include <cstddef>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
    // Draws one edge per instance as a thin rectangle that faces the screen,
    // because OpenGL core profiles only have to support lines 1 pixel wide.
    const char* k_vs = R"GLSL(
#version 330 core
layout(location=0) in vec3 aA;
layout(location=1) in vec3 aB;
layout(location=2) in vec3 aNormalA;
layout(location=3) in vec3 aNormalB;
uniform mat4 uModelViewProj;
uniform vec3 uCamPosLocal;
uniform vec2 uViewport;
uniform float uWidth, uSharpCosine;
noperspective out float vDistance;   // from the middle of the line, in pixels

const vec2 kCorners[6] = vec2[6](
    vec2(0, -1), vec2(1, -1), vec2(1, 1),
    vec2(0, -1), vec2(1, 1), vec2(0, 1));

void main() {
    vDistance = 0.0;
    gl_Position = vec4(2.0, 2.0, 2.0, 1.0);   // off screen, so nothing is drawn

    vec3 toCamera = uCamPosLocal - aA;
    bool frontA = dot(aNormalA, toCamera) > 0.0;
    bool frontB = dot(aNormalB, toCamera) > 0.0;
    if (!frontA && !frontB) return;

    bool outline = frontA != frontB;
    bool sharp = dot(aNormalA, aNormalB) < uSharpCosine;
    if (!outline && !sharp) return;

    vec4 a = uModelViewProj * vec4(aA, 1.0);
    vec4 b = uModelViewProj * vec4(aB, 1.0);

    // Cut off what is behind the camera, where the division by w is wrong.
    float nearA = a.z + a.w, nearB = b.z + b.w;
    if (nearA <= 0.0 && nearB <= 0.0) return;
    if (nearA < 0.0) a = mix(a, b, nearA / (nearA - nearB));
    else if (nearB < 0.0) b = mix(b, a, nearB / (nearB - nearA));

    vec2 along = (b.xy / b.w - a.xy / a.w) * 0.5 * uViewport;
    float len = length(along);
    along = len > 1e-4 ? along / len : vec2(1.0, 0.0);
    vec2 across = vec2(-along.y, along.x);

    vec2 corner = kCorners[gl_VertexID];
    float halfWidth = 0.5 * uWidth + 0.5;     // half a pixel more for the soft border
    vec2 pixels = across * corner.y * halfWidth
        + along * (corner.x * 2.0 - 1.0) * 0.5 * uWidth;   // longer, to close corners

    vec4 pos = corner.x < 0.5 ? a : b;
    pos.xy += pixels * 2.0 / uViewport * pos.w;
    vDistance = corner.y * halfWidth;
    gl_Position = pos;
}
)GLSL";

    const char* k_fs = R"GLSL(
#version 330 core
noperspective in float vDistance;
uniform float uWidth;
uniform vec4 uColor;
out vec4 FragColor;
void main() {
    float coverage = clamp(0.5 * uWidth + 0.5 - abs(vDistance), 0.0, 1.0);
    FragColor = vec4(uColor.rgb, uColor.a * coverage);
}
)GLSL";

    GLuint compileShader(GLenum type, const char* source)
    {
        GLuint shader = glCreateShader(type);
        glShaderSource(shader, 1, &source, nullptr);
        glCompileShader(shader);
        GLint ok = 0;
        glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
        if (!ok)
        {
            char log[1024] = {};
            glGetShaderInfoLog(shader, sizeof(log), nullptr, log);
            glDeleteShader(shader);
            throw std::runtime_error(std::string("PartEdgeRenderer shader compile failed: ") + log);
        }
        return shader;
    }
}

PartEdgeRenderer::~PartEdgeRenderer()
{
    for (auto& entry : m_buffers)
    {
        glDeleteVertexArrays(1, &entry.second.vao);
        glDeleteBuffers(1, &entry.second.vbo);
    }
    if (m_program) glDeleteProgram(m_program);
}

void PartEdgeRenderer::create()
{
    if (m_program) return;

    GLuint vs = compileShader(GL_VERTEX_SHADER, k_vs);
    GLuint fs = 0;
    try { fs = compileShader(GL_FRAGMENT_SHADER, k_fs); }
    catch (...) { glDeleteShader(vs); throw; }

    GLuint program = glCreateProgram();
    glAttachShader(program, vs);
    glAttachShader(program, fs);
    glLinkProgram(program);
    glDeleteShader(vs);
    glDeleteShader(fs);

    GLint ok = 0;
    glGetProgramiv(program, GL_LINK_STATUS, &ok);
    if (!ok)
    {
        char log[1024] = {};
        glGetProgramInfoLog(program, sizeof(log), nullptr, log);
        glDeleteProgram(program);
        throw std::runtime_error(std::string("PartEdgeRenderer link failed: ") + log);
    }

    m_program = program;
    m_uModelViewProj = glGetUniformLocation(program, "uModelViewProj");
    m_uCamPosLocal = glGetUniformLocation(program, "uCamPosLocal");
    m_uViewport = glGetUniformLocation(program, "uViewport");
    m_uWidth = glGetUniformLocation(program, "uWidth");
    m_uSharpCosine = glGetUniformLocation(program, "uSharpCosine");
    m_uColor = glGetUniformLocation(program, "uColor");
}

void PartEdgeRenderer::beginSurfaces() const
{
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(2.0f, 2.0f);
}

void PartEdgeRenderer::endSurfaces() const
{
    glPolygonOffset(0.0f, 0.0f);
    glDisable(GL_POLYGON_OFFSET_FILL);
}

void PartEdgeRenderer::begin(uint32_t width, uint32_t height)
{
    // Free the edges of parts that are no longer loaded.
    for (auto it = m_buffers.begin(); it != m_buffers.end();)
    {
        if (!it->first.expired()) { ++it; continue; }
        glDeleteVertexArrays(1, &it->second.vao);
        glDeleteBuffers(1, &it->second.vbo);
        it = m_buffers.erase(it);
    }

    glUseProgram(m_program);
    glUniform2f(m_uViewport, (float)width, (float)height);
    glUniform1f(m_uWidth, kEdgeWidthPixels);
    glUniform1f(m_uSharpCosine, std::cos(glm::radians(kSharpAngleDegrees)));

    m_blendWasEnabled = glIsEnabled(GL_BLEND) == GL_TRUE;
    glEnable(GL_BLEND);
    // Leaves the alpha of the picture alone, because ImGui blends with it.
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
    glDepthMask(GL_FALSE);
}

void PartEdgeRenderer::draw(const std::shared_ptr<domain::v1::Mesh>& mesh, const glm::mat4& modelMatrix,
    const domain::v1::RenderCameraContext& cameraContext, float opacity, const std::set<int>& hiddenParts,
    int nestedPart)
{
    if (!m_program || !mesh || opacity <= 0.0f) return;

    const EdgeBuffer& buffer = bufferFor(mesh);
    if (buffer.edgeCount == 0) return;

    glm::mat4 modelViewProj = cameraContext.proj * cameraContext.view * modelMatrix;
    glm::vec3 camPosLocal(glm::inverse(modelMatrix) * glm::vec4(cameraContext.camPos, 1.0f));
    glUniformMatrix4fv(m_uModelViewProj, 1, GL_FALSE, glm::value_ptr(modelViewProj));
    glUniform3fv(m_uCamPosLocal, 1, glm::value_ptr(camPosLocal));
    glUniform4f(m_uColor, kEdgeColor.r, kEdgeColor.g, kEdgeColor.b, opacity);

    glBindVertexArray(buffer.vao);
    if (hiddenParts.empty() && nestedPart < 0)
    {
        glDrawArraysInstanced(GL_TRIANGLES, 0, 6, buffer.edgeCount);
        return;
    }
    glBindBuffer(GL_ARRAY_BUFFER, buffer.vbo);
    for (const auto& range : domain::v1::visibleRanges(mesh->parts, buffer.partRanges, (uint32_t)buffer.edgeCount, hiddenParts, nestedPart))
    {
        startAtEdge(range.first);
        glDrawArraysInstanced(GL_TRIANGLES, 0, 6, (GLsizei)range.count);
    }
    startAtEdge(0);
}

void PartEdgeRenderer::startAtEdge(size_t edge)
{
    // OpenGL 3.3 has no draw call that starts at another instance than the first.
    const size_t offsets[] = { offsetof(MeshEdge, a), offsetof(MeshEdge, b),
        offsetof(MeshEdge, normalA), offsetof(MeshEdge, normalB) };
    for (GLuint i = 0; i < (GLuint)std::size(offsets); ++i)
        glVertexAttribPointer(i, 3, GL_FLOAT, GL_FALSE, sizeof(MeshEdge), (void*)(edge * sizeof(MeshEdge) + offsets[i]));
}

void PartEdgeRenderer::end()
{
    glBindVertexArray(0);
    glDepthMask(GL_TRUE);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    if (!m_blendWasEnabled) glDisable(GL_BLEND);
}

const PartEdgeRenderer::EdgeBuffer& PartEdgeRenderer::bufferFor(const std::shared_ptr<domain::v1::Mesh>& mesh)
{
    auto found = m_buffers.find(mesh);
    if (found != m_buffers.end()) return found->second;

    std::vector<uint32_t> boundaries;
    const std::vector<MeshEdge> edges = buildMeshEdges(*mesh, boundaries);

    EdgeBuffer buffer;
    buffer.edgeCount = (GLsizei)edges.size();
    buffer.partRanges = domain::v1::movedPartRanges(*mesh, domain::v1::partBoundaries(*mesh), boundaries);
    glGenVertexArrays(1, &buffer.vao);
    glGenBuffers(1, &buffer.vbo);
    glBindVertexArray(buffer.vao);
    glBindBuffer(GL_ARRAY_BUFFER, buffer.vbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(edges.size() * sizeof(MeshEdge)), edges.data(), GL_STATIC_DRAW);

    startAtEdge(0);
    for (GLuint i = 0; i < 4; ++i)
    {
        glEnableVertexAttribArray(i);
        glVertexAttribDivisor(i, 1);
    }
    glBindVertexArray(0);

    return m_buffers.emplace(mesh, buffer).first->second;
}
