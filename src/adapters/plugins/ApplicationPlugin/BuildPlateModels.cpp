#include "adapters/plugins/ApplicationPlugin/BuildPlateModels.h"

#include "adapters/loaders/StlLoaderAdapter.h"
#include "adapters/scanning/FolderScanner.h"

#include <cstdio>
#include <memory>
#include <string>

void attachBuildPlateModels(domain::v1::Workspace& ws, domain::v1::ModelCache& cache)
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
            if (buildPlate->buildPlateModel && buildPlate->buildPlateModel->mesh) continue;

            if (!plateModel)
            {
                StlLoaderAdapter loader(cache);
                if (!loader.load(path))
                {
                    printf("[Application] could not load build plate mesh: %s\n", path.c_str());
                    return;
                }

                plateModel = domain::v1::createModel();
                plateModel->mesh = loader.getMesh();
                plateModel->Id = adapters::scanning::FolderScanner().scanFile(path).file.fileHash;
            }

            buildPlate->buildPlateModel = plateModel;
        }
    }
}
