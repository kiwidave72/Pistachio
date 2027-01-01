#pragma once

#include "adapters/rendering/RenderCameraContext.h"
#include "domain/ModelCache.h"   // BoundingBox

#include <glad/glad.h>
#include <glm/glm.hpp>

#include <string>

// The shader for parts and build plates, in the one-plate and the all-plates
// view. RenderModel::draw() sets the matrices, the light and the color.
//
// A build plate also has grid lines, calculated for each pixel instead of
// read from an image, so that they stay sharp at any zoom and fit any plate
// size. They start at the front left corner, where parts have position 0, 0.
//
// The top of a plate is also a little shiny, like satin metal: it reflects a
// soft light, and the parts that stand on it (see PlateReflection.h).
//
// Seen from below, a plate is see-through, so that the bottom of the parts
// shows (see drawSeeThroughPlate()).

inline constexpr float k_plateGridSpacing = 40.0f;   // mm

// Silver.
inline const glm::vec3 k_plateColor{ 0.92f, 0.93f, 0.95f };

inline constexpr const char* k_sceneVS = R"GLSL(
#version 330 core
layout(location=0) in vec3 aPos;
layout(location=1) in vec3 aNrm;
layout(location=2) in vec4 aColor;   // alpha 0 for no color
uniform mat4 uModel, uView, uProj;
uniform bool uMirrored;       // draws the reflection, upside down below the plate
out vec3 vNormal;
out vec4 vColor;
out vec3 vMeshPos;
out vec3 vWorldPos;           // never mirrored
void main() {
    vNormal = mat3(uModel) * aNrm;
    vColor = aColor;
    vMeshPos = aPos;
    vec4 world = uModel * vec4(aPos, 1.0);
    vWorldPos = world.xyz;
    if (uMirrored) world.y = -world.y;
    gl_Position = uProj * uView * world;
}
)GLSL";

// The surface of a build plate, which its plinth has too. For a fragment shader
// with vWorldPos, after its #version line.
inline const std::string k_plateSurfaceGLSL = R"GLSL(
in vec3 vWorldPos;
uniform vec3 uCamPos;
uniform bool uHasReflection;
uniform sampler2D uReflection;   // mirrored parts, color already multiplied by alpha
uniform vec2 uViewport;          // pixels

const float k_minLight = 0.55;   // for surfaces that face away from the light, and the top of the plates
const float k_partReflection = 0.30;       // seen from above, more at a flat angle
const float k_reflectionHeight = 70.0;     // mm, higher up a part reflects less
const float k_reflectionBlur = 0.003;      // of the height of the view
const vec3 k_lightColor = vec3(1.0, 0.99, 0.97);
const float k_lightReflection = 0.30;

// The parts mirrored in the plate, slightly blurred.
vec4 reflectedParts() {
    vec2 uv = gl_FragCoord.xy / uViewport;
    vec2 blur = k_reflectionBlur * vec2(uViewport.y / uViewport.x, 1.0);
    vec4 sum = vec4(0.0);
    for (int x = -2; x <= 2; ++x)
        for (int y = -2; y <= 2; ++y)
            sum += texture(uReflection, uv + 0.5 * vec2(x, y) * blur);
    return sum / 25.0;
}

// Adds what the shiny surface of a plate reflects to its own color.
vec3 addReflections(vec3 color, vec3 normal) {
    vec3 toCamera = normalize(uCamPos - vWorldPos);
    float flatness = pow(1.0 - clamp(dot(toCamera, normal), 0.0, 1.0), 3.0);

    // A long, soft lamp above the plate. It has a fixed place, so its
    // reflection moves over the plate when the camera does.
    vec3 mirrored = reflect(-toCamera, normal);
    float across = dot(mirrored, normalize(vec3(0.75, 0.0, 0.66))) + 0.45;
    float lamp = exp(-across * across / 0.03);
    color += k_lightColor * k_lightReflection * lamp * (0.6 + 0.4 * flatness);

    if (uHasReflection) {
        vec4 parts = reflectedParts() * (k_partReflection + 0.4 * flatness);
        color = color * (1.0 - parts.a) + parts.rgb;
    }
    return color;
}
)GLSL";

inline const std::string k_sceneFS = "#version 330 core\n" + k_plateSurfaceGLSL + R"GLSL(
in vec3 vNormal;
in vec4 vColor;
in vec3 vMeshPos;
uniform vec3 uLightDir, uBaseColor;
uniform float uMeshColors;    // how much the colors of the mesh itself show, 0 if it has none
uniform float uGhostFactor;
uniform float uOpacity = 1.0;
uniform float uGridSpacing;   // mm, 0 for no grid
uniform vec3 uGridOrigin;
uniform bool uMirrored;
out vec4 FragColor;

