#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

#include "adapters/rendering/PlatePlinths.h"
#include "adapters/rendering/SceneShader.h"

#include <glm/gtc/type_ptr.hpp>
#include <glm/trigonometric.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <stdexcept>

namespace {
    constexpr int k_fontPixels = 128;        // sharp until a name nearly fills the view
    constexpr float k_mmPerPixel = PlatePlinths::kFontSize / (float)k_fontPixels;

    constexpr float k_underlap = 2.0f;       // mm that the planes start under the plate, behind its rounded edge

    const char* k_plinthVS = R"GLSL(
#version 330 core
uniform mat4 uViewProj;
uniform vec3 uTop, uRight, uDown;   // middle of the top edge, and directions along the face
uniform vec2 uFrom, uTo;            // of the part to draw: depth along the face and width there, mm
out vec2 vPos;   // mm from uTop, along uRight and uDown
out vec3 vWorldPos;

const vec2 kCorners[6] = vec2[6](
    vec2(0, 0), vec2(1, 0), vec2(1, 1),
    vec2(0, 0), vec2(1, 1), vec2(0, 1));

void main() {
    vec2 corner = kCorners[gl_VertexID];
    vec2 edge = mix(uFrom, uTo, corner.y);
    vPos = vec2((corner.x - 0.5) * edge.y, edge.x);
    vWorldPos = uTop + uRight * vPos.x + uDown * vPos.y;
    gl_Position = uViewProj * vec4(vWorldPos, 1.0);
}
)GLSL";

    const std::string k_plinthFS = "#version 330 core\n" + k_plateSurfaceGLSL + R"GLSL(
in vec2 vPos;
uniform sampler2D uText;
uniform vec2 uTextSize;   // mm
uniform float uTextDepth;   // of the middle of the text
uniform bool uIsFront, uShowText;
uniform vec3 uColor, uTextColor, uNormal;
uniform float uOpacity;
out vec4 FragColor;
void main() {
    vec2 texCoord = (vPos - vec2(0.0, uTextDepth)) / uTextSize + 0.5;   // 0, 0 is the top left of the text
    // A little sharper than OpenGL would choose for a surface seen at an angle.
    float letter = texture(uText, texCoord, -0.5).r;
    if (!uShowText || any(lessThan(texCoord, vec2(0.0))) || any(greaterThan(texCoord, vec2(1.0)))) letter = 0.0;
    vec3 color = uColor * k_minLight;   // like the top of the plate
    // Nearly the normal of the plate, so that its reflections run on over the
    // plinth, with a small step that shows where the plinth bends.
    if (uIsFront) color = addReflections(color, normalize(mix(vec3(0.0, 1.0, 0.0), uNormal, 0.25)));
    FragColor = vec4(mix(color, uTextColor, letter), uOpacity);
}
)GLSL";

    // Plates without a name are called the same in the parts tree.
    std::string shownName(const std::string& name)
    {
        return name.empty() ? "Build Plate" : name;
    }

    // Pixels that a line of text can use on the plinth of a plate this wide.
    int maxTextWidth(float plateWidth)
    {
        return (int)((plateWidth - 2.0f * PlatePlinths::kSideMargin) / k_mmPerPixel);
    }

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
            throw std::runtime_error(std::string("PlatePlinths shader compile failed: ") + log);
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
            throw std::runtime_error(std::string("PlatePlinths link failed: ") + log);
        }
        return program;
    }

    GLuint createTexture(const TextImage& image)
    {
        GLint alignment = 4;
        glGetIntegerv(GL_UNPACK_ALIGNMENT, &alignment);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);

        GLuint texture = 0;
        glGenTextures(1, &texture);
        glBindTexture(GL_TEXTURE_2D, texture);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, image.width, image.height, 0, GL_RED, GL_UNSIGNED_BYTE, image.pixels.data());
        glGenerateMipmap(GL_TEXTURE_2D);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

        glPixelStorei(GL_UNPACK_ALIGNMENT, alignment);
        return texture;
    }
}

PlatePlinths::~PlatePlinths()
{
    for (auto& [text, label] : m_labels)
        if (label.texture) glDeleteTextures(1, &label.texture);
    if (m_vao) glDeleteVertexArrays(1, &m_vao);
    if (m_program) glDeleteProgram(m_program);
}

