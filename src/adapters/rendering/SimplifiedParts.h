#pragma once
#include "adapters/rendering/MeshBuffers.h"
#include "adapters/rendering/RenderCameraContext.h"
#include "ports/IMeshLodService.h"
#include <glm/glm.hpp>
#include <cstdint>
#include <map>
#include <memory>
#include <utility>

// A mesh with fewer triangles, ready to draw. Shared by all copies of a part.
struct SimplifiedMesh
{
    explicit SimplifiedMesh(std::shared_ptr<domain::v1::Mesh> source) : mesh(std::move(source)), buffers(*mesh) {}

    std::shared_ptr<domain::v1::Mesh> mesh;
    MeshBuffers buffers;
};

// Decides which parts are drawn simplified: those so far from the camera that
// the difference is hard to see.
class SimplifiedParts
{
public:
    // The difference with the original can be this big on screen.
    static constexpr float kMaxErrorPixels = 0.5f;

    // Once per frame, before pick(). Without a service, every part is drawn
    // with its original mesh.
    void begin(ports::IMeshLodService* service, const domain::v1::RenderCameraContext& cameraContext,
        uint32_t viewportHeight);

    // Null if the original has to be drawn: it is close, or the simplified one
    // is not ready.
    std::shared_ptr<const SimplifiedMesh> pick(const std::shared_ptr<domain::v1::Mesh>& original,
        const glm::mat4& modelMatrix);

private:
    ports::IMeshLodService* m_service = nullptr;   // only valid until the end of the frame
    glm::vec3 m_camPos{ 0.0f };
    float m_pixelsAtOneMm = 0.0f;   // how big 1 mm is on screen, 1 mm from the camera

    // By original. Null if that one has no simplified copy.
    std::map<std::weak_ptr<domain::v1::Mesh>, std::shared_ptr<const SimplifiedMesh>, std::owner_less<>> m_meshes;
};