const float k_lineWidth = 0.6;      // mm, but never thinner than a pixel
const float k_lineDarkness = 0.55;

// 0 between the grid lines, 1 on them.
float gridLine() {
    vec2 pos = vMeshPos.xy - uGridOrigin.xy;
    vec2 pixel = max(fwidth(pos), vec2(1e-4));
    vec2 toLine = abs(fract(pos / uGridSpacing - 0.5) - 0.5) * uGridSpacing;
    vec2 halfWidth = 0.5 * max(vec2(k_lineWidth), pixel);
    vec2 line = 1.0 - smoothstep(halfWidth - 0.5 * pixel, halfWidth + 0.5 * pixel, toLine);
    // Fades out where the lines would run together, far away.
    line *= 1.0 - smoothstep(0.15, 0.5, pixel / uGridSpacing);
    return max(line.x, line.y);
}

void main() {
    if (uMirrored && vWorldPos.y < 0.0) discard;   // below the top of the plate

    // Floor raised from 0.2 -- surfaces facing away from the light (e.g. a
    // mostly-horizontal plate seen at a typical orbit angle) were regularly
    // landing at or near the old floor, whatever their color was.
    float diff = max(dot(normalize(vNormal), -normalize(uLightDir)), k_minLight);
    vec3 color = mix(uBaseColor, vColor.rgb, vColor.a * uMeshColors) * diff;
    if (uMirrored) {
        float alpha = uGhostFactor * exp(-vWorldPos.y / k_reflectionHeight);
        FragColor = vec4(color * alpha, alpha);
        return;
    }
    if (uGridSpacing > 0.0 && abs(vMeshPos.z - uGridOrigin.z) < 0.01) {   // only the top
        color *= 1.0 - k_lineDarkness * gridLine();
        color = addReflections(color, vec3(0.0, 1.0, 0.0));
    }
    FragColor = vec4(color, uGhostFactor * uOpacity);
}
)GLSL";

// For what is drawn next with this shader, which has to be a plate with these
// mesh bounds. The top is found by its height, because the normals of
// BuildPlate.stl point inwards.
inline void showPlateGrid(GLuint shader, const domain::v1::BoundingBox& plate)
{
    glUseProgram(shader);
    glUniform1f(glGetUniformLocation(shader, "uGridSpacing"), k_plateGridSpacing);
    glUniform3f(glGetUniformLocation(shader, "uGridOrigin"), plate.min.x, plate.min.y, plate.max.z);
}

inline void hidePlateGrid(GLuint shader)
{
    glUseProgram(shader);
    glUniform1f(glGetUniformLocation(shader, "uGridSpacing"), 0.0f);
}

// The top of the plates is at world Y = 0.
inline bool isPlateSeenFromBelow(const domain::v1::RenderCameraContext& cameraContext)
{
    return cameraContext.camPos.y < 0.0f;
}

// 1 from above, and less the further the camera is below the plate.
inline float plateOpacity(const domain::v1::RenderCameraContext& cameraContext)
{
    constexpr float k_opacity = 0.22f;
    constexpr float k_fadeHeight = 40.0f;   // mm that the camera moves until the plate is this clear
    return glm::mix(1.0f, k_opacity, glm::smoothstep(0.0f, k_fadeHeight, -cameraContext.camPos.y));
}

// Calls `draw` so that everything behind what it draws stays visible. Draw all
// the rest of the scene first.
template <typename Draw>
void drawSeeThrough(GLuint shader, float opacity, Draw draw)
{
    const bool blendWasEnabled = glIsEnabled(GL_BLEND) == GL_TRUE;
    glEnable(GL_BLEND);
    // Leaves the alpha of the picture alone, because ImGui blends with it.
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
    glUseProgram(shader);
    glUniform1f(glGetUniformLocation(shader, "uOpacity"), opacity);

    // Depth first, then color only for the nearest surface. Otherwise the
    // bottom, top and sides would all be blended over each other.
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    draw();
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDepthFunc(GL_LEQUAL);
    draw();
    glDepthFunc(GL_LESS);

    glUseProgram(shader);
    glUniform1f(glGetUniformLocation(shader, "uOpacity"), 1.0f);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    if (!blendWasEnabled) glDisable(GL_BLEND);
}

// For `draw` that draws one plate.
template <typename Draw>
void drawSeeThroughPlate(GLuint shader, const domain::v1::RenderCameraContext& cameraContext, Draw draw)
{
    drawSeeThrough(shader, plateOpacity(cameraContext), draw);
}
