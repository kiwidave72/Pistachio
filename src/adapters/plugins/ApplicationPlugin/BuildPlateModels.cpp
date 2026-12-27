#include "adapters/plugins/ApplicationPlugin/BuildPlateModels.h"

#include "adapters/loaders/BuildPlateMesh.h"

#include <cmath>
#include <memory>

namespace {

    bool hasMesh(const domain::v1::BuildPlate& plate)
    {
        return plate.buildPlateModel && plate.buildPlateModel->mesh;
    }

    bool isOfSize(const domain::v1::Mesh& mesh, glm::vec2 size)
    {
        const glm::vec3 current = mesh.bounds.size();
        return std::abs(current.x - size.x) < 0.01f && std::abs(current.y - size.y) < 0.01f;
    }

}

void attachBuildPlateModels(domain::v1::Workspace& ws, domain::v1::ModelCache& cache, glm::vec2 size)
{
    std::shared_ptr<domain::v1::Model> plateModel;

    for (auto* project : ws.projects)
    {
        if (!project) continue;

        for (auto* buildPlate : project->buildPlates)
        {
            if (!buildPlate) continue;
            if (hasMesh(*buildPlate) && isOfSize(*buildPlate->buildPlateModel->mesh, size)) continue;

            if (!plateModel) plateModel = loadBuildPlateModel(cache, size);
            if (!plateModel) return;

            buildPlate->buildPlateModel = plateModel;
        }
    }
}

bool hasOtherPlateSize(const domain::v1::Workspace& ws, glm::vec2 size)
{
    for (const auto* project : ws.projects)
    {
        if (!project) continue;
        for (const auto* plate : project->buildPlates)
            if (plate && hasMesh(*plate) && !isOfSize(*plate->buildPlateModel->mesh, size)) return true;
    }
    return false;
}
