#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif
#include "adapters/ui/plugins/ApplicationUiPlugin/AssemblyGLRender.h"

#include "adapters/rendering/CameraFit.h"
#include "adapters/rendering/RenderCameraContext.h"
#include "adapters/rendering/SceneShader.h"
#include "domain/AxisConvention.h"
#include "domain/MeshParts.h"

#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>

using domain::v1::BoundingBox;
using domain::v1::IndexRange;
using domain::v1::Mesh;
using ports::Assembly;

namespace {

    const glm::vec3 k_selectedColor(1.0f, 0.62f, 0.15f);
    constexpr float k_biggerThanReplaced = 50.0f;  // mm that a new toolhead can stick out more, to each side
    constexpr float k_inFrontOfToolhead = 5.0f;   // mm that stay when looking inside
    constexpr float k_leastAroundPart = 90.0f;    // mm to see of the printer with a small mod
    constexpr float k_leastOfToolhead = 50.0f;    // and of a toolhead
    // How far from the middle to the outside something has to be to see it from that side.
    constexpr float k_atSideOfPrinter = 0.7f;
    constexpr float k_atSideOfToolhead = 0.2f;
    constexpr float k_onFrame = 0.5f;             // mm, panels can be a little into it

    GLuint compile(GLenum type, const char* source)
    {
        const GLuint shader = glCreateShader(type);
        glShaderSource(shader, 1, &source, nullptr);
        glCompileShader(shader);
        GLint ok = 0;
        glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
        if (ok) return shader;
        char log[1024] = {};
        glGetShaderInfoLog(shader, sizeof(log), nullptr, log);
        printf("[AssemblyGLRender] shader compile failed: %s\n", log);
        glDeleteShader(shader);
        return 0;
    }

    void grow(BoundingBox& box, bool& isEmpty, const glm::vec3& point)
    {
        box.min = isEmpty ? point : glm::min(box.min, point);
        box.max = isEmpty ? point : glm::max(box.max, point);
        isEmpty = false;
    }

    glm::vec3 forwardOf(const CameraState& camera)
    {
        return { -std::cos(camera.pitch) * std::cos(camera.yaw), -std::sin(camera.pitch), -std::cos(camera.pitch) * std::sin(camera.yaw) };
    }

    // From where such a camera sees all of the box.
    float distanceFor(const BoundingBox& box, const CameraState& camera, float fovYRadians, float aspect)
    {
        float distance = 5.0f;
        for (const float y : { box.min.y, box.max.y })
            distance = (std::max)(distance, distanceToFit({
                glm::vec3(box.min.x, y, box.min.z), glm::vec3(box.max.x, y, box.min.z),
                glm::vec3(box.min.x, y, box.max.z), glm::vec3(box.max.x, y, box.max.z) }, camera, fovYRadians, aspect));
        return distance;
    }

    // Distance along the ray, or less than 0 if it misses. Direction does not have
    // to have length 1.
    float hitTriangle(const glm::vec3& origin, const glm::vec3& direction, const glm::vec3& a, const glm::vec3& b, const glm::vec3& c)
    {
        const glm::vec3 ab = b - a, ac = c - a;
        const glm::vec3 across = glm::cross(direction, ac);
        const float det = glm::dot(ab, across);
        if (det == 0.0f) return -1.0f;
        const glm::vec3 from = origin - a;
        const float u = glm::dot(from, across) / det;
        if (u < 0.0f || u > 1.0f) return -1.0f;
        const glm::vec3 q = glm::cross(from, ab);
        const float v = glm::dot(direction, q) / det;
        if (v < 0.0f || u + v > 1.0f) return -1.0f;
        return glm::dot(ac, q) / det;
    }

}

glm::vec3 AssemblyGLRender::fileColor(int color)
{
    static const glm::vec3 k_printer(0.62f, 0.64f, 0.68f);
    static const glm::vec3 k_added[] = {
        { 0.27f, 0.62f, 0.95f }, { 0.45f, 0.80f, 0.42f }, { 0.80f, 0.50f, 0.90f }, { 0.30f, 0.80f, 0.80f } };
    return color <= 0 ? k_printer : k_added[(color - 1) % 4];
}

