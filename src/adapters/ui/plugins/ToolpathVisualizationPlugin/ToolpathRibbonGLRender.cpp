#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif
#include <imgui.h>
#include "adapters/ui/plugins/ToolpathVisualizationPlugin/ToolpathRibbonGLRender.h"
#include "domain/ToolpathSerialization.h"
#include "domain/ToolpathBinaryIO.h"
#include "adapters/rendering/RenderCameraContext.h"
#include "domain/AxisConvention.h"
#include "ports/BedSize.h"


#include <glad/glad.h>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <stdexcept>
#include <string>
#include <cmath>
#include <cstdio>
#include <vector>


namespace {

    // What the bed size was fixed at before it was read from the settings.
    constexpr float k_fallbackBedSize = 350.0f;

    const char* k_ribbonVS = R"GLSL(
#version 330 core
layout(location=0) in vec3 aPos;
layout(location=1) in vec3 aNrm;
layout(location=2) in vec3 aColor;
layout(location=3) in float aKind;   // 0 for the grid and the boxes, which don't have it
uniform mat4 uMVP;
uniform int uShownKinds;             // one bit for each kind of line
out vec3 vColor;
void main()
{
    vColor = aColor;
    bool shown = (uShownKinds & (1 << int(aKind + 0.5))) != 0;
    // All corners of a hidden line go to one point outside the view.
    gl_Position = shown ? uMVP * vec4(aPos, 1.0) : vec4(2.0, 2.0, 2.0, 1.0);
}
)GLSL";

    const char* k_ribbonFS = R"GLSL(
#version 330 core
in vec3 vColor;
out vec4 FragColor;
void main() { FragColor = vec4(vColor, 1.0); }
)GLSL";

    unsigned int compileShader(unsigned int type, const char* src)
    {
        unsigned int s = glCreateShader(type);
        glShaderSource(s, 1, &src, nullptr);
        glCompileShader(s);
        int ok = 0;
        glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
        if (!ok) {
            int len = 0;
            glGetShaderiv(s, GL_INFO_LOG_LENGTH, &len);
            std::string log(len > 0 ? len : 1, 0);
            glGetShaderInfoLog(s, len, nullptr, log.data());
            glDeleteShader(s);
            throw std::runtime_error("ToolpathRibbonGLRender shader compile failed: " + log);
        }
        return s;
    }

    unsigned int linkProgram(unsigned int vs, unsigned int fs)
    {
        unsigned int p = glCreateProgram();
        glAttachShader(p, vs); glAttachShader(p, fs);
        glLinkProgram(p);
        int ok = 0;
        glGetProgramiv(p, GL_LINK_STATUS, &ok);
        if (!ok) {
            int len = 0;
            glGetProgramiv(p, GL_INFO_LOG_LENGTH, &len);
            std::string log(len > 0 ? len : 1, 0);
            glGetProgramInfoLog(p, len, nullptr, log.data());
            glDeleteProgram(p);
            throw std::runtime_error("ToolpathRibbonGLRender program link failed: " + log);
        }
        return p;
    }


} // anonymous namespace

ToolpathRibbonGLRender::ToolpathRibbonGLRender() = default;

ToolpathRibbonGLRender::~ToolpathRibbonGLRender()
{
    if (m_shader) glDeleteProgram(m_shader);
    if (m_fbo) {
        glDeleteFramebuffers(1, &m_fbo);
        glDeleteTextures(1, &m_colorTexture);
        glDeleteRenderbuffers(1, &m_depthRenderbuffer);


    }
    if (!m_occlusionQueries.empty())
        glDeleteQueries((GLsizei)m_occlusionQueries.size(), m_occlusionQueries.data());
}
void ToolpathRibbonGLRender::setVisibleLayer(int layer)
{
    setVisibleLayerRange(0, layer);
}


void ToolpathRibbonGLRender::setVisibleLayerRange(int startLayer, int endLayer)
{
    m_layerRangeStart = startLayer;
    m_layerRangeEnd = endLayer;
}

