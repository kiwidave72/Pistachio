#include "adapters/plugins/ApplicationPlugin/PlateArranger.h"

#include "adapters/plugins/ApplicationPlugin/MeshPlacement.h"
#include "core/GuidUtils.h"
#include "domain/MeshPieces.h"

#include <glm/glm.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace {

    constexpr float k_pi = 3.14159265f;
    constexpr float k_partGap = 10.0f;       // mm between parts
    constexpr float k_parkingOffset = 20.0f; // mm past the corner, for parts that are too big

    // The space a part takes up on a plate. Ignores rotation and scale.
    struct Footprint
    {
        glm::vec2 halfSize{ 0.0f };

        // From the mesh's own origin, which is what transform.position places
        // and can be anywhere, to the middle of the footprint.
        glm::vec2 centerOffset{ 0.0f };

        // Components that were moved on their own stay with the rest of the part.
        Footprint(const Mesh& mesh, const domain::v1::ModelInstance& part)
        {
            const auto bounds = part.movedParts.empty() ? mesh.bounds
                : domain::v1::boundsWithMoved(mesh, part.movedParts, -1,
                    Transform{ glm::vec3(0.0f), glm::vec3(0.0f), glm::vec3(1.0f) });
            const glm::vec2 min(bounds.min);
            const glm::vec2 max(bounds.max);
            halfSize = (max - min) * 0.5f;
            centerOffset = (min + max) * 0.5f;
        }

        float area() const { return 4.0f * halfSize.x * halfSize.y; }
    };

    // Where there is room on one plate. Positions are in the space parts are
    // placed in, which runs from (0, 0) at the front left corner to the size of
    // the bed. That is not the space the plate's own mesh is modelled in.
    class PlateSpace
    {
    public:
        explicit PlateSpace(domain::v1::BuildPlate& plate)
            : m_plate(&plate)
        {
            const auto& bounds = plate.buildPlateModel->mesh->bounds;
            m_halfBed = glm::vec2(bounds.max.x - bounds.min.x, bounds.max.y - bounds.min.y) * 0.5f;
        }

        domain::v1::BuildPlate& plate() const { return *m_plate; }
        glm::vec2 bedSize() const { return m_halfBed * 2.0f; }

        bool fitsWhenEmpty(glm::vec2 halfSize) const
        {
            return halfSize.x <= m_halfBed.x && halfSize.y <= m_halfBed.y;
        }

        void occupy(glm::vec2 center, glm::vec2 halfSize) { m_taken.push_back({ center, halfSize }); }

        // The free spot nearest to the middle of the plate.
        std::optional<glm::vec2> findSpot(glm::vec2 halfSize)
        {
            if (!fitsWhenEmpty(halfSize)) return std::nullopt;

            // The space only shrinks, so what did not fit before still does
            // not. Saves a full search for every copy of a part.
            for (const glm::vec2& failed : m_failedSizes)
                if (halfSize.x >= failed.x && halfSize.y >= failed.y) return std::nullopt;

            const float maxRadius = glm::length(m_halfBed);
            for (float r = 0.0f; r < maxRadius; r += 2.0f)
            {
                const int steps = std::max(1, static_cast<int>(2.0f * k_pi * r / 4.0f));
                for (int i = 0; i < steps; ++i)
                {
                    const float angle = 2.0f * k_pi * i / steps;
                    const glm::vec2 center = m_halfBed + r * glm::vec2(std::cos(angle), std::sin(angle));
                    if (isFree(center, halfSize)) return center;
                }
            }

            m_failedSizes.push_back(halfSize);
            return std::nullopt;
        }

    private:
        struct Taken { glm::vec2 center, halfSize; };

        bool isFree(glm::vec2 center, glm::vec2 halfSize) const
        {
            if (std::abs(center.x - m_halfBed.x) + halfSize.x > m_halfBed.x ||
                std::abs(center.y - m_halfBed.y) + halfSize.y > m_halfBed.y)
                return false;

            return std::none_of(m_taken.begin(), m_taken.end(), [&](const Taken& other)
                {
                    return std::abs(center.x - other.center.x) < halfSize.x + other.halfSize.x + k_partGap
                        && std::abs(center.y - other.center.y) < halfSize.y + other.halfSize.y + k_partGap;
                });
        }

        domain::v1::BuildPlate* m_plate;
        glm::vec2 m_halfBed{ 0.0f };
        std::vector<Taken> m_taken;
        std::vector<glm::vec2> m_failedSizes;
    };

    std::shared_ptr<Mesh> meshOf(const domain::v1::ModelInstance& part, const domain::v1::ModelCache& cache)
    {
        const auto model = cache.getModel(part.modelHash);
        return model ? model->mesh : nullptr;
    }

    bool hasMesh(const domain::v1::BuildPlate& plate)
    {
        return plate.buildPlateModel && plate.buildPlateModel->mesh;
    }

    // A plate with the parts that are already on it.
    PlateSpace spaceAround(domain::v1::BuildPlate& plate, const domain::v1::ModelCache& cache)
    {
        PlateSpace space(plate);
        for (const auto& part : plate.modelInstances)
        {
            const auto mesh = part ? meshOf(*part, cache) : nullptr;
            if (!mesh) continue;

            const Footprint footprint(*mesh, *part);
            const auto& position = part->transform.position;
            space.occupy(glm::vec2(position.x, position.y) + footprint.centerOffset, footprint.halfSize);
        }
        return space;
    }

    void place(domain::v1::ModelInstance& part, const Mesh& mesh, const Footprint& footprint, glm::vec2 footprintCenter)
    {
        const glm::vec2 origin = footprintCenter - footprint.centerOffset;
        part.transform.position = glm::vec3(origin.x, origin.y, restingHeight(mesh));
    }

}