glm::mat4 AssemblyGLRender::printerToWorld(const Assembly& assembly)
{
    // The printer is not moved in its file, so this is its box there.
    const auto& printer = assembly.files.front();
    const BoundingBox& box = printer.mesh->bounds;
    const glm::vec3 offset(printer.placement[3]);
    const glm::vec3 origin = offset + glm::vec3(box.center().x, box.center().y, box.min.z);
    return domain::v1::axisFixMatrix() * glm::translate(glm::mat4(1.0f), -origin);
}

glm::mat4 AssemblyGLRender::toWorld(const Assembly& assembly, int file)
{
    return printerToWorld(assembly) * assembly.files[file].placement;
}

void AssemblyGLRender::ensureGl()
{
    if (m_glInitialized) return;
#ifdef _WIN32
    const auto loader = [](const char* name) -> void*
        {
            void* p = (void*)wglGetProcAddress(name);
            if (p) return p;
            static HMODULE gl32 = LoadLibraryA("opengl32.dll");
            return gl32 ? (void*)GetProcAddress(gl32, name) : nullptr;
        };
    if (!gladLoadGLLoader((GLADloadproc)loader)) return;
#endif
    if (!glad_glCreateProgram) return;

    const GLuint vertex = compile(GL_VERTEX_SHADER, k_sceneVS);
    const GLuint fragment = compile(GL_FRAGMENT_SHADER, k_sceneFS.c_str());
    if (!vertex || !fragment) return;
    m_shader = glCreateProgram();
    glAttachShader(m_shader, vertex);
    glAttachShader(m_shader, fragment);
    glLinkProgram(m_shader);
    glDeleteShader(vertex);
    glDeleteShader(fragment);
    m_glInitialized = true;
}

void AssemblyGLRender::ensureFramebuffer(uint32_t width, uint32_t height)
{
    if (m_fbo && m_fboWidth == width && m_fboHeight == height) return;
    if (m_fbo)
    {
        glDeleteFramebuffers(1, &m_fbo);
        glDeleteTextures(1, &m_colorTexture);
        glDeleteRenderbuffers(1, &m_depthRenderbuffer);
    }
    glGenFramebuffers(1, &m_fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, m_fbo);
    glGenTextures(1, &m_colorTexture);
    glBindTexture(GL_TEXTURE_2D, m_colorTexture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, (GLsizei)width, (GLsizei)height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_colorTexture, 0);
    glGenRenderbuffers(1, &m_depthRenderbuffer);
    glBindRenderbuffer(GL_RENDERBUFFER, m_depthRenderbuffer);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, (GLsizei)width, (GLsizei)height);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, m_depthRenderbuffer);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    m_fboWidth = width;
    m_fboHeight = height;
}

bool AssemblyGLRender::isSamePicture(const Picture& picture) const
{
    const CameraState &a = picture.camera, &b = m_picture.camera;
    return picture.version == m_picture.version && picture.width == m_picture.width && picture.height == m_picture.height
        && picture.cadColors == m_picture.cadColors && picture.lookInside == m_picture.lookInside
        && picture.selected == m_picture.selected
        && a.target == b.target && a.distance == b.distance && a.yaw == b.yaw && a.pitch == b.pitch
        && a.centerShiftX == b.centerShiftX && a.axisMode == b.axisMode;
}