void PlatePlinths::create()
{
    if (!m_program) m_program = buildProgram(k_plinthVS, k_plinthFS.c_str());
    if (!m_vao) glGenVertexArrays(1, &m_vao);
    ensureFont();
}

bool PlatePlinths::ensureFont()
{
    if (!m_triedFont)
    {
        m_triedFont = true;
        const std::string path = FontFace::arialPath();
        m_hasFont = m_font.load(path);
        if (!m_hasFont) printf("[PlatePlinths] cannot read %s, plinths will have no names\n", path.c_str());
    }
    return m_hasFont;
}

std::array<PlatePlinths::Face, 4> PlatePlinths::facesFor(const Plate& plate)
{
    const float tilt = glm::radians(kTiltDegrees);
    const glm::vec3 up(0.0f, 1.0f, 0.0f);

    std::array<Face, 4> faces;
    glm::vec3 out(1.0f, 0.0f, 0.0f);   // towards the camera in the default view
    for (Face& face : faces)
    {
        const bool alongX = std::abs(out.x) > 0.5f;
        const float reach = 0.5f * (alongX ? plate.size.x : plate.size.z) - k_underlap;
        face.right = glm::cross(up, out);
        face.down = out * std::cos(tilt) - up * std::sin(tilt);
        face.top = glm::vec3(plate.center.x, -plate.size.y, plate.center.y) + out * reach;
        face.depth = kDepth;
        face.topWidth = (alongX ? plate.size.z : plate.size.x) - 2.0f * k_underlap;
        // As much wider as the planes beside it reach out, so that they meet.
        face.bottomWidth = face.topWidth + 2.0f * kDepth * std::cos(tilt);
        out = face.right;
    }
    return faces;
}

float PlatePlinths::frontDepth(glm::vec2 textSize)
{
    return (std::max)(kDepth, textSize.y + 2.0f * kEdgeMargin);
}

std::array<glm::vec3, 4> PlatePlinths::frontCorners(const Plate& plate)
{
    glm::vec2 textSize(0.0f);
    if (ensureFont())
    {
        const TextImage text = m_font.measure(shownName(plate.name), k_fontPixels, maxTextWidth(plate.size.z), m_maxLines);
        textSize = glm::vec2(text.width, text.height) * k_mmPerPixel;
    }
    const Face face = facesFor(plate)[0];
    const glm::vec3 bottom = face.top + face.down * frontDepth(textSize);
    const glm::vec3 halfTop = face.right * (face.topWidth * 0.5f), halfBottom = face.right * (face.bottomWidth * 0.5f);
    return { face.top - halfTop, face.top + halfTop, bottom - halfBottom, bottom + halfBottom };
}

void PlatePlinths::begin(uint32_t width, uint32_t height, const domain::v1::RenderCameraContext& cameraContext,
    GLuint reflection)
{
    const glm::mat4 viewProj = cameraContext.proj * cameraContext.view;
    glUseProgram(m_program);
    glUniformMatrix4fv(glGetUniformLocation(m_program, "uViewProj"), 1, GL_FALSE, glm::value_ptr(viewProj));
    glUniform3fv(glGetUniformLocation(m_program, "uCamPos"), 1, glm::value_ptr(cameraContext.camPos));
    glUniform2f(glGetUniformLocation(m_program, "uViewport"), (float)width, (float)height);
    glUniform1i(glGetUniformLocation(m_program, "uHasReflection"), reflection ? 1 : 0);
    glUniform1i(glGetUniformLocation(m_program, "uReflection"), 1);
    glUniform1i(glGetUniformLocation(m_program, "uText"), 0);

    m_blendWasEnabled = glIsEnabled(GL_BLEND) == GL_TRUE;
    glEnable(GL_BLEND);
    // Leaves the alpha of the picture alone, because ImGui blends with it.
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
    m_camPos = cameraContext.camPos;
    m_belowOpacity = plateOpacity(cameraContext);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, reflection);
    glActiveTexture(GL_TEXTURE0);
    glBindVertexArray(m_vao);
}