void ToolpathRibbonGLRender::ensureGl()
{
    if (m_glInitialized) return;

#ifdef _WIN32
    auto loader = [](const char* name) -> void* {
        void* p = (void*)wglGetProcAddress(name);
        if (!p) {
            static HMODULE gl32 = LoadLibraryA("opengl32.dll");
            if (gl32) p = (void*)GetProcAddress(gl32, name);
        }
        return p;
        };
    if (!gladLoadGLLoader((GLADloadproc)loader)) {
        printf("[ToolpathRibbonGLRender] gladLoadGLLoader failed\n");
        return;
    }
#endif

    if (!glad_glCreateProgram) {
        printf("[ToolpathRibbonGLRender] GL not available after gladLoadGLLoader\n");
        return;
    }

    try
    {
        unsigned int vs = compileShader(GL_VERTEX_SHADER, k_ribbonVS);
        unsigned int fs = compileShader(GL_FRAGMENT_SHADER, k_ribbonFS);
        m_shader = linkProgram(vs, fs);
        glDeleteShader(vs);
        glDeleteShader(fs);



        // The reference grid is built in render(), see rebuildGrid().




        m_glInitialized = true;
        printf("[ToolpathRibbonGLRender] GL initialised OK\n");
    }
    catch (const std::exception& e)
    {
        printf("[ToolpathRibbonGLRender] GL init failed: %s\n", e.what());
    }
}

glm::vec2 ToolpathRibbonGLRender::bedSize() const
{
    return m_config ? ports::bedSize(*m_config) : glm::vec2(k_fallbackBedSize);
}

void ToolpathRibbonGLRender::rebuildGrid(const glm::vec2& bed)
{
    // Reference grid, Z=0 plane - same shader, drawn with the SAME mvp as
    // the ribbon itself, so any Z misalignment (model floating above/below
    // this plane) is immediately visible, not inferred from printed numbers.
    std::vector<glm::vec3> gridLines;
    const float step = 20.0f;
    for (float x = 0; x <= bed.x; x += step)
    {
        gridLines.push_back(glm::vec3(x, 0, 0));
        gridLines.push_back(glm::vec3(x, bed.y, 0));
    }
    for (float y = 0; y <= bed.y; y += step)
    {
        gridLines.push_back(glm::vec3(0, y, 0));
        gridLines.push_back(glm::vec3(bed.x, y, 0));
    }
    m_gridVertexCount = (int)gridLines.size();
    m_gridBedSize = bed;

    if (!m_gridVao) glGenVertexArrays(1, &m_gridVao);
    if (!m_gridVbo) glGenBuffers(1, &m_gridVbo);
    glBindVertexArray(m_gridVao);
    glBindBuffer(GL_ARRAY_BUFFER, m_gridVbo);
    glBufferData(GL_ARRAY_BUFFER, gridLines.size() * sizeof(glm::vec3), gridLines.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(glm::vec3), (void*)0);
    glBindVertexArray(0);
}

void ToolpathRibbonGLRender::ensureFramebuffer(uint32_t w, uint32_t h)
{
    if (m_fboWidth == w && m_fboHeight == h && m_fbo) return;

    if (m_fbo) {
        glDeleteFramebuffers(1, &m_fbo);
        glDeleteTextures(1, &m_colorTexture);
        glDeleteRenderbuffers(1, &m_depthRenderbuffer);
        m_fbo = m_colorTexture = m_depthRenderbuffer = 0;
    }

    glGenFramebuffers(1, &m_fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, m_fbo);

    glGenTextures(1, &m_colorTexture);
    glBindTexture(GL_TEXTURE_2D, m_colorTexture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, (int)w, (int)h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_colorTexture, 0);

    glGenRenderbuffers(1, &m_depthRenderbuffer);
    glBindRenderbuffer(GL_RENDERBUFFER, m_depthRenderbuffer);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, (int)w, (int)h);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, m_depthRenderbuffer);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    m_fboWidth = w;
    m_fboHeight = h;
}