void AssemblyGLRender::render(uint32_t width, uint32_t height, const CameraState& shared, const ViewportRenderContext&)
{
    if (width == 0 || height == 0) return;
    ensureGl();
    if (!m_glInitialized) return;

    const Assembly* assembly = m_source();
    const int count = assembly ? static_cast<int>(assembly->files.size()) : 0;
    // The numbers mean other parts once the files are others.
    if (assembly && assembly->version != m_picture.version && m_selected
        && (m_selected->file >= count || m_selected->file >= (int)m_meshes.size()
            || assembly->files[m_selected->file].mesh != m_meshes[m_selected->file]))
        m_selected.reset();

    const Picture picture{ assembly ? assembly->version : 0, width, height, shared, m_cadColors, looksInside(), m_selected };
    if (m_fbo && isSamePicture(picture)) return;
    m_picture = picture;
    ensureFramebuffer(width, height);

    std::vector<std::shared_ptr<const MeshBuffers>> buffers;
    m_meshes.clear();
    for (int i = 0; i < count; ++i)
    {
        m_meshes.push_back(assembly->files[i].mesh);
        buffers.push_back(MeshBuffers::shared(m_meshes.back()));
    }
    m_buffers = std::move(buffers);   // keeps those that are in both

    glBindFramebuffer(GL_FRAMEBUFFER, m_fbo);
    glViewport(0, 0, (GLsizei)width, (GLsizei)height);
    glClearColor(0.08f, 0.08f, 0.1f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    if (count > 0)
    {
        // A range of depths that fits, or else parts of a whole printer that touch
        // would show through each other.
        CameraState camera = shared;
        camera.nearPlane = nearPlaneFor(camera);
        camera.farPlane = camera.distance + 2.0f * glm::length(wholeBounds().size());
        const auto context = domain::v1::buildCameraContext(camera, (float)width / (float)height);

        glEnable(GL_DEPTH_TEST);
        glDisable(GL_CULL_FACE);
        glUseProgram(m_shader);
        const auto place = [this](const char* name) { return glGetUniformLocation(m_shader, name); };
        glUniformMatrix4fv(place("uView"), 1, GL_FALSE, glm::value_ptr(context.view));
        glUniformMatrix4fv(place("uProj"), 1, GL_FALSE, glm::value_ptr(context.proj));
        // As in RenderModel::draw().
        const glm::vec3 light = glm::normalize(glm::normalize(context.target - context.camPos) + glm::vec3(0.0f, -0.7f, 0.0f));
        glUniform3fv(place("uLightDir"), 1, glm::value_ptr(light));
        glUniform1f(place("uGhostFactor"), 1.0f);
        glUniform1f(place("uOpacity"), 1.0f);
        glUniform1f(place("uGridSpacing"), 0.0f);
        glUniform1i(place("uMirrored"), 0);

        for (int i = 0; i < count; ++i) drawFile(*assembly, i, camera);
        drawSelected(*assembly);
        glDisable(GL_DEPTH_TEST);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void AssemblyGLRender::drawFile(const Assembly& assembly, int file, const CameraState& camera) const
{
    const auto& shown = assembly.files[file];
    const bool isHighlighted = m_highlightedMod >= 0 && shown.mod == m_highlightedMod;
    glUniformMatrix4fv(glGetUniformLocation(m_shader, "uModel"), 1, GL_FALSE, glm::value_ptr(toWorld(assembly, file)));
    glUniform3fv(glGetUniformLocation(m_shader, "uBaseColor"), 1, glm::value_ptr(isHighlighted ? k_selectedColor : fileColor(shown.color)));
    glUniform1f(glGetUniformLocation(m_shader, "uMeshColors"), !isHighlighted && m_cadColors && m_buffers[file]->hasColors() ? 1.0f : 0.0f);
    m_buffers[file]->draw(domain::v1::visibleRanges(*shown.mesh, hiddenParts(assembly, file, camera)));
}

// Over the same part that is there already, and over others in the same place: a file
// can have several versions of a part.
void AssemblyGLRender::drawSelected(const Assembly& assembly) const
{
    if (!m_selected || m_selected->part < 0) return;
    const auto& file = assembly.files[m_selected->file];
    const std::set<int> hidden = hiddenParts(assembly, m_selected->file, m_picture.camera);
    for (int part = m_selected->part; part >= 0; part = file.mesh->parts[part].parent)
        if (hidden.count(part)) return;

    glUniformMatrix4fv(glGetUniformLocation(m_shader, "uModel"), 1, GL_FALSE, glm::value_ptr(toWorld(assembly, m_selected->file)));
    glUniform3fv(glGetUniformLocation(m_shader, "uBaseColor"), 1, glm::value_ptr(k_selectedColor));
    glUniform1f(glGetUniformLocation(m_shader, "uMeshColors"), 0.0f);
    glDepthFunc(GL_LEQUAL);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(-1.0f, -4.0f);
    m_buffers[m_selected->file]->draw(domain::v1::visibleRanges(*file.mesh, hidden, m_selected->part));
    glDisable(GL_POLYGON_OFFSET_FILL);
    glDepthFunc(GL_LESS);
}

float AssemblyGLRender::nearPlaneFor(const CameraState& camera) const
{
    float nearest = (std::max)(0.05f, camera.distance * 0.03f);
    if (!looksInside() || showsInsideOfFrame()) return nearest;

    const BoundingBox box = toolheadBounds();
    const glm::vec3 forward = forwardOf(camera);
    const glm::vec3 eye = camera.target - forward * camera.distance;
    const glm::vec3 half = box.size() * 0.5f;
    return (std::max)(nearest, glm::dot(box.center() - eye, forward) - glm::dot(half, glm::abs(forward)) - k_inFrontOfToolhead);
}

bool AssemblyGLRender::showsInsideOfFrame() const
{
    const Assembly* assembly = m_source();
    return looksInside() && assembly && !assembly->files.empty() && !assembly->found.beams.empty()
        && std::any_of(assembly->shownMods.begin(), assembly->shownMods.end(), [&](int mod) { return assembly->found.mods[mod].seat.has_value(); });
}

std::set<int> AssemblyGLRender::hiddenParts(const Assembly& assembly, int file, const CameraState& camera) const
{
    const auto& shown = assembly.files[file];
    std::set<int> hidden = shown.hiddenParts;
    if (shown.color != 0 || !showsInsideOfFrame()) return hidden;

    const Mesh& mesh = *shown.mesh;
    if (m_partBoxesOf != shown.mesh)
    {
        m_partBoxesOf = shown.mesh;
        m_partBoxes.assign(mesh.parts.size(), {});
        for (size_t part = 0; part < mesh.parts.size(); ++part)
        {
            bool isEmpty = true;
            const IndexRange& range = mesh.partRanges[part];
            for (size_t k = range.first; k < size_t(range.first) + range.count; ++k) grow(m_partBoxes[part], isEmpty, mesh.vertices[mesh.indices[k]].position);
        }
    }

    BoundingBox frame{};
    bool isEmpty = true;
    for (const auto& beam : assembly.found.beams)
    {
        grow(frame, isEmpty, glm::vec3(beam.min));
        grow(frame, isEmpty, glm::vec3(beam.max));
    }
    const auto& beam = assembly.found.beams.front();
    const float thickness = static_cast<float>(beam.max[(beam.axis + 1) % 3] - beam.min[(beam.axis + 1) % 3]);
    // The same axes as the file of the printer, in which z is up.
    const glm::vec3 forward = glm::inverse(glm::mat3(printerToWorld(assembly))) * forwardOf(camera);
    for (int part = 0; part < static_cast<int>(mesh.parts.size()); ++part)
    {
        if (mesh.partRanges[part].count == 0) continue;
        // Not turned, only moved.
        const glm::vec3 a(shown.placement * glm::vec4(m_partBoxes[part].min, 1.0f)), b(shown.placement * glm::vec4(m_partBoxes[part].max, 1.0f));
        // The skirts stay, which are below the openings.
        if (b.z < frame.min.z + 2.0f * thickness) continue;
        for (int axis = 0; axis < 3; ++axis)
            if ((forward[axis] > 0.1f && b[axis] < frame.min[axis] + k_onFrame) || (forward[axis] < -0.1f && a[axis] > frame.max[axis] - k_onFrame))
                hidden.insert(part);
    }
    return hidden;
}

std::optional<AssemblyGLRender::Hit> AssemblyGLRender::nearest(const glm::vec3& origin, const glm::vec3& direction,
    const CameraState& camera) const
{
    const glm::vec3 forward = glm::normalize(camera.target - origin);
    const float closest = nearPlaneFor(camera) / (std::max)(glm::dot(glm::normalize(direction), forward), 0.01f);
    const Assembly* assembly = m_source();
    std::optional<Hit> best;
    for (int i = 0; assembly && i < static_cast<int>(assembly->files.size()); ++i)
    {
        const auto& file = assembly->files[i];
        const glm::mat4 toMesh = glm::inverse(toWorld(*assembly, i));
        const glm::vec3 from(toMesh * glm::vec4(origin, 1.0f));
        const glm::vec3 along(toMesh * glm::vec4(direction, 0.0f));
        const Mesh& mesh = *file.mesh;
        for (const IndexRange& range : domain::v1::visibleRanges(mesh, hiddenParts(*assembly, i, camera)))
        {
            for (size_t k = range.first; k + 3 <= size_t(range.first) + range.count; k += 3)
            {
                const float distance = hitTriangle(from, along, mesh.vertices[mesh.indices[k]].position,
                    mesh.vertices[mesh.indices[k + 1]].position, mesh.vertices[mesh.indices[k + 2]].position);
                if (distance > closest && (!best || distance < best->distance)) best = Hit{ distance, i, k };
            }
        }
    }
    return best;
}

RaycastHit AssemblyGLRender::raycast(const glm::vec3& origin, const glm::vec3& direction, const CameraState& camera)
{
    RaycastHit hit;
    if (const auto found = nearest(origin, direction, camera))
    {
        hit.hit = true;
        hit.distance = found->distance;
        hit.point = origin + direction * found->distance;
    }
    return hit;
}

std::optional<AssemblyGLRender::PartId> AssemblyGLRender::pick(const glm::vec3& origin, const glm::vec3& direction,
    const CameraState& camera)
{
    const auto found = nearest(origin, direction, camera);
    if (!found) return std::nullopt;

    // The last one that it is in, because each part is followed by those in it.
    PartId id{ found->file, -1 };
    const Mesh& mesh = *m_source()->files[found->file].mesh;
    for (int i = 0; i < static_cast<int>(mesh.partRanges.size()); ++i)
    {
        const IndexRange& range = mesh.partRanges[i];
        if (found->index >= range.first && found->index < size_t(range.first) + range.count) id.part = i;
    }
    return id;
}

BoundingBox AssemblyGLRender::boundsOf(const Assembly& assembly, int file, const std::vector<int>* parts)
{
    const Mesh& mesh = *assembly.files[file].mesh;
    const glm::mat4 world = toWorld(assembly, file);
    BoundingBox box{};
    bool isEmpty = true;
    if (!parts)
    {
        for (int corner = 0; corner < 8; ++corner)
            grow(box, isEmpty, glm::vec3(world * glm::vec4(corner & 1 ? mesh.bounds.max.x : mesh.bounds.min.x,
                corner & 2 ? mesh.bounds.max.y : mesh.bounds.min.y, corner & 4 ? mesh.bounds.max.z : mesh.bounds.min.z, 1.0f)));
        return box;
    }
    for (const int part : *parts)
    {
        const IndexRange& range = mesh.partRanges[part];
        for (size_t k = range.first; k < size_t(range.first) + range.count; ++k)
            grow(box, isEmpty, glm::vec3(world * glm::vec4(mesh.vertices[mesh.indices[k]].position, 1.0f)));
    }
    return box;
}

BoundingBox AssemblyGLRender::wholeBounds() const
{
    const Assembly* assembly = m_source();
    if (!assembly || assembly->files.empty()) return {};
    BoundingBox box = boundsOf(*assembly, 0);
    for (int i = 1; i < static_cast<int>(assembly->files.size()); ++i)
    {
        // Files can have other things in them that are not shown, so not their boxes.
        const auto& file = assembly->files[i];
        if (file.mod < 0 || file.isOfToolhead) continue;
        const auto added = visibleBounds(*assembly, i);
        if (!added) continue;
        box.min = glm::min(box.min, added->min);
        box.max = glm::max(box.max, added->max);
    }
    return box;
}

std::optional<BoundingBox> AssemblyGLRender::visibleBounds(const Assembly& assembly, int index)
{
    const auto& file = assembly.files[index];
    const auto& all = file.mesh->parts;
    if (all.empty()) return boundsOf(assembly, index);
    std::vector<int> parts;
    for (int part = 0; part < static_cast<int>(all.size()); ++part)
    {
        if (all[part].nested > 0) continue;
        bool isHidden = false;
        for (int in = part; in >= 0 && !isHidden; in = all[in].parent) isHidden = file.hiddenParts.count(in) != 0;
        if (!isHidden) parts.push_back(part);
    }
    if (parts.empty()) return std::nullopt;
    return boundsOf(assembly, index, &parts);
}

BoundingBox AssemblyGLRender::modBounds(int mod) const
{
    const Assembly* assembly = m_source();
    std::optional<BoundingBox> box;
    for (int i = 1; assembly && i < static_cast<int>(assembly->files.size()); ++i)
    {
        if (assembly->files[i].mod != mod) continue;
        const auto added = visibleBounds(*assembly, i);
        if (!added) continue;
        if (box && !assembly->found.mods[mod].seat)
        {
            if (added->center().x > box->center().x) box = added;
        }
        else box = box ? BoundingBox{ glm::min(box->min, added->min), glm::max(box->max, added->max) } : *added;
    }
    return box ? *box : toolheadBounds();
}

CameraState AssemblyGLRender::cameraForPart(int mod, float fovYRadians, float aspect) const
{
    if (mod < 0) return cameraFor(toolheadBounds(), fovYRadians, aspect);

    const Assembly& assembly = *m_source();
    BoundingBox box = modBounds(mod);
    const auto& wanted = assembly.found.mods[mod];
    const bool isOnPrinter = wanted.toolhead.empty() && !wanted.isOnToolheadNow;
    // With a bit of what is around it, to see where it is.
    const glm::vec3 margin = glm::max(box.size() * 0.12f, (glm::vec3(isOnPrinter ? k_leastAroundPart : k_leastOfToolhead) - box.size()) * 0.5f);
    const BoundingBox around{ box.min - margin, box.max + margin };

    CameraState camera = cameraFor(around, fovYRadians, aspect);
    if (wanted.seat) return camera;   // those face the inside
    const BoundingBox whole = isOnPrinter ? boundsOf(assembly, 0) : toolheadBounds();
    const glm::vec3 from = (box.center() - whole.center()) / glm::max(whole.size() * 0.5f, glm::vec3(1.0f));
    const float least = isOnPrinter ? k_atSideOfPrinter : k_atSideOfToolhead;
    const float sideways = std::abs(from.x);
    if (from.z >= sideways || (std::max)(sideways, std::abs(from.z)) < least) return camera;
    if (std::abs(from.x) > std::abs(from.z)) camera.yaw = from.x > 0.0f ? 0.5f : glm::pi<float>() - 0.5f;
    else camera.yaw = -glm::half_pi<float>() + 0.5f;
    camera.distance = distanceFor(around, camera, fovYRadians, aspect);
    return camera;
}

BoundingBox AssemblyGLRender::toolheadBounds() const
{
    const Assembly* assembly = m_source();
    if (!assembly || assembly->files.empty()) return {};
    if (assembly->version == m_toolheadBoundsVersion) return m_toolheadBounds;

    const bool knowsReplaced = !assembly->replacedParts.empty();
    const BoundingBox around = knowsReplaced ? boundsOf(*assembly, 0, &assembly->replacedParts) : wholeBounds();
    // Files of toolheads can have a rail or a piece of the frame in them.
    const glm::vec3 margin(knowsReplaced ? k_biggerThanReplaced : 0.0f);
    m_toolheadBounds = around;
    int files = 0;
    for (int i = 1; i < static_cast<int>(assembly->files.size()); ++i)
    {
        if (!assembly->files[i].isOfToolhead) continue;
        ++files;
        const BoundingBox box = visibleBounds(*assembly, i).value_or(around);
        const glm::vec3 min = glm::max(box.min, around.min - margin), max = glm::min(box.max, around.max + margin);
        m_toolheadBounds.min = glm::min(knowsReplaced || files > 1 ? m_toolheadBounds.min : min, min);
        m_toolheadBounds.max = glm::max(knowsReplaced || files > 1 ? m_toolheadBounds.max : max, max);
    }
    m_toolheadBoundsVersion = assembly->version;
    return m_toolheadBounds;
}

CameraState AssemblyGLRender::cameraFor(const BoundingBox& box, float fovYRadians, float aspect)
{
    CameraState camera;
    camera.target = box.center();
    camera.yaw = glm::half_pi<float>() - 0.5f;
    camera.pitch = 0.35f;
    camera.distance = distanceFor(box, camera, fovYRadians, aspect);
    return camera;
}