std::string numberedPlateName(const domain::v1::Project& project, const std::string& base, size_t number)
{
    for (;; ++number)
    {
        const std::string name = base + " " + std::to_string(number);
        const bool isUsed = std::any_of(project.buildPlates.begin(), project.buildPlates.end(),
            [&](const domain::v1::BuildPlate* plate) { return plate && plate->name == name; });
        if (!isUsed) return name;
    }
}

domain::v1::BuildPlate& addPlateLike(const domain::v1::BuildPlate& original, domain::v1::Project& project,
    const std::string& name, const std::string& label)
{
    auto plate = std::make_unique<domain::v1::BuildPlate>();
    plate->Id = utils::generateGuid();
    plate->name = name;
    plate->label = label;
    plate->buildPlateModel = original.buildPlateModel;

    project.buildPlates.push_back(plate.get());
    return *plate.release();
}

ports::ArrangeResult arrangeBuildPlate(domain::v1::Project& project, domain::v1::BuildPlate& plate,
    const domain::v1::ModelCache& cache, Overflow overflow)
{
    ports::ArrangeResult result;
    if (!hasMesh(plate))
    {
        printf("[ARRANGE] Error: the build plate has no mesh.\n");
        return result;
    }

    const auto start = std::chrono::steady_clock::now();

    // The first one is the plate itself, which starts empty. New plates are
    // added at the end, so the parts after it can use them too.
    std::vector<PlateSpace> spaces{ PlateSpace(plate) };
    if (overflow == Overflow::AnyPlate)
    {
        for (auto* other : project.buildPlates)
            if (other && other != &plate && other->visible && hasMesh(*other)) spaces.push_back(spaceAround(*other, cache));
    }

    struct Part
    {
        std::unique_ptr<domain::v1::ModelInstance> instance;
        std::shared_ptr<Mesh> mesh;
        float area = 0.0f;
    };
    std::vector<Part> parts;
    for (auto& instance : plate.modelInstances)
    {
        if (!instance) continue;
        Part part;
        part.mesh = meshOf(*instance, cache);
        part.area = part.mesh ? Footprint(*part.mesh, *instance).area() : 0.0f;
        part.instance = std::move(instance);
        parts.push_back(std::move(part));
    }
    plate.modelInstances.clear();

    std::stable_sort(parts.begin(), parts.end(),
        [](const Part& a, const Part& b) { return a.area > b.area; });

    for (Part& part : parts)
    {
        const std::string name = part.instance->name;
        if (!part.mesh)
        {
            printf("[ARRANGE] Skipped \"%s\": it has no mesh.\n", name.c_str());
            plate.modelInstances.push_back(std::move(part.instance));
            continue;
        }

        const Footprint footprint(*part.mesh, *part.instance);

        // Plates are only added in sizes the project already has, so another
        // one would not help a part that is too big for all of these.
        const auto bigEnough = std::find_if(spaces.begin(), spaces.end(),
            [&](const PlateSpace& space) { return space.fitsWhenEmpty(footprint.halfSize); });
        if (bigEnough == spaces.end())
        {
            printf("[ARRANGE] FAILED to place \"%s\": it is bigger than the build plate.\n", name.c_str());
            const glm::vec2 bed = spaces.front().bedSize();
            place(*part.instance, *part.mesh, footprint, parts.size() == 1 ? bed * 0.5f : bed + k_parkingOffset);
            plate.modelInstances.push_back(std::move(part.instance));
            result.tooBig.push_back(name);
            continue;
        }

        PlateSpace* target = nullptr;
        std::optional<glm::vec2> spot;
        for (PlateSpace& space : spaces)
        {
            spot = space.findSpot(footprint.halfSize);
            if (!spot) continue;
            target = &space;
            break;
        }

        if (!spot)
        {
            spaces.emplace_back(overflow == Overflow::OwnPlates
                ? addPlateLike(plate, project, numberedPlateName(project, plate.name, 2), plate.label)
                : addPlateLike(bigEnough->plate(), project,
                    numberedPlateName(project, "Plate", project.buildPlates.size() + 1), "Added by arrange"));
            target = &spaces.back();
            spot = target->findSpot(footprint.halfSize);
            ++result.platesAdded;
        }

        target->occupy(*spot, footprint.halfSize);
        place(*part.instance, *part.mesh, footprint, *spot);
        target->plate().modelInstances.push_back(std::move(part.instance));
        if (&target->plate() != &plate) ++result.movedToOtherPlates;

        printf("[ARRANGE] Placed \"%s\" on %s at (%g, %g)\n", name.c_str(),
            target->plate().name.c_str(), spot->x, spot->y);
    }

    const std::chrono::duration<double, std::milli> elapsed = std::chrono::steady_clock::now() - start;
    printf("[ARRANGE] Done in %.1f ms | parts=%zu movedToOtherPlates=%d platesAdded=%d tooBig=%zu\n",
        elapsed.count(), parts.size(), result.movedToOtherPlates, result.platesAdded, result.tooBig.size());
    return result;
}
