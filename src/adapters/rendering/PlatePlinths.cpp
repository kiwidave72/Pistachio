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

    // Right on the screen in the default view, where towards the camera is +X.
    const glm::vec3 k_right(0.0f, 0.0f, -1.0f);

    const char* k_plinthVS = R"GLSL(
#version 330 core
uniform mat4 uViewProj;
uniform vec3 uTop, uRight, uDown;   // middle of the top edge, and directions along the face
uniform float uTopWidth, uBottomWidth, uDepth;   // mm
out vec2 vPos;   // mm from uTop, along uRight and uDown

const vec2 kCorners[6] = vec2[6](
    vec2(0, 0), vec2(1, 0), vec2(1, 1),
    vec2(0, 0), vec2(1, 1), vec2(0, 1));

void main() {
    vec2 corner = kCorners[gl_VertexID];
    vPos = vec2((corner.x - 0.5) * mix(uTopWidth, uBottomWidth, corner.y), corner.y * uDepth);
    gl_Position = uViewProj * vec4(uTop + uRight * vPos.x + uDown * vPos.y, 1.0);
}
)GLSL";

    const char* k_plinthFS = R"GLSL(
#version 330 core
in vec2 vPos;
uniform sampler2D uText;
uniform vec2 uTextSize;   // mm
uniform float uDepth;
uniform bool uShowText;
uniform vec3 uColor, uTextColor;
uniform float uOpacity;
out vec4 FragColor;
void main() {
    vec2 texCoord = (vPos - vec2(0.0, 0.5 * uDepth)) / uTextSize + 0.5;   // 0, 0 is the top left of the text
    // A little sharper than OpenGL would choose for a surface seen at an angle.
    float letter = texture(uText, texCoord, -0.5).r;
    if (!uShowText || any(lessThan(texCoord, vec2(0.0))) || any(greaterThan(texCoord, vec2(1.0)))) letter = 0.0;
    FragColor = vec4(mix(uColor, uTextColor, letter), uOpacity);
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
        return (int)((plateWidth + 2.0f * (PlatePlinths::kMaxGrowth - PlatePlinths::kSideMargin)) / k_mmPerPixel);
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
    if (!m_program) m_program = buildProgram(k_plinthVS, k_plinthFS);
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
        if (!m_hasFont) printf("[PlatePlinths] cannot read %s, plates will not show their names\n", path.c_str());
    }
    return m_hasFont;
}

PlatePlinths::Shape PlatePlinths::shapeFor(glm::vec2 textSize, glm::vec2 center, glm::vec2 size)
{
    const float tilt = glm::radians(kTiltDegrees);
    Shape shape;
    shape.top = glm::vec3(center.x + size.x * 0.5f, 0.0f, center.y);
    shape.down = glm::vec3(std::cos(tilt), -std::sin(tilt), 0.0f);
    shape.topWidth = (std::max)(size.y, textSize.x + 2.0f * kSideMargin);
    shape.bottomWidth = shape.topWidth + 2.0f * kFlare;
    shape.depth = textSize.y + 2.0f * kEdgeMargin;
    return shape;
}

std::array<glm::vec3, 4> PlatePlinths::corners(const std::string& name, glm::vec2 center, glm::vec2 size)
{
    glm::vec2 textSize(0.0f);
    if (ensureFont())
    {
        const TextImage text = m_font.measure(shownName(name), k_fontPixels, maxTextWidth(size.y), kMaxLines);
        textSize = glm::vec2(text.width, text.height) * k_mmPerPixel;
    }
    const Shape shape = shapeFor(textSize, center, size);
    const glm::vec3 bottom = shape.top + shape.down * shape.depth;
    const glm::vec3 halfTop = k_right * (shape.topWidth * 0.5f), halfBottom = k_right * (shape.bottomWidth * 0.5f);
    return { shape.top - halfTop, shape.top + halfTop, bottom - halfBottom, bottom + halfBottom };
}

void PlatePlinths::begin(const domain::v1::RenderCameraContext& cameraContext)
{
    const glm::mat4 viewProj = cameraContext.proj * cameraContext.view;
    glUseProgram(m_program);
    glUniformMatrix4fv(glGetUniformLocation(m_program, "uViewProj"), 1, GL_FALSE, glm::value_ptr(viewProj));
    glUniform3fv(glGetUniformLocation(m_program, "uColor"), 1, glm::value_ptr(kColor));
    glUniform3fv(glGetUniformLocation(m_program, "uTextColor"), 1, glm::value_ptr(kTextColor));
    glUniform3fv(glGetUniformLocation(m_program, "uRight"), 1, glm::value_ptr(k_right));
    glUniform1i(glGetUniformLocation(m_program, "uText"), 0);

    m_blendWasEnabled = glIsEnabled(GL_BLEND) == GL_TRUE;
    glEnable(GL_BLEND);
    // Leaves the alpha of the picture alone, because ImGui blends with it.
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
    m_camPos = cameraContext.camPos;
    m_belowOpacity = plateOpacity(cameraContext);
    glActiveTexture(GL_TEXTURE0);
    glBindVertexArray(m_vao);
}

void PlatePlinths::draw(const std::string& name, glm::vec2 center, glm::vec2 size, float opacity)
{
    if (!m_hasFont) return;
    const Label& label = labelFor(shownName(name), maxTextWidth(size.y));
    if (!label.texture || opacity <= 0.0f) return;

    const Shape shape = shapeFor(label.size, center, size);

    // The back has no name, and is see-through from below like the plate, so
    // that it does not hide the parts.
    const bool seenFromFront = glm::dot(m_camPos - shape.top, glm::cross(shape.down, k_right)) > 0.0f;
    if (!seenFromFront) opacity *= m_belowOpacity;
    glDepthMask(seenFromFront || m_belowOpacity >= 1.0f ? GL_TRUE : GL_FALSE);

    glBindTexture(GL_TEXTURE_2D, label.texture);
    glUniform3fv(glGetUniformLocation(m_program, "uTop"), 1, glm::value_ptr(shape.top));
    glUniform3fv(glGetUniformLocation(m_program, "uDown"), 1, glm::value_ptr(shape.down));
    glUniform1f(glGetUniformLocation(m_program, "uTopWidth"), shape.topWidth);
    glUniform1f(glGetUniformLocation(m_program, "uBottomWidth"), shape.bottomWidth);
    glUniform1f(glGetUniformLocation(m_program, "uDepth"), shape.depth);
    glUniform2fv(glGetUniformLocation(m_program, "uTextSize"), 1, glm::value_ptr(label.size));
    glUniform1i(glGetUniformLocation(m_program, "uShowText"), seenFromFront ? 1 : 0);
    glUniform1f(glGetUniformLocation(m_program, "uOpacity"), opacity);
    glDrawArrays(GL_TRIANGLES, 0, 6);
}

void PlatePlinths::end()
{
    glBindTexture(GL_TEXTURE_2D, 0);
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
        const TextImage image = m_font.render(text, k_fontPixels, maxWidth, kMaxLines);
        if (!image.empty())
        {
            label.texture = createTexture(image);
            label.size = glm::vec2(image.width, image.height) * k_mmPerPixel;
        }
    }
    return label;
}