void PlatePlinths::draw(const Plate& plate)
{
    if (plate.opacity <= 0.0f) return;

    Label label;
    if (m_hasFont) label = labelFor(shownName(plate.name), maxTextWidth(plate.size.z));
    glBindTexture(GL_TEXTURE_2D, label.texture);
    glUniform3fv(glGetUniformLocation(m_program, "uColor"), 1, glm::value_ptr(plate.color));
    const float brightness = glm::dot(plate.color, glm::vec3(0.21f, 0.72f, 0.07f));
    const glm::vec3 textColor = glm::mix(kTextOnDark, kTextOnLight, glm::smoothstep(0.65f, 0.85f, brightness));
    glUniform3fv(glGetUniformLocation(m_program, "uTextColor"), 1, glm::value_ptr(textColor));

    const std::array<Face, 4> faces = facesFor(plate);
    for (const Face& face : faces)
    {
        const bool hasText = &face == &faces[0] && label.texture;
        const glm::vec3 normal = glm::cross(face.down, face.right);

        // The back is plain, and see-through from below like the plate, so
        // that it does not hide the parts.
        const bool isFront = glm::dot(m_camPos - face.top, normal) > 0.0f;
        glDepthMask(isFront || m_belowOpacity >= 1.0f ? GL_TRUE : GL_FALSE);
        glUniform1f(glGetUniformLocation(m_program, "uOpacity"), plate.opacity * (isFront ? 1.0f : m_belowOpacity));
        glUniform1i(glGetUniformLocation(m_program, "uIsFront"), isFront ? 1 : 0);
        glUniform1i(glGetUniformLocation(m_program, "uShowText"), isFront && hasText ? 1 : 0);
        glUniform3fv(glGetUniformLocation(m_program, "uNormal"), 1, glm::value_ptr(normal));

        const float depth = hasText ? frontDepth(label.size) : face.depth;
        if (hasText)
        {
            glUniform2fv(glGetUniformLocation(m_program, "uTextSize"), 1, glm::value_ptr(label.size));
            glUniform1f(glGetUniformLocation(m_program, "uTextDepth"), depth * 0.5f);
        }
        drawPart(face, 0.0f, face.depth, face.topWidth, face.bottomWidth);
        // Room for more lines. Straight down, because the plinth of the next
        // plate is close.
        if (depth > face.depth) drawPart(face, face.depth, depth, face.bottomWidth, face.bottomWidth);
    }
}

void PlatePlinths::drawPart(const Face& face, float from, float to, float fromWidth, float toWidth)
{
    glUniform3fv(glGetUniformLocation(m_program, "uTop"), 1, glm::value_ptr(face.top));
    glUniform3fv(glGetUniformLocation(m_program, "uRight"), 1, glm::value_ptr(face.right));
    glUniform3fv(glGetUniformLocation(m_program, "uDown"), 1, glm::value_ptr(face.down));
    glUniform2f(glGetUniformLocation(m_program, "uFrom"), from, fromWidth);
    glUniform2f(glGetUniformLocation(m_program, "uTo"), to, toWidth);
    glDrawArrays(GL_TRIANGLES, 0, 6);
}

void PlatePlinths::end()
{
    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE0);
    glBindVertexArray(0);
    glDepthMask(GL_TRUE);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    if (!m_blendWasEnabled) glDisable(GL_BLEND);

    // Names that are gone, because a plate was removed or another one is shown.
    for (auto it = m_labels.begin(); it != m_labels.end();)
    {
        if (it->second.used) { it->second.used = false; ++it; continue; }
        if (it->second.texture) glDeleteTextures(1, &it->second.texture);
        it = m_labels.erase(it);
    }
}

const PlatePlinths::Label& PlatePlinths::labelFor(const std::string& text, int maxWidth)
{
    auto [it, isNew] = m_labels.try_emplace(text + '\n' + std::to_string(maxWidth));
    Label& label = it->second;
    label.used = true;
    if (isNew)
    {
        const TextImage image = m_font.render(text, k_fontPixels, maxWidth, m_maxLines);
        if (!image.empty())
        {
            label.texture = createTexture(image);
            label.size = glm::vec2(image.width, image.height) * k_mmPerPixel;
        }
    }
    return label;
}
