#include "adapters/loaders/BuildPlateMesh.h"

#include "adapters/loaders/StlLoaderAdapter.h"
#include "adapters/scanning/FolderScanner.h"

#include <cstdio>
#include <string>

namespace {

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

std::shared_ptr<domain::v1::Model> loadBuildPlateModel(domain::v1::ModelCache& cache, glm::vec2 size)
{
    // Relative to the working directory, like the icon fonts.
    const std::string path = "Assets/STL/BuildPlate.stl";

    StlLoaderAdapter loader(cache);
    if (!loader.load(path))
    {
        printf("[BuildPlateMesh] could not load build plate mesh: %s\n", path.c_str());
        return nullptr;
    }

    // The loaded mesh is shared through the cache, so it is copied.
    auto plateModel = domain::v1::createModel();
    plateModel->mesh = resized(*loader.getMesh(), size);
    plateModel->Id = adapters::scanning::FolderScanner().scanFile(path).file.fileHash;
    return plateModel;
}
