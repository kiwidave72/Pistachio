#include "adapters/plugins/ApplicationPlugin/BuildPlateModels.h"

#include "adapters/loaders/StlLoaderAdapter.h"
#include "adapters/scanning/FolderScanner.h"

#include <cmath>
#include <cstdio>
#include <memory>
#include <string>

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

    // Moves the right and back sides of the plate, instead of scaling it, so
    // that the bevels along its edges keep their shape.
    std::shared_ptr<domain::v1::Mesh> resized(const domain::v1::Mesh& source, glm::vec2 size)
    {
        auto mesh = domain::v1::createMesh(source);
        const glm::vec3 middle = source.bounds.center();
        const glm::vec3 growth = glm::vec3(size, source.bounds.size().z) - source.bounds.size();

        for (auto& vertex : mesh->vertices)
        {
            if (vertex.position.x > middle.x) vertex.position.x += growth.x;
            if (vertex.position.y > middle.y) vertex.position.y += growth.y;
        }
        mesh->bounds.max += growth;
        mesh->center = mesh->bounds.center();
        mesh->radius = glm::length(mesh->bounds.size()) * 0.5f;
        return mesh;
    }

}

void attachBuildPlateModels(domain::v1::Workspace& ws, domain::v1::ModelCache& cache, glm::vec2 size)
{
    // Relative to the working directory, like the icon fonts.
    const std::string path = "Assets/STL/BuildPlate.stl";

    std::shared_ptr<domain::v1::Model> plateModel;

    for (auto* project : ws.projects)
    {
        if (!project) continue;

        for (auto* buildPlate : project->buildPlates)
        {
            if (!buildPlate) continue;
            if (hasMesh(*buildPlate) && isOfSize(*buildPlate->buildPlateModel->mesh, size)) continue;

            if (!plateModel)
            {
                StlLoaderAdapter loader(cache);
                if (!loader.load(path))
                {
                    printf("[Application] could not load build plate mesh: %s\n", path.c_str());
                    return;
                }

                // The loaded mesh is shared through the cache, so it is copied.
                plateModel = domain::v1::createModel();
                plateModel->mesh = resized(*loader.getMesh(), size);
                plateModel->Id = adapters::scanning::FolderScanner().scanFile(path).file.fileHash;
            }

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
