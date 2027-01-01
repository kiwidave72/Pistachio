#pragma once
#include "adapters/rendering/RenderCameraContext.h"
#include <glad/glad.h>
#include <cstdint>

// The parts as mirrored by the top of the build plates, which is at world
// Y = 0. They are drawn upside down into a picture of their own, and the plate
// in SceneShader.h mixes that picture into its color.
//
// Each frame, before drawing the scene:
//     if (reflection.begin(shader, width, height, cameraContext))
//     {
//         ... draw the parts with the scene shader, but not the plates ...
//         reflection.end(shader);
//     }
class PlateReflection
{
public:
    PlateReflection() = default;
    ~PlateReflection();
    PlateReflection(const PlateReflection&) = delete;
    PlateReflection& operator=(const PlateReflection&) = delete;

    // False if there is nothing to draw, because the camera is below the
    // plates or the picture cannot be created. The plates then show only the
    // reflected light. Leaves another framebuffer bound, also when false.
    bool begin(GLuint shader, uint32_t width, uint32_t height, const domain::v1::RenderCameraContext& cameraContext);
    void end(GLuint shader);

    // Instead of begin() and end(), for a frame without mirrored parts.
    void skip(GLuint shader, uint32_t width, uint32_t height);

    // The mirrored parts of this frame, 0 if there are none.
    GLuint texture() const { return m_isDrawn ? m_colorTexture : 0; }

private:
    bool ensureFramebuffer(uint32_t width, uint32_t height);
    void destroyFramebuffer();

    bool m_isDrawn = false;   // in this frame
    uint32_t m_width = 0, m_height = 0;
    GLuint m_fbo = 0, m_colorTexture = 0, m_depthRenderbuffer = 0;
};
