#pragma once

#include "adapters/rendering/I3DViewportGLRender.h"
#include "adapters/rendering/MeshBuffers.h"
#include "domain/ModelCache.h"
#include "ports/IAssemblyService.h"
#include "ports/IMeshLodService.h"

#include <glad/glad.h>

#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <vector>

// Draws the printer with a toolhead on it. The bottom of the printer is at world
// Y = 0, with its middle at the origin, and its front faces world +Z.
class AssemblyGLRender final : public I3DViewportGLRender
{
public:
    // A part nested in one of the files, or for -1 the whole file.
    struct PartId
    {
        int file = -1;
        int part = -1;
        bool operator==(const PartId& other) const { return file == other.file && part == other.part; }
    };

    // Asked for the assembly in every frame.
    explicit AssemblyGLRender(std::function<const ports::Assembly*()> source) : m_source(std::move(source)) {}

    const char* name() const override { return "Assembly"; }
    // Does nothing if it would be the same picture, because a printer can have
    // millions of triangles.
    void render(uint32_t width, uint32_t height, const CameraState& camera, const ViewportRenderContext& ctx) override;
    GLuint getTexture() const override { return m_colorTexture; }
    // Only says how far it is. For the part, use pick().
    RaycastHit raycast(const glm::vec3& origin, const glm::vec3& direction, const CameraState& camera) override;

    // The innermost part that this ray hits first.
    std::optional<PartId> pick(const glm::vec3& origin, const glm::vec3& direction, const CameraState& camera);

    // The color for AssemblyFile::color, unless the colors of the CAD files are shown.
    static glm::vec3 fileColor(int color);

    // Draws with fewer triangles while the camera moves, and where the difference is too
    // small to see. Without it, always with all of them.
    void setMeshLodService(ports::IMeshLodService* service) { m_meshLod = service; }

    bool* cadColors() { return &m_cadColors; }
    // Leaves out what is between the camera and the toolhead, such as the door. With a
    // mod that is screwed to a beam only what is on the outside of the frame, to see
    // that mod too.
    bool* lookInside() { return &m_lookInside; }

    const std::optional<PartId>& selected() const { return m_selected; }
    void select(std::optional<PartId> part) { m_selected = part; }

    // Around what was added to the printer and the parts that it replaces.
    domain::v1::BoundingBox toolheadBounds() const;
    domain::v1::BoundingBox wholeBounds() const;
    // Sees all of a box, from the front and a little to the right.
    static CameraState cameraFor(const domain::v1::BoundingBox& box, float fovYRadians, float aspect);

private:
    struct Hit
    {
        float distance;
        int file;
        size_t index;   // of the first corner of the triangle
    };
    // How far from the camera the picture starts, along the middle of the view.
    float nearPlaneFor(const CameraState& camera) const;
    // Or else looking inside starts at the toolhead.
    bool showsInsideOfFrame() const;
    // Also those on the outside of the frame, on the sides that the camera looks through.
    std::set<int> hiddenParts(const ports::Assembly& assembly, int file, const CameraState& camera) const;
    std::optional<Hit> nearest(const glm::vec3& origin, const glm::vec3& direction, const CameraState& camera) const;

    void ensureGl();
    void ensureFramebuffer(uint32_t width, uint32_t height);
    // Is the camera moving, or so far away that fewer triangles look the same?
    bool canBeSimple(const CameraState& camera, uint32_t height);
    // Puts the files on the graphics card, the simplified ones if `isSimple` and they
    // are ready. Says how many of those there are.
    int chooseMeshes(const ports::Assembly* assembly, bool isSimple);
    void drawFile(const ports::Assembly& assembly, int file, const CameraState& camera) const;
    void drawSelected(const ports::Assembly& assembly) const;
    static glm::mat4 printerToWorld(const ports::Assembly& assembly);   // from the coordinates of its file
    static glm::mat4 toWorld(const ports::Assembly& assembly, int file);
    static domain::v1::BoundingBox boundsOf(const ports::Assembly& assembly, int file, const std::vector<int>* parts = nullptr);

    std::function<const ports::Assembly*()> m_source;
    bool m_cadColors = true;
    bool m_lookInside = true;
    std::optional<PartId> m_selected;

    // What the picture was made with.
    struct Picture
    {
        int version = -1;
        uint32_t width = 0, height = 0;
        CameraState camera{};
        bool cadColors = false, lookInside = false;
        int simplified = 0;   // how many of the files
        std::optional<PartId> selected;
    };
    static bool isSameCamera(const CameraState& a, const CameraState& b);
    bool isSamePicture(const Picture& picture) const;
    Picture m_picture;

    ports::IMeshLodService* m_meshLod = nullptr;
    std::optional<CameraState> m_lastCamera;
    std::chrono::steady_clock::time_point m_cameraMovedAt{};

    mutable domain::v1::BoundingBox m_toolheadBounds;
    mutable int m_toolheadBoundsVersion = -1;

    // Around the parts of the printer, in the coordinates of its mesh.
    mutable std::shared_ptr<const domain::v1::Mesh> m_partBoxesOf;
    mutable std::vector<domain::v1::BoundingBox> m_partBoxes;

    // Kept as long as the files are shown, by their place in Assembly::files.
    struct FileMeshes
    {
        // Made when they are drawn for the first time.
        std::shared_ptr<domain::v1::Mesh> original, simplified;
        std::shared_ptr<const MeshBuffers> originalBuffers, simplifiedBuffers;
        bool isSimple = false;   // in this picture

        const domain::v1::Mesh& mesh() const { return isSimple ? *simplified : *original; }
        const MeshBuffers& buffers() const { return isSimple ? *simplifiedBuffers : *originalBuffers; }
    };
    std::vector<FileMeshes> m_files;

    bool m_glInitialized = false;
    GLuint m_shader = 0;
    GLuint m_fbo = 0, m_colorTexture = 0, m_depthRenderbuffer = 0;
    uint32_t m_fboWidth = 0, m_fboHeight = 0;
};
