#include "adapters/plugins/ApplicationPlugin/BuildPlateModels.h"

#include "adapters/loaders/BuildPlateMesh.h"
#include "ports/BedSize.h"
#include "ports/ProjectProfiles.h"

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

    glm::vec2 plateSize(const domain::v1::Project& project, const ports::IConfigPort& config)
    {
        return ports::bedSize(config, ports::completeProfile(config, project.profile).printer);
    }

}

void attachBuildPlateModels(domain::v1::Workspace& ws, domain::v1::ModelCache& cache, const ports::IConfigPort& config)
{
    for (auto* project : ws.projects)
    {
        if (!project) continue;

        const glm::vec2 size = plateSize(*project, config);
        std::shared_ptr<domain::v1::Model> plateModel;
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

bool hasOtherPlateSize(const domain::v1::Workspace& ws, const ports::IConfigPort& config)
{
    for (const auto* project : ws.projects)
    {
        if (!project) continue;
        const glm::vec2 size = plateSize(*project, config);
        for (const auto* plate : project->buildPlates)
            if (plate && hasMesh(*plate) && !isOfSize(*plate->buildPlateModel->mesh, size)) return true;
    }
    return false;
}
