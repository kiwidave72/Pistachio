#pragma once
#include "adapters/rendering/FontFace.h"
#include "adapters/rendering/RenderCameraContext.h"
#include <glad/glad.h>
#include <glm/glm.hpp>
#include <array>
#include <string>
#include <unordered_map>

// The plinth of a build plate, with the name of the plate. It is a white
// trapezoid that slopes down from the edge of the plate to the viewer, on the
// side that is nearest in the default view. Its top is as wide as the plate
// and grows on both sides for a longer name, up to a maximum. Then the name is
// wrapped and the plinth gets deeper. It is only drawn, so it cannot be
// selected.
//
// Shape is all that the drawing knows about the form, so that a 3D model can
// take the place of the trapezoid and still get the name in the right spot.
//
// Draw it after the parts and the plates.
class PlatePlinths
{
public:
    static inline const glm::vec3 kColor{ 1.0f };
    static inline const glm::vec3 kTextColor{ 0.65f, 0.35f, 0.85f };   // like new parts

    // In mm.
    static constexpr float kFontSize = 32.0f;   // capital letters are 0.7 of this
    static constexpr float kSideMargin = 10.0f; // next to the name
    static constexpr float kEdgeMargin = 5.0f;  // above and below the name
    static constexpr float kMaxGrowth = 25.0f;  // how far the top can reach past the plate, on each side
    static constexpr float kFlare = 20.0f;      // how much further the bottom reaches, on each side
    static constexpr int kMaxLines = 3;
    static constexpr float kTiltDegrees = 35.0f;

    // Plates next to each other need this much room, so that their plinths
    // stay apart.
    static constexpr float kMinPlateGap = 2.0f * (kMaxGrowth + kFlare);

    PlatePlinths() = default;
    ~PlatePlinths();
    PlatePlinths(const PlatePlinths&) = delete;
    PlatePlinths& operator=(const PlatePlinths&) = delete;

    // Needs OpenGL to be loaded. Throws std::runtime_error if a shader fails.
    // Without the font there are no plinths, but that is not an error.
    void create();

    // The corners of a plate's plinth in the world, for cameras that have to
    // show it. Does not need OpenGL. `center` and `size` are those of the
    // plate, along world X and Z.
    std::array<glm::vec3, 4> corners(const std::string& name, glm::vec2 center, glm::vec2 size);

    void begin(const domain::v1::RenderCameraContext& cameraContext);
    void draw(const std::string& name, glm::vec2 center, glm::vec2 size, float opacity = 1.0f);
    void end();

private:
    // The front of the plinth, a trapezoid. Sizes in mm.
    struct Shape
    {
        glm::vec3 top;      // middle of the edge at the plate
        glm::vec3 down;     // from there along the face, length 1
        float topWidth, bottomWidth, depth;
    };
    static Shape shapeFor(glm::vec2 textSize, glm::vec2 center, glm::vec2 size);

    struct Label
    {
        GLuint texture = 0;         // 0 if there is nothing to draw
        glm::vec2 size{ 0.0f };     // mm, along and across the text
        bool used = false;          // in this frame
    };
    const Label& labelFor(const std::string& text, int maxWidth);
    bool ensureFont();

    FontFace m_font;
    bool m_triedFont = false, m_hasFont = false;
    std::unordered_map<std::string, Label> m_labels;   // by text and maximum width

    GLuint m_program = 0;
    GLuint m_vao = 0;   // empty, the shader calculates the corners
    bool m_blendWasEnabled = false;
    glm::vec3 m_camPos{ 0.0f };
    float m_belowOpacity = 1.0f;   // less when the camera is below the plate
};