// Re-sizes the query/visibility arrays to match the current mesh's
// chunk count. All chunks start "visible" - a chunk is only ever culled
// once a query has positively proven it's hidden, so nothing pops out
// of view incorrectly on the first few frames after a reload.
void ToolpathRibbonGLRender::resetOcclusionState()
{
    if (!m_occlusionQueries.empty())
        glDeleteQueries((GLsizei)m_occlusionQueries.size(), m_occlusionQueries.data());

    int chunkCount = m_mesh.chunkCount();
    m_occlusionQueries.assign(chunkCount, 0);
    if (chunkCount > 0)
        glGenQueries(chunkCount, m_occlusionQueries.data());

    m_chunkQueryPending.assign(chunkCount, false);
    m_chunkVisible.assign(chunkCount, true);
}

// Chunk occlusion pass, run once per frame from render():
//   1. Collect last frame's query results (non-blocking - only reads
//      queries whose result is already available, per
//      GL_QUERY_RESULT_AVAILABLE; anything still pending keeps last
//      frame's visibility rather than stalling the CPU on the GPU).
//   2. Draw the visible chunks' real ribbon geometry (the caller does
//      this using m_chunkVisible).
//   3. Re-issue a query for every chunk in the current layer range,
//      drawing the cheap proxy AABB with color writes and depth writes
//      both off so the query only measures "would anything from this
//      box have passed the existing depth buffer", without disturbing
//      what's already been rendered.
void ToolpathRibbonGLRender::updateChunkVisibility(const glm::mat4& viewProj)
{
    int chunkCount = m_mesh.chunkCount();
    if (chunkCount == 0 || (int)m_occlusionQueries.size() != chunkCount) return;

    // Step 1: harvest whatever's ready from last frame's queries.
    for (int i = 0; i < chunkCount; ++i)
    {
        if (!m_chunkQueryPending[i]) continue;

        GLuint available = 0;
        glGetQueryObjectuiv(m_occlusionQueries[i], GL_QUERY_RESULT_AVAILABLE, &available);
        if (!available) continue;   // still in flight - keep last known visibility

        GLuint anyPassed = 0;
        glGetQueryObjectuiv(m_occlusionQueries[i], GL_QUERY_RESULT, &anyPassed);
        m_chunkVisible[i] = (anyPassed != 0);
        m_chunkQueryPending[i] = false;
    }

    // Step 3: re-issue queries for chunks in the active layer range.
    // Proxy draws don't touch color or depth, only test against what's
    // already in the depth buffer from this frame's real geometry pass.
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glDepthMask(GL_FALSE);
    glUseProgram(m_shader);
    glBindVertexArray(m_mesh.proxyCubeVao());

    for (int i = 0; i < chunkCount; ++i)
    {
        uint32_t offset = 0, count = 0;
        m_mesh.indexRangeForChunk(i, offset, count);
        if (count == 0) continue;   // empty chunk - nothing to query, nothing to draw either

        int chunkFirstLayer = i * ToolpathRibbonGLMesh::kChunkSize;
        int chunkLastLayer = std::min(chunkFirstLayer + ToolpathRibbonGLMesh::kChunkSize - 1, m_mesh.layerCount() - 1);
        bool inRange = chunkLastLayer >= m_layerRangeStart && chunkFirstLayer <= m_layerRangeEnd;
        if (!inRange) continue;

        const ToolpathChunkAABB& box = m_mesh.chunkBounds(i);
        glm::vec3 extent = box.max - box.min;
        glm::mat4 proxyModel = glm::translate(glm::mat4(1.0f), box.min);
        proxyModel = glm::scale(proxyModel, extent);
        glm::mat4 proxyMvp = viewProj * proxyModel;
        glUniformMatrix4fv(glGetUniformLocation(m_shader, "uMVP"), 1, GL_FALSE, glm::value_ptr(proxyMvp));

        glBeginQuery(GL_ANY_SAMPLES_PASSED, m_occlusionQueries[i]);
        glDrawElements(GL_TRIANGLES, 36, GL_UNSIGNED_INT, (void*)0);
        glEndQuery(GL_ANY_SAMPLES_PASSED);
        m_chunkQueryPending[i] = true;
    }

    glBindVertexArray(0);
    glDepthMask(GL_TRUE);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
}

