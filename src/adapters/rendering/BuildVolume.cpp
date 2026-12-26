#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

#include "adapters/rendering/BuildVolume.h"

#include <glm/gtc/type_ptr.hpp>

#include <initializer_list>
#include <stdexcept>
#include <string>

namespace {
    // Two triangles per side. The sides are numbered -X, +X, -Y, +Y, -Z, +Z.
    const char* k_sideVS = R"GLSL(
#version 330 core
uniform mat4 uViewProj;
uniform vec3 uBoxMin, uBoxMax;
out vec3 vWorldPos;
flat out vec3 vNormal;

const vec2 kCorners[6] = vec2[6](
    vec2(0, 0), vec2(1, 0), vec2(1, 1),
    vec2(0, 0), vec2(1, 1), vec2(0, 1));

void main() {
    int side = gl_VertexID / 6;
    int axis = side / 2;
    vec2 corner = kCorners[gl_VertexID % 6];

    vec3 pos, normal = vec3(0.0);
    pos[axis] = float(side % 2);
    pos[(axis + 1) % 3] = corner.x;
    pos[(axis + 2) % 3] = corner.y;
    normal[axis] = pos[axis] * 2.0 - 1.0;

    vNormal = normal;
    vWorldPos = mix(uBoxMin, uBoxMax, pos);
    gl_Position = uViewProj * vec4(vWorldPos, 1.0);
}
)GLSL";

    const char* k_sideFS = R"GLSL(
#version 330 core
in vec3 vWorldPos;
flat in vec3 vNormal;
uniform vec3 uCamPos, uBoxMin, uBoxMax, uColor;
uniform float uOpacity;
out vec4 FragColor;

const float k_haze = 0.00022;        // per mm of the box that is looked through
const float k_glass = 0.025;         // seen straight on
const float k_glassFlat = 0.22;      // more at a flat angle
const float k_shine = 0.07;          // soft streaks across the sides
const float k_borderGlow = 0.07;
const float k_borderWidth = 14.0;    // mm

// How far the view ray runs through the box before it gets to this far side.
float depthInBox(vec3 ray) {
    vec3 invRay = 1.0 / (ray + vec3(equal(ray, vec3(0.0))) * 1e-6);
    vec3 nearest = min((uBoxMin - uCamPos) * invRay, (uBoxMax - uCamPos) * invRay);
    float entry = max(max(nearest.x, nearest.y), max(nearest.z, 0.0));   // 0 inside the box
    return max(distance(vWorldPos, uCamPos) - entry, 0.0);
}

float distanceToBorder() {
    vec3 d = min(vWorldPos - uBoxMin, uBoxMax - vWorldPos) + abs(vNormal) * 1e6;
    return min(d.x, min(d.y, d.z));
}

void main() {
    vec3 ray = normalize(vWorldPos - uCamPos);
    float facing = dot(ray, vNormal);

    float alpha = 0.0;
    // The haze is drawn with the far sides, so parts stay clear: they hide
    // the side behind them, and the haze with it.
    if (facing > 0.0) alpha += 1.0 - exp(-k_haze * depthInBox(ray));

    if (vNormal.y > -0.5) {   // no glass on top of the plate
        float flatness = pow(1.0 - abs(facing), 3.0);
        alpha += k_glass + k_glassFlat * flatness;
        alpha += k_borderGlow * exp(-distanceToBorder() / k_borderWidth);

        // Two streaks, fixed to the view direction, so they slide over the
        // glass when the camera turns.
        if (facing < 0.0) {
            vec3 mirrored = reflect(ray, vNormal);
            float across = dot(mirrored, normalize(vec3(0.6, 0.7, 0.4)));
            float streaks = exp(-pow((across - 0.10) / 0.05, 2.0))
                + 0.6 * exp(-pow((across - 0.27) / 0.025, 2.0));
            alpha += k_shine * streaks;
        }
    }
    FragColor = vec4(uColor, clamp(alpha, 0.0, 1.0) * uOpacity);
}
)GLSL";

    // Each edge is a thin rectangle that faces the screen, like in
    // PartEdgeRenderer. Edges 0 to 3 run along X, 4 to 7 along Y, 8 to 11 along Z.
    const char* k_edgeVS = R"GLSL(
#version 330 core
uniform mat4 uViewProj;
uniform vec3 uCamPos, uBoxMin, uBoxMax;
uniform vec2 uViewport;
uniform float uWidth;
noperspective out float vDistance;   // from the middle of the line, in pixels
flat out float vStrength;

const vec2 kCorners[6] = vec2[6](
    vec2(0, -1), vec2(1, -1), vec2(1, 1),
    vec2(0, -1), vec2(1, 1), vec2(0, 1));

// Is the side at the low (0) or high (1) end of this axis turned to the camera?
bool isFront(int axis, float end) {
    return end > 0.5 ? uCamPos[axis] > uBoxMax[axis] : uCamPos[axis] < uBoxMin[axis];
}

