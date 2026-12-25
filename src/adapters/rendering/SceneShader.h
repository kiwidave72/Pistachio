#pragma once

#include "domain/ModelCache.h"   // BoundingBox

#include <glad/glad.h>

// The shader for parts and build plates, in the one-plate and the all-plates
// view. RenderModel::draw() sets the matrices, the light and the color.
//
// A build plate also has grid lines, calculated for each pixel instead of
// read from an image, so that they stay sharp at any zoom and fit any plate
// size. They start at the front left corner, where parts have position 0, 0.

inline constexpr float k_plateGridSpacing = 20.0f;   // mm

inline constexpr const char* k_sceneVS = R"GLSL(
#version 330 core
layout(location=0) in vec3 aPos;
layout(location=1) in vec3 aNrm;
uniform mat4 uModel, uView, uProj;
out vec3 vNormal;
out vec3 vMeshPos;
void main() {
    vNormal = mat3(uModel) * aNrm;
    vMeshPos = aPos;
    gl_Position = uProj * uView * uModel * vec4(aPos, 1.0);
}
)GLSL";

inline constexpr const char* k_sceneFS = R"GLSL(
#version 330 core
in vec3 vNormal;
in vec3 vMeshPos;
uniform vec3 uCamPos, uLightDir, uBaseColor;
uniform float uGhostFactor;
uniform float uGridSpacing;   // mm, 0 for no grid
uniform vec3 uGridOrigin;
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
    // Floor raised from 0.2 -- surfaces facing away from the light (e.g. a
    // mostly-horizontal plate seen at a typical orbit angle) were regularly
    // landing at or near the old floor, whatever their color was.
    float diff = max(dot(normalize(vNormal), -normalize(uLightDir)), 0.55);
    vec3 color = uBaseColor * diff;
    if (uGridSpacing > 0.0 && abs(vMeshPos.z - uGridOrigin.z) < 0.01)   // only the top
        color *= 1.0 - k_lineDarkness * gridLine();
    FragColor = vec4(color, uGhostFactor);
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
