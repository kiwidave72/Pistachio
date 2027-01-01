#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

#include "adapters/rendering/PlateReflection.h"

#include <algorithm>
#include <cstdio>

PlateReflection::~PlateReflection()
{
    destroyFramebuffer();
}

void PlateReflection::destroyFramebuffer()
{
    if (m_fbo) glDeleteFramebuffers(1, &m_fbo);
    if (m_colorTexture) glDeleteTextures(1, &m_colorTexture);
    if (m_depthRenderbuffer) glDeleteRenderbuffers(1, &m_depthRenderbuffer);
    m_fbo = m_colorTexture = m_depthRenderbuffer = 0;
}

bool PlateReflection::ensureFramebuffer(uint32_t width, uint32_t height)
{
    // On failure m_fbo is 0, and it is not tried again until the size changes.
    if (m_width == width && m_height == height) return m_fbo != 0;
    destroyFramebuffer();
    m_width = width;
    m_height = height;

    glGenTextures(1, &m_colorTexture);
    glBindTexture(GL_TEXTURE_2D, m_colorTexture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, (int)width, (int)height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    glGenRenderbuffers(1, &m_depthRenderbuffer);
    glBindRenderbuffer(GL_RENDERBUFFER, m_depthRenderbuffer);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, (int)width, (int)height);

    glGenFramebuffers(1, &m_fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, m_fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_colorTexture, 0);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, m_depthRenderbuffer);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
    {
        printf("[PlateReflection] framebuffer incomplete, plates will not reflect the parts\n");
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        destroyFramebuffer();
        return false;
    }
    return true;
}

void PlateReflection::skip(GLuint shader, uint32_t width, uint32_t height)
{
    m_isDrawn = false;
    glUseProgram(shader);
    glUniform1i(glGetUniformLocation(shader, "uReflection"), 0);
    glUniform1i(glGetUniformLocation(shader, "uHasReflection"), 0);
    glUniform2f(glGetUniformLocation(shader, "uViewport"), (float)width, (float)height);
}

bool PlateReflection::begin(GLuint shader, uint32_t width, uint32_t height, const domain::v1::RenderCameraContext& cameraContext)
{
    skip(shader, width, height);   // until end() is called

    if (cameraContext.camPos.y <= 0.0f) return false;

    // Half the size is enough, because the plate blurs it anyway.
    if (!ensureFramebuffer((std::max)(width / 2, 1u), (std::max)(height / 2, 1u))) return false;

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, 0);   // not readable while it is drawn to
    glBindFramebuffer(GL_FRAMEBUFFER, m_fbo);
    glViewport(0, 0, (int)m_width, (int)m_height);
    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glUniform1i(glGetUniformLocation(shader, "uMirrored"), 1);
    return true;
}

void PlateReflection::end(GLuint shader)
{
    glUseProgram(shader);
    glUniform1i(glGetUniformLocation(shader, "uMirrored"), 0);
    glUniform1i(glGetUniformLocation(shader, "uHasReflection"), 1);
    glBindTexture(GL_TEXTURE_2D, m_colorTexture);
    m_isDrawn = true;
}
