#pragma once
#include "adapters/rendering/FontFace.h"
#include "adapters/rendering/RenderCameraContext.h"
#include <glad/glad.h>
#include <glm/glm.hpp>
#include <array>
#include <cstdint>
#include <string>
#include <unordered_map>

// The plinth of a build plate: four planes that slope down and out from its
// bottom edges, with the color and the shine of the plate. The one on the side
// that is nearest in the default view has the name of the plate. A name that
// is wider than the plate is wrapped, and that plane gets deeper. The plinth is
// only drawn, so it cannot be selected.
//
// Face is all that the drawing knows about the form, so that a 3D model can
// take the place of the planes and still get the name in the right spot.
//
// Draw it after the parts and the plates.
class PlatePlinths
{
public:
    // The purple of new parts, darker or lighter so that it can be read on the
    // silver plates and on the blue one that is active in the all-plates view.
    static inline const glm::vec3 kTextOnLight{ 0.27f, 0.06f, 0.42f };
    static inline const glm::vec3 kTextOnDark{ 0.88f, 0.76f, 1.0f };

    // In mm.
    static constexpr float kFontSize = 32.0f;   // capital letters are 0.7 of this
    static constexpr float kSideMargin = 10.0f; // next to the name
    static constexpr float kEdgeMargin = 5.0f;  // above and below the name
    static constexpr float kDepth = 46.0f;      // along the slope, deeper in front for more than one line
    static constexpr int kMaxLines = 3;
    static constexpr float kTiltDegrees = 35.0f;

    // Plates next to each other need this much room, so that their plinths
    // stay apart. 0.82 is the cosine of the tilt, rounded up.
    static constexpr float kMinPlateGap = 2.0f * 0.82f * kDepth;

    // Center and size along world X, Y and Z. The top of a plate is at Y = 0.
    struct Plate
    {
        std::string name;
        glm::vec2 center{ 0.0f };   // X and Z
        glm::vec3 size{ 0.0f };
        glm::vec3 color{ 1.0f };
        float opacity = 1.0f;
    };

    PlatePlinths() = default;
    ~PlatePlinths();
    PlatePlinths(const PlatePlinths&) = delete;
    PlatePlinths& operator=(const PlatePlinths&) = delete;

    // Needs OpenGL to be loaded. Throws std::runtime_error if a shader fails.
    // Without the font the plinths have no names, but that is not an error.
    void create();

    // Longer names end with dots. Call it before the first frame.
    void setMaxLines(int lines) { m_maxLines = lines; }

    // The corners of the plane with the name in the world, for cameras that
    // have to show it. Does not need OpenGL.
    std::array<glm::vec3, 4> frontCorners(const Plate& plate);

    // `reflection` is the texture with the mirrored parts, or 0.
    void begin(uint32_t width, uint32_t height, const domain::v1::RenderCameraContext& cameraContext, GLuint reflection);
    void draw(const Plate& plate);
    void end();

private:
    // One plane of the plinth, a trapezoid. Sizes in mm.
    struct Face
    {
        glm::vec3 top;           // middle of the edge at the plate
        glm::vec3 right, down;   // along the face, seen from outside, length 1
        float topWidth, bottomWidth, depth;
    };
    static std::array<Face, 4> facesFor(const Plate& plate);   // the first one gets the name
    static float frontDepth(glm::vec2 textSize);
    void drawPart(const Face& face, float from, float to, float fromWidth, float toWidth);

    struct Label
    {
        GLuint texture = 0;         // 0 if there is nothing to draw
        glm::vec2 size{ 0.0f };     // mm, along and across the text
        bool used = false;          // in this frame
    };
    const Label& labelFor(const std::string& text, int maxWidth);
    bool ensureFont();

    FontFace m_font;
    int m_maxLines = kMaxLines;
    bool m_triedFont = false, m_hasFont = false;
    std::unordered_map<std::string, Label> m_labels;   // by text and maximum width

    GLuint m_program = 0;
    GLuint m_vao = 0;   // empty, the shader calculates the corners
    bool m_blendWasEnabled = false;
    glm::vec3 m_camPos{ 0.0f };
    float m_belowOpacity = 1.0f;   // less when the camera is below the plate
};