void ToolpathRibbonGLRender::setToolpath(const domain::v1::Toolpath& toolpath)
{
    ensureGl();
    m_mesh.build(toolpath);
    m_visibleLayer = m_mesh.layerCount() - 1;   // default: show everything
    m_layerRangeStart = 0;
    m_layerRangeEnd = m_mesh.layerCount() - 1;

    resetOcclusionState();


    if (!toolpath.layers.empty())
    {
        auto& firstLayer = toolpath.layers.front();
        auto& lastLayer = toolpath.layers.back();
        if (!firstLayer.segments.empty() && !lastLayer.segments.empty())
        {
            m_firstLayerFirstSegment = firstLayer.segments.front();
            m_lastLayerLastSegment = lastLayer.segments.back();
        }
    }

    printf("[ToolpathRibbonGLRender] setToolpath: %d layers\n", m_mesh.layerCount());
}

void ToolpathRibbonGLRender::loadToolpath(const std::string& path)
{
    domain::v1::Toolpath toolpath;
    if (!domain::v1::loadToolpathBinary(toolpath, path))
    {
        printf("[ToolpathRibbonGLRender] FAILED to load %s\n", path.c_str());
        return;
    }

    setToolpath(toolpath);
    printf("[ToolpathRibbonGLRender] loaded %s\n", path.c_str());
}


void ToolpathRibbonGLRender::renderLineKindsPanel(ImVec2 topLeft)
{
    const uint32_t present = m_mesh.lineKinds();
    int rows = 0;
    float textWidth = 0.0f;
    for (int i = 0; i < k_toolpathLineKindCount; ++i)
    {
        if (!(present & (1u << i))) continue;
        ++rows;
        textWidth = (std::max)(textWidth, ImGui::CalcTextSize(k_toolpathLineKinds[i].description).x);
    }
    if (rows == 0) return;

    const ImGuiStyle& style = ImGui::GetStyle();
    const float line = ImGui::GetFrameHeight();
    const float swatch = ImGui::GetTextLineHeight();
    const ImVec2 panelSize(
        style.WindowPadding.x * 2.0f + line + swatch + textWidth + style.ItemSpacing.x * 2.0f,
        style.WindowPadding.y * 2.0f + (rows + 1) * ImGui::GetFrameHeightWithSpacing() - style.ItemSpacing.y);

    // See-through, like the parts panel.
    ImVec4 background = ImGui::GetStyleColorVec4(ImGuiCol_WindowBg);
    background.w = 0.65f;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, background);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 6.0f);
    ImGui::SetCursorScreenPos(topLeft);
    ImGui::BeginChild("##line_kinds", panelSize, true, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();

    for (int i = 0; i < k_toolpathLineKindCount; ++i)
    {
        const uint32_t bit = 1u << i;
        if (!(present & bit)) continue;

        const ToolpathLineKind& kind = k_toolpathLineKinds[i];
        ImGui::PushID(i);
        bool shown = (m_shownLineKinds & bit) != 0;
        if (ImGui::Checkbox("##shown", &shown)) m_shownLineKinds ^= bit;

        // The color and the description work like the tickbox.
        ImGui::SameLine();
        const ImVec2 at = ImGui::GetCursorScreenPos();
        if (ImGui::InvisibleButton("##row", ImVec2(swatch + style.ItemSpacing.x + textWidth, line))) m_shownLineKinds ^= bit;

        const float alpha = shown ? 1.0f : 0.35f;
        const float top = at.y + (line - swatch) * 0.5f;
        ImDrawList* drawList = ImGui::GetWindowDrawList();
        drawList->AddRectFilled(ImVec2(at.x, top), ImVec2(at.x + swatch, top + swatch),
            ImGui::GetColorU32(ImVec4(kind.color.r, kind.color.g, kind.color.b, alpha)), 2.0f);
        drawList->AddText(ImVec2(at.x + swatch + style.ItemSpacing.x, top),
            ImGui::GetColorU32(shown ? ImGuiCol_Text : ImGuiCol_TextDisabled), kind.description);
        ImGui::PopID();
    }

    // To see one kind: hide all, then tick that one.
    const float buttonWidth = (ImGui::GetContentRegionAvail().x - style.ItemSpacing.x) * 0.5f;
    if (ImGui::Button("Show all", ImVec2(buttonWidth, 0.0f))) m_shownLineKinds = k_allToolpathLineKinds;
    ImGui::SameLine();
    if (ImGui::Button("Hide all", ImVec2(buttonWidth, 0.0f))) m_shownLineKinds = 0;

    ImGui::EndChild();
}