void main() {
    vDistance = 0.0;
    vStrength = 0.0;
    gl_Position = vec4(2.0, 2.0, 2.0, 1.0);   // off screen, so nothing is drawn

    int edge = gl_VertexID / 6;
    int axis = edge / 4, axisU = (axis + 1) % 3, axisV = (axis + 2) % 3;
    vec3 from;
    from[axis] = 0.0;
    from[axisU] = float(edge % 2);
    from[axisV] = float((edge / 2) % 2);
    vec3 to = from;
    to[axis] = 1.0;

    // Edges at the back are seen through the glass.
    vStrength = isFront(axisU, from[axisU]) || isFront(axisV, from[axisV]) ? 0.75 : 0.35;

    vec4 a = uViewProj * vec4(mix(uBoxMin, uBoxMax, from), 1.0);
    vec4 b = uViewProj * vec4(mix(uBoxMin, uBoxMax, to), 1.0);

    // Cut off what is behind the camera, where the division by w is wrong.
    float nearA = a.z + a.w, nearB = b.z + b.w;
    if (nearA <= 0.0 && nearB <= 0.0) return;
    if (nearA < 0.0) a = mix(a, b, nearA / (nearA - nearB));
    else if (nearB < 0.0) b = mix(b, a, nearB / (nearB - nearA));

    vec2 along = (b.xy / b.w - a.xy / a.w) * 0.5 * uViewport;
    float len = length(along);
    along = len > 1e-4 ? along / len : vec2(1.0, 0.0);
    vec2 across = vec2(-along.y, along.x);

    vec2 corner = kCorners[gl_VertexID % 6];
    float halfWidth = 0.5 * uWidth + 0.5;     // half a pixel more for the soft border
    vec4 pos = corner.x < 0.5 ? a : b;
    pos.xy += across * corner.y * halfWidth * 2.0 / uViewport * pos.w;
    vDistance = corner.y * halfWidth;
    gl_Position = pos;
}
)GLSL";

    const char* k_edgeFS = R"GLSL(
#version 330 core
noperspective in float vDistance;
flat in float vStrength;
uniform vec3 uColor;
uniform float uWidth, uOpacity;
out vec4 FragColor;
void main() {
    float coverage = clamp(0.5 * uWidth + 0.5 - abs(vDistance), 0.0, 1.0);
    FragColor = vec4(uColor, coverage * vStrength * uOpacity);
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
            throw std::runtime_error(std::string("BuildVolume shader compile failed: ") + log);
        }
        return shader;
    }

    GLuint buildProgram(const char* vertexSource, const char* fragmentSource)
    {
        GLuint vs = compileShader(GL_VERTEX_SHADER, vertexSource);
        GLuint fs = 0;
        try { fs = compileShader(GL_FRAGMENT_SHADER, fragmentSource); }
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
            throw std::runtime_error(std::string("BuildVolume link failed: ") + log);
        }
        return program;
    }
}

BuildVolume::~BuildVolume()
{
    if (m_vao) glDeleteVertexArrays(1, &m_vao);
    if (m_sideProgram) glDeleteProgram(m_sideProgram);
    if (m_edgeProgram) glDeleteProgram(m_edgeProgram);
}

void BuildVolume::create()
{
    if (!m_sideProgram) m_sideProgram = buildProgram(k_sideVS, k_sideFS);
    if (!m_edgeProgram) m_edgeProgram = buildProgram(k_edgeVS, k_edgeFS);
    if (!m_vao) glGenVertexArrays(1, &m_vao);
}

void BuildVolume::begin(uint32_t width, uint32_t height, const domain::v1::RenderCameraContext& cameraContext)
{
    m_camPos = cameraContext.camPos;
    const glm::mat4 viewProj = cameraContext.proj * cameraContext.view;
    for (GLuint program : { m_sideProgram, m_edgeProgram })
    {
        glUseProgram(program);
        glUniformMatrix4fv(glGetUniformLocation(program, "uViewProj"), 1, GL_FALSE, glm::value_ptr(viewProj));
        glUniform3fv(glGetUniformLocation(program, "uCamPos"), 1, glm::value_ptr(m_camPos));
    }
    glUniform2f(glGetUniformLocation(m_edgeProgram, "uViewport"), (float)width, (float)height);
    glUniform1f(glGetUniformLocation(m_edgeProgram, "uWidth"), kEdgeWidthPixels);

    m_blendWasEnabled = glIsEnabled(GL_BLEND) == GL_TRUE;
    glEnable(GL_BLEND);
    // Leaves the alpha of the picture alone, because ImGui blends with it.
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
    glDepthMask(GL_FALSE);
    glBindVertexArray(m_vao);
}

void BuildVolume::draw(glm::vec2 center, glm::vec2 size, float height, bool allPartsOnPlate, float opacity)
{
    if (!m_vao || opacity <= 0.0f) return;

    const glm::vec3 boxMin(center.x - size.x * 0.5f, 0.0f, center.y - size.y * 0.5f);
    const glm::vec3 boxMax(center.x + size.x * 0.5f, height, center.y + size.y * 0.5f);
    for (GLuint program : { m_edgeProgram, m_sideProgram })
    {
        glUseProgram(program);
        glUniform3fv(glGetUniformLocation(program, "uBoxMin"), 1, glm::value_ptr(boxMin));
        glUniform3fv(glGetUniformLocation(program, "uBoxMax"), 1, glm::value_ptr(boxMax));
        glUniform3fv(glGetUniformLocation(program, "uColor"), 1, glm::value_ptr(allPartsOnPlate ? kColor : kWarningColor));
        glUniform1f(glGetUniformLocation(program, "uOpacity"), opacity);
    }

    // The far sides first, then the near ones, which are in front of them.
    for (bool front : { false, true })
        for (int side = 0; side < 6; ++side)
        {
            const int axis = side / 2;
            const bool isFront = side % 2 ? m_camPos[axis] > boxMax[axis] : m_camPos[axis] < boxMin[axis];
            if (isFront == front) glDrawArrays(GL_TRIANGLES, side * 6, 6);
        }

    glUseProgram(m_edgeProgram);
    glDrawArrays(GL_TRIANGLES, 0, 12 * 6);
}

void BuildVolume::end()
{
    glBindVertexArray(0);
    glDepthMask(GL_TRUE);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    if (!m_blendWasEnabled) glDisable(GL_BLEND);
}
