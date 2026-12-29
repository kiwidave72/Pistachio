#include "adapters/loaders/PartMeshLoader.h"

#include "adapters/loaders/StlLoaderAdapter.h"
#include "ports/IStepReader.h"

#include <algorithm>
#include <cctype>

namespace {

    std::string lowerCaseExtension(const std::filesystem::path& path)
    {
        std::string extension = path.extension().u8string();
        std::transform(extension.begin(), extension.end(), extension.begin(),
            [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return extension;
    }

    ports::StepReadResult readStep(const std::string& path, const core::ServiceRegistry& services)
    {
        if (auto* reader = services.resolve<ports::IStepReader>()) return reader->read(path);
        return { nullptr, "this build of Pistachio can't open STEP files, see \"STEP files\" in README.md" };
    }

    ports::StepReadResult readStl(const std::string& path, domain::v1::ModelCache& cache)
    {
        StlLoaderAdapter loader(cache);
        if (loader.load(path)) return { loader.getMesh(), {} };
        return { nullptr, "there is no model in this file" };
    }

}

bool adapters::isStepFile(const std::filesystem::path& path)
{
    const std::string extension = lowerCaseExtension(path);
    return extension == ".step" || extension == ".stp";
}

bool adapters::isPartFile(const std::filesystem::path& path)
{
    return isStepFile(path) || lowerCaseExtension(path) == ".stl";
}

adapters::scanning::ScanOptions adapters::partFileOptions()
{
    scanning::ScanOptions options;
    options.extraExtensions = { ".step", ".stp" };
    return options;
}

std::shared_ptr<domain::v1::Mesh> adapters::loadPartMesh(const std::string& path, domain::v1::ModelCache& cache,
    const core::ServiceRegistry& services, std::string* problem)
{
    if (auto cached = cache.getMesh(path)) return cached;

    const ports::StepReadResult result = isStepFile(path) ? readStep(path, services) : readStl(path, cache);
    if (result.mesh)
        cache.setMesh(path, result.mesh);
    else if (problem)
        *problem = result.problem;
    return result.mesh;
}
