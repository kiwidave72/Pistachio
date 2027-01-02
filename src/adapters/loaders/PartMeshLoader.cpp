#include "adapters/loaders/PartMeshLoader.h"

#include "adapters/loaders/StepArchive.h"
#include "adapters/loaders/StepFileCache.h"
#include "adapters/loaders/StlLoaderAdapter.h"
#include "adapters/loaders/ThreeMfReader.h"
#include "adapters/scanning/FileHash.h"
#include "ports/IStepReader.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <system_error>

namespace {

    std::string lowerCaseExtension(const std::filesystem::path& path)
    {
        std::string extension = path.extension().u8string();
        std::transform(extension.begin(), extension.end(), extension.begin(),
            [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return extension;
    }

    constexpr const char* k_optimizationsNamespace = "pistachio.Optimizations";
    constexpr const char* k_savedCopiesKey = "stepFiles.savedCopies";

    bool usesSavedCopies(const core::ServiceRegistry& services)
    {
        const auto* config = services.resolve<ports::IConfigPort>();
        if (!config) return false;
        const nlohmann::json value = config->get(k_optimizationsNamespace, k_savedCopiesKey);
        return value.is_boolean() && value.get<bool>();
    }

    // Minutes can pass between the hash and the end of reading. A copy of a file
    // that was changed meanwhile would be wrong every time after that.
    bool isUnchanged(const std::string& path, const std::string& fileHash)
    {
        return adapters::scanning::hashOfFile(path) == fileHash;
    }

    std::shared_ptr<domain::v1::Mesh> readSavedCopy(const std::string& path, const adapters::StepFileCache::Key& key)
    {
        const auto start = std::chrono::steady_clock::now();
        const auto mesh = adapters::StepFileCache().load(key);
        if (!mesh) return nullptr;

        mesh->fileName = std::filesystem::path(path).filename().string();
        mesh->fileLocation = path;
        const std::chrono::duration<double> seconds = std::chrono::steady_clock::now() - start;
        printf("[StepCache] read the saved copy of %s in %.2f s: %zu triangles, %zu nested parts\n",
            mesh->fileName.c_str(), seconds.count(), mesh->indices.size() / 3, mesh->parts.size());
        return mesh;
    }

    // Reads a STEP file, or the one in a ZIP file.
    ports::StepReadResult readWith(ports::IStepReader& reader, const std::string& path)
    {
        if (!adapters::isZipFile(path)) return reader.read(path);

        adapters::TemporaryFile unpacked;
        const std::string problem = adapters::unpackStep(path, unpacked);
        if (!problem.empty()) return { nullptr, problem };
        ports::StepReadResult result = reader.read(unpacked.path.string());
        if (result.mesh)
        {
            result.mesh->fileName = std::filesystem::path(path).filename().string();
            result.mesh->fileLocation = path;
        }
        return result;
    }

    ports::StepReadResult readStep(const std::string& path, const std::string& fileHash,
        const core::ServiceRegistry& services)
    {
        auto* reader = services.resolve<ports::IStepReader>();
        if (!reader)
            return { nullptr, "this build of Pistachio can't open STEP files, see \"STEP files\" in README.md" };
        if (fileHash.empty() || !usesSavedCopies(services)) return readWith(*reader, path);

        std::error_code error;
        adapters::StepFileCache::Key key{ fileHash, std::filesystem::file_size(path, error), reader->version() };
        if (error) return readWith(*reader, path);   // says what is wrong
        if (auto mesh = readSavedCopy(path, key)) return { mesh, {} };

        ports::StepReadResult result = readWith(*reader, path);
        if (result.mesh && isUnchanged(path, fileHash) && adapters::StepFileCache().save(key, *result.mesh))
            printf("[StepCache] saved a copy of %s\n", result.mesh->fileName.c_str());
        return result;
    }

    // The origin of a STEP or 3MF file can be far away from what is in it. Nested parts
    // keep their places, because everything moves together.
    void moveOriginToMiddle(domain::v1::Mesh& mesh)
    {
        const glm::vec3 middle = mesh.bounds.center();
        for (auto& vertex : mesh.vertices) vertex.position -= middle;
        domain::v1::measureMesh(mesh);
        mesh.originInFile = middle;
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

bool adapters::is3mfFile(const std::filesystem::path& path)
{
    return lowerCaseExtension(path) == ".3mf";
}

bool adapters::isPartFile(const std::filesystem::path& path)
{
    return isStepFile(path) || is3mfFile(path) || lowerCaseExtension(path) == ".stl";
}

bool adapters::hasCenteredOrigin(const std::filesystem::path& path)
{
    return isStepFile(path) || is3mfFile(path);
}

adapters::scanning::ScanOptions adapters::partFileOptions()
{
    scanning::ScanOptions options;
    options.extraExtensions = { ".step", ".stp", ".3mf" };
    return options;
}

bool adapters::hasOutdatedCopy(const std::string& path, const std::string& fileHash, const core::ServiceRegistry& services)
{
    const auto* reader = isStepFile(path) && usesSavedCopies(services) ? services.resolve<ports::IStepReader>() : nullptr;
    return reader && StepFileCache().isOutdated({ fileHash, 0, reader->version() });
}

void adapters::registerPartFileSettings(ports::IConfigPort& config)
{
    config.registerSetting(ports::SettingInfo(k_optimizationsNamespace, k_savedCopiesKey, "Keep opened STEP files ready",
        "Much faster from the second time on: saves the triangles, colors and nested parts of every STEP file that is opened. "
        "Takes up to 5 GB of disk space, in %LOCALAPPDATA%\\Pistachio\\StepCache. That folder can be deleted at any time.",
        "STEP files", ports::SettingType::Bool, true, "", false));
}

std::shared_ptr<domain::v1::Mesh> adapters::loadPartMesh(const std::string& path, const std::string& fileHash,
    domain::v1::ModelCache& cache, const core::ServiceRegistry& services, std::string* problem)
{
    if (auto cached = cache.getMesh(path)) return cached;

    const ports::StepReadResult result = isStepFile(path) || isZipFile(path) ? readStep(path, fileHash, services)
        : is3mfFile(path) ? read3mf(path)
        : readStl(path, cache);
    // After the saved copy is made or read, which has the places from the file.
    if (result.mesh && (hasCenteredOrigin(path) || isZipFile(path))) moveOriginToMiddle(*result.mesh);

    if (result.mesh)
        cache.setMesh(path, result.mesh);
    else if (problem)
        *problem = result.problem;
    return result.mesh;
}
