#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

#include "adapters/rendering/AxisArrows.h"
#include "domain/DataContext.h"

#include <glm/gtc/constants.hpp>

#include <cmath>
#include <cstdint>

namespace {
    // Adds the surface between two circles around the X axis. A radius of 0
    // makes it a cone tip or a flat disc. `normalX` and `normalOut` are the
    // parts of the normal along the axis and away from it.
    void addBand(domain::v1::Mesh& mesh, float x0, float radius0, float x1, float radius1,
        float normalX, float normalOut)
    {
        constexpr int kSegments = 32;
        const uint32_t first = (uint32_t)mesh.vertices.size();

        for (int i = 0; i <= kSegments; ++i)
        {
            const float angle = glm::two_pi<float>() * (float)i / (float)kSegments;
            const float y = std::cos(angle), z = std::sin(angle);
            const glm::vec3 normal(normalX, normalOut * y, normalOut * z);
            mesh.vertices.push_back({ glm::vec3(x0, radius0 * y, radius0 * z), normal });
            mesh.vertices.push_back({ glm::vec3(x1, radius1 * y, radius1 * z), normal });
        }
        for (uint32_t i = 0; i < (uint32_t)kSegments; ++i)
        {
            const uint32_t a = first + i * 2;
            for (uint32_t index : { a, a + 1, a + 2, a + 2, a + 1, a + 3 })
                mesh.indices.push_back(index);
        }
    }

    std::shared_ptr<domain::v1::Model> buildArrowAlongX()
    {
        constexpr float neck = AxisArrows::kLength - AxisArrows::kHeadLength;
        constexpr float shaft = AxisArrows::kShaftRadius;
        constexpr float head = AxisArrows::kHeadRadius;

        auto mesh = std::make_shared<domain::v1::Mesh>();
        // Starts a little behind the origin, so that the three shafts close
        // the corner where they meet.
        addBand(*mesh, -shaft, 0.0f, -shaft, shaft, -1.0f, 0.0f);
        addBand(*mesh, -shaft, shaft, neck, shaft, 0.0f, 1.0f);
        addBand(*mesh, neck, shaft, neck, head, -1.0f, 0.0f);
        const glm::vec2 slope = glm::normalize(glm::vec2(head, AxisArrows::kHeadLength));
        addBand(*mesh, neck, head, AxisArrows::kLength, 0.0f, slope.x, slope.y);

        mesh->bounds.min = glm::vec3(-shaft, -head, -head);
        mesh->bounds.max = glm::vec3(AxisArrows::kLength, head, head);

        auto model = std::make_shared<domain::v1::Model>();
        model->label = "Axis arrow";
        model->mesh = mesh;
        return model;
    }
}

void AxisArrows::render(GLuint shader, const domain::v1::RenderCameraContext& cameraContext,
    glm::vec2 instanceCenter, float ghostFactor)
{
    if (!m_arrow)
    {
        m_arrow = std::make_shared<RenderModel>();
        m_arrow->create(buildArrowAlongX(), instanceCenter);
        m_arrow->instanceId = "axis-arrow";
    }

    // Rotations in degrees that turn X into each axis.
    const struct { glm::vec3 rotation, color; } axes[] = {
        { glm::vec3(0.0f, 0.0f, 0.0f), kColorX },
        { glm::vec3(0.0f, 0.0f, 90.0f), kColorY },
        { glm::vec3(0.0f, -90.0f, 0.0f), kColorZ },
    };
    for (const auto& axis : axes)
    {
        Transform transform{};
        transform.rotation = axis.rotation;
        transform.scale = glm::vec3(1.0f);
        m_arrow->draw(m_strategy, RenderDrawState{ axis.color, ghostFactor }, cameraContext,
            transform, shader, instanceCenter);
    }
}