void ToolpathRibbonGLRender::renderUI(ImVec2 topLeft, ImVec2 size)
{
    // Beside the layer sliders and below the checkboxes.
    renderLineKindsPanel(ImVec2(topLeft.x + 72.0f, topLeft.y + 64.0f));

    ImDrawList* dl = ImGui::GetWindowDrawList();

    // char fpsText[32];
    // snprintf(fpsText, sizeof(fpsText), "%.1f FPS", m_fpsDisplay);

    // ImVec2 textSize = ImGui::CalcTextSize(fpsText);
    // ImVec2 textPos(topLeft.x + size.x - textSize.x - 00.0f, topLeft.y + size.y - textSize.y - 8.0f);

    ///* dl->AddRectFilled(ImVec2(textPos.x - 4, textPos.y - 2), ImVec2(textPos.x + textSize.x + 4, textPos.y + textSize.y + 2), IM_COL32(0, 0, 0, 130), 3.0f);
    // dl->AddText(textPos, IM_COL32(255, 255, 255, 230), fpsText);*/

    // //topLeft.x = topLeft.x;
    // //topLeft.y = topLeft.y;

    char camerStateText[80];
    snprintf(camerStateText, sizeof(camerStateText), "Yaw %.1f  ,Pitch %.1f ,Distance %.1f ", m_cameraState.yaw, m_cameraState.pitch, m_cameraState.distance);

    ImVec2 camerStateSize = ImGui::CalcTextSize(camerStateText);
    ImVec2 camerStatePos(topLeft.x + size.x - camerStateSize.x - 10.0f, topLeft.y + size.y - camerStateSize.y - 228.0f);

    dl->AddRectFilled(ImVec2(camerStatePos.x - 4, camerStatePos.y - 2), ImVec2(camerStatePos.x + camerStateSize.x + 4, camerStatePos.y + camerStateSize.y + 2), IM_COL32(0, 0, 0, 130), 3.0f);
    dl->AddText(camerStatePos, IM_COL32(255, 255, 255, 230), camerStateText);

    // ... existing FPS block stays here ...


    auto worldPos = [&](const glm::vec3& raw) {
        return glm::vec3(m_lastModelMatrix * glm::vec4(raw, 1.0f));
        };

    glm::vec3 firstRaw = m_firstLayerFirstSegment.start.position;
    glm::vec3 firstWorld = worldPos(firstRaw);
    glm::vec3 lastRaw = m_lastLayerLastSegment.start.position;
    glm::vec3 lastWorld = worldPos(lastRaw);

    char buf[256];

    snprintf(buf, sizeof(buf), "Layer0 raw=(%.2f,%.2f,%.2f) world=(%.2f,%.2f,%.2f)",
        firstRaw.x, firstRaw.y, firstRaw.z, firstWorld.x, firstWorld.y, firstWorld.z);

    ImVec2 textSize2 = ImGui::CalcTextSize(buf);
    ImVec2 textPos2(topLeft.x + size.x - textSize2.x - 10.0f, topLeft.y + size.y - textSize2.y - 148.0f);

    dl->AddText(textPos2, IM_COL32(255, 255, 0, 255), buf);
    textPos2.y += ImGui::GetTextLineHeight() + 2;

    snprintf(buf, sizeof(buf), "LayerN raw=(%.2f,%.2f,%.2f) world=(%.2f,%.2f,%.2f)",
        lastRaw.x, lastRaw.y, lastRaw.z, lastWorld.x, lastWorld.y, lastWorld.z);
    dl->AddText(textPos2, IM_COL32(255, 255, 0, 255), buf);



}

void ToolpathRibbonGLRender::render(uint32_t width, uint32_t height, const CameraState& camera, const ViewportRenderContext& ctx)
{

    //printf("[ToolpathRibbonGLRender] render() called, w=%u h=%u visibleLayer=%d indexCount=%u\n",
    //    width, height, m_visibleLayer, m_mesh.indexCountForLayer(m_visibleLayer));


    ensureGl();
    if (!m_glInitialized) return;

    // Read every frame, so that a change in the settings shows straight away.
    const glm::vec2 bed = bedSize();
    if (bed != m_gridBedSize) rebuildGrid(bed);

    ImVec2 avail = ImGui::GetContentRegionAvail();
    uint32_t w = (uint32_t)std::max(4.0f, avail.x);
    uint32_t h = (uint32_t)std::max(4.0f, avail.y);
    ImVec2 cursorPos = ImGui::GetCursorScreenPos();

    // --- Delta time ---
    auto now = std::chrono::steady_clock::now();
    float dt = std::chrono::duration<float>(now - m_lastFrameTime).count();
    m_lastFrameTime = now;
    dt = std::min(dt, 0.1f); // clamp to avoid huge jumps after stalls/breakpoints

    dt = std::min(dt, 0.1f);

    m_fpsAccumTime += dt;
    m_fpsFrameCount++;
    if (m_fpsAccumTime >= 0.5f)   // refresh twice a second � a raw per-frame number is too jittery to read
    {
        m_fpsDisplay = m_fpsFrameCount / m_fpsAccumTime;
        m_fpsAccumTime = 0.0f;
        m_fpsFrameCount = 0;
    }


    ensureFramebuffer(width, height);

    glBindFramebuffer(GL_FRAMEBUFFER, m_fbo);
    glViewport(0, 0, (int)width, (int)height);
    glClearColor(0.08f, 0.08f, 0.1f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);

    // Ribbon quads are single-sided (one winding, no back face geometry
    // - see ToolpathRibbonGLMesh), so culling the back face is a free
    // ~2x reduction in triangle setup with no visual difference from
    // any angle the pitch clamp above still allows.
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);


    m_cameraState = camera;

    // Defensive pitch clamp: the ribbon mesh is flat, single-sided quads
    // (see ToolpathRibbonGLMesh header) with backface culling now on
    // below, so viewing from underneath the bed would make the entire
    // toolpath vanish. There's no clamp upstream in the camera
    // controller, so it's enforced here rather than leaving the model
    // able to disappear. Bounds assume pitch is degrees from horizontal;
    // adjust if this view's convention differs.
    m_cameraState.pitch = glm::clamp(m_cameraState.pitch, -89.0f, 89.0f);

    float aspect = (float)width / (float)height;

    // Same fix as DebugComparisonGLRender: this view previously had its
    // own THIRD, separately hand-rolled camera formula (computed right/
    // up/forward manually, then discarded them anyway in favor of
    // glm::lookAt() with a hardcoded world-up of (0,1,0) -- meaning the
    // "Cam Axis" toggle had zero effect here, and it never went through
    // the same fix as the other two views). Get the canonical camera from
    // buildCameraContext() (single source of truth), then remap into this
    // view's native Z-up "bed space" via domain::v1::engineToDomain() --
    // this view's geometry, like DebugComparisonGLRender's, is never
    // axisFix'd, only shifted by bedToSceneTransform below.
    domain::v1::RenderCameraContext engineContext = domain::v1::buildCameraContext(m_cameraState, aspect);

    glm::vec3 engRight(engineContext.view[0].x, engineContext.view[1].x, engineContext.view[2].x);
    glm::vec3 engUp(engineContext.view[0].y, engineContext.view[1].y, engineContext.view[2].y);
    glm::vec3 engForward = -glm::vec3(engineContext.view[0].z, engineContext.view[1].z, engineContext.view[2].z);

    glm::vec3 camPos = domain::v1::engineToDomain(engineContext.camPos);
    glm::vec3 right = domain::v1::engineToDomain(engRight);
    glm::vec3 up = domain::v1::engineToDomain(engUp);
    glm::vec3 forward = domain::v1::engineToDomain(engForward);

    glm::mat4 view(
        right.x, up.x, -forward.x, 0.0f,
        right.y, up.y, -forward.y, 0.0f,
        right.z, up.z, -forward.z, 0.0f,
        -glm::dot(right, camPos), -glm::dot(up, camPos), glm::dot(forward, camPos), 1.0f
    );

    glm::mat4 bedToSceneTransform = glm::translate(glm::mat4(1.0f),
        glm::vec3(-bed.x * 0.5f, -bed.y * 0.5f, 0.0f));   // inverse of ImportPhase's corner-offset

    glm::mat4 modelMatrix = bedToSceneTransform;
    glm::mat4 mvp = engineContext.proj * view * modelMatrix;
    m_lastModelMatrix = modelMatrix;

    glUseProgram(m_shader);
    glUniformMatrix4fv(glGetUniformLocation(m_shader, "uMVP"), 1, GL_FALSE, glm::value_ptr(mvp));

    const GLint shownKindsLocation = glGetUniformLocation(m_shader, "uShownKinds");
    glUniform1i(shownKindsLocation, static_cast<GLint>(m_shownLineKinds));

    // Chunk-based occlusion culling: draw only chunks last known to be
    // visible (per-chunk draws instead of one indexRangeForLayers call,
    // trading a few more draw calls for skipping fully-buried chunks
    // entirely). Falls back to drawing everything in range if the mesh
    // has no chunks yet (e.g. degenerate/empty toolpath).
    int chunkCount = m_mesh.chunkCount();
    glBindVertexArray(m_mesh.vao());
    if (chunkCount > 0)
    {
        for (int i = 0; i < chunkCount; ++i)
        {
            int chunkFirstLayer = i * ToolpathRibbonGLMesh::kChunkSize;
            int chunkLastLayer = std::min(chunkFirstLayer + ToolpathRibbonGLMesh::kChunkSize - 1, m_mesh.layerCount() - 1);
            bool inRange = chunkLastLayer >= m_layerRangeStart && chunkFirstLayer <= m_layerRangeEnd;
            if (!inRange || !m_chunkVisible[i]) continue;

            // Chunk boundaries are only the occlusion-query granularity
            // (see kChunkSize) - the actual draw must clip back to
            // whatever sub-range of layers the caller actually asked
            // for, or scrubbing to a single layer would draw this
            // chunk's other 15 layers along with it.
            int drawStart = std::max(chunkFirstLayer, m_layerRangeStart);
            int drawEnd = std::min(chunkLastLayer, m_layerRangeEnd);

            uint32_t chunkOffset = 0, chunkCountIdx = 0;
            m_mesh.indexRangeForLayers(drawStart, drawEnd, chunkOffset, chunkCountIdx);
            if (chunkCountIdx > 0)
                glDrawElements(GL_TRIANGLES, chunkCountIdx, GL_UNSIGNED_INT, (void*)(uintptr_t)(chunkOffset * sizeof(uint32_t)));
        }
    }
    else
    {
        uint32_t offset = 0, count = 0;
        m_mesh.indexRangeForLayers(m_layerRangeStart, m_layerRangeEnd, offset, count);
        if (count > 0)
            glDrawElements(GL_TRIANGLES, count, GL_UNSIGNED_INT, (void*)(uintptr_t)(offset * sizeof(uint32_t)));
    }
    glBindVertexArray(0);

    // The boxes and the grid below are always drawn.
    glUniform1i(shownKindsLocation, static_cast<GLint>(k_allToolpathLineKinds));

    // Occlusion query pass: harvests last frame's results into
    // m_chunkVisible (used above) and re-issues queries for this
    // frame's in-range chunks against the depth buffer we just wrote.
    updateChunkVisibility(mvp);

    // NEW POSITION � grid, still inside the FBO binding
    glUseProgram(m_shader);
    glUniformMatrix4fv(glGetUniformLocation(m_shader, "uMVP"), 1, GL_FALSE, glm::value_ptr(mvp));
    glBindVertexArray(m_gridVao);
    glDrawArrays(GL_LINES, 0, m_gridVertexCount);
    glBindVertexArray(0);

    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);   // don't leak state into whichever renderer runs next
    glBindFramebuffer(GL_FRAMEBUFFER, 0);



}

GLuint ToolpathRibbonGLRender::getTexture() const
{
    return m_colorTexture;
}

RaycastHit ToolpathRibbonGLRender::raycast(const glm::vec3& origin, const glm::vec3& dir, const CameraState& camera)
{
    return RaycastHit{};   // no picking for this first version
}