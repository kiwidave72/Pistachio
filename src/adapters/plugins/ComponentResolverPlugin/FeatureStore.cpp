#include "adapters/plugins/ComponentResolverPlugin/FeatureStore.h"

#include "adapters/loaders/StepArchive.h"
#include "adapters/loaders/PartMeshLoader.h"
#include "adapters/plugins/ComponentResolverPlugin/MeshFeatures.h"
#include "adapters/plugins/ComponentResolverPlugin/WholePrinter.h"
#include "adapters/scanning/FileHash.h"
#include "ports/IComponentFeatureReader.h"

#include <nlohmann/json.hpp>

#include <cstdio>
#include <cstdlib>
#include <exception>
#include <fstream>
#include <random>
#include <stdexcept>
#include <system_error>
#include <vector>

namespace fs = std::filesystem;
using domain::v1::ComponentFile;
using nlohmann::json;

namespace {

    // Add 1 when the layout of the copies changes.
    constexpr int k_format = 1;

    json toJson(const glm::dvec3& v) { return json::array({ v.x, v.y, v.z }); }
    glm::dvec3 toVector(const json& j) { return { j.at(0).get<double>(), j.at(1).get<double>(), j.at(2).get<double>() }; }

    json toJson(const ComponentFile& file)
    {
        json shapes = json::array(), parts = json::array();
        for (const auto& shape : file.shapes)
        {
            json rounds = json::array(), flats = json::array();
            for (const auto& round : shape.rounds)
                rounds.push_back({ round.radius, round.isHole, toJson(round.from), toJson(round.to) });
            for (const auto& flat : shape.flats) flats.push_back({ toJson(flat.center), toJson(flat.normal), flat.area });
            shapes.push_back({ { "rounds", std::move(rounds) }, { "flats", std::move(flats) }, { "faces", shape.faces },
                { "volume", shape.volume }, { "min", toJson(shape.min) }, { "max", toJson(shape.max) } });
        }
        for (const auto& part : file.parts)
        {
            json placement = json::array();
            for (int column = 0; column < 4; ++column) placement.push_back(toJson(glm::dvec3(part.placement[column])));
            parts.push_back({ part.name, part.parent, part.shape, std::move(placement) });
        }
        return { { "shapes", std::move(shapes) }, { "parts", std::move(parts) } };
    }

    // Throws if something is missing.
    void fromJson(const json& j, ComponentFile& file)
    {
        for (const auto& saved : j.at("shapes"))
        {
            domain::v1::PartShape shape;
            for (const auto& round : saved.at("rounds"))
                shape.rounds.push_back({ round.at(0).get<double>(), round.at(1).get<bool>(), toVector(round.at(2)), toVector(round.at(3)) });
            for (const auto& flat : saved.at("flats"))
                shape.flats.push_back({ toVector(flat.at(0)), toVector(flat.at(1)), flat.at(2).get<double>() });
            shape.faces = saved.at("faces").get<int>();
            shape.volume = saved.at("volume").get<double>();
            shape.min = toVector(saved.at("min"));
            shape.max = toVector(saved.at("max"));
            file.shapes.push_back(std::move(shape));
        }
        for (const auto& saved : j.at("parts"))
        {
            domain::v1::ComponentPart part;
            part.name = saved.at(0).get<std::string>();
            part.parent = saved.at(1).get<int>();
            part.shape = saved.at(2).get<int>();
            for (int column = 0; column < 4; ++column)
                part.placement[column] = glm::dvec4(toVector(saved.at(3).at(column)), column == 3 ? 1.0 : 0.0);
            // The resolver uses these as indices.
            if (part.parent < -1 || part.parent >= static_cast<int>(file.parts.size())
                || part.shape < -1 || part.shape >= static_cast<int>(file.shapes.size()))
                throw std::runtime_error("a part refers to one that is not there");
            file.parts.push_back(std::move(part));
        }
    }

    std::string randomName()
    {
        std::random_device random;
        char name[17];
        std::snprintf(name, sizeof(name), "%08x%08x", random(), random());
        return name;
    }

    bool isMeshFile(const fs::path& path)
    {
        return adapters::isPartFile(path) && !adapters::isStepFile(path);
    }

    // The copy can be from the same file with another name.
    void setForPrinting(const fs::path& path, ComponentFile& file)
    {
        file.isForPrinting = true;
        if (file.parts.size() == 1) file.parts.front().name = path.stem().u8string();
    }

    std::string versionOf(const fs::path& path, const ports::IComponentFeatureReader& reader)
    {
        return std::to_string(k_format) + ", " + (isMeshFile(path) ? resolver::k_meshFeaturesVersion : reader.featureVersion());
    }

    // Empty if there is no place for it.
    fs::path copyOf(const fs::path& folder, const std::string& hash)
    {
        return folder.empty() ? fs::path() : folder / (hash + ".json");
    }

}

fs::path FeatureStore::defaultFolder()
{
#ifdef _WIN32
    const wchar_t* appData = _wgetenv(L"LOCALAPPDATA");
#else
    const char* appData = std::getenv("XDG_CACHE_HOME");
#endif
    return appData && *appData ? fs::path(appData) / "Pistachio" / "ComponentCache" : fs::path();
}

FeatureStore::Known FeatureStore::find(const std::string& path, const ports::IComponentFeatureReader& reader, ComponentFile& file) const
{
    const fs::path source(path);
    const std::string hash = adapters::scanning::hashOfFile(source);
    if (hash.empty()) return Known::Nothing;   // read() says what is wrong

    std::error_code ignored;
    const fs::path copy = copyOf(m_folder, hash);
    if (!copy.empty() && fs::exists(copy, ignored))
    {
        try
        {
            std::ifstream saved(copy, std::ios::binary);
            const json j = json::parse(saved);
            if (j.at("version").get<std::string>() == versionOf(source, reader))
            {
                fromJson(j, file);
                file.path = source.u8string();
                if (isMeshFile(source)) setForPrinting(source, file);
                if (file.isForPrinting) return Known::Features;
                return resolver::isWholePrinter(file) ? Known::IsPrinter : Known::Features;
            }
        }
        catch (const std::exception& error)
        {
            printf("[ComponentResolver] can't use %s: %s\n", copy.filename().u8string().c_str(), error.what());
        }
        file = {};
    }

    if (isMeshFile(source)) return Known::Nothing;

    // An empty file, so that a big ZIP file is not unpacked every time.
    const fs::path mark = m_folder.empty() ? fs::path()
        : m_folder / (hash + ".printer" + std::to_string(resolver::k_wholePrinterVersion));
    if (!mark.empty() && fs::exists(mark, ignored)) return Known::IsPrinter;

    adapters::TemporaryFile unpacked;
    if (adapters::isZipFile(source) && !adapters::unpackStep(source, unpacked).empty()) return Known::Nothing;
    if (!resolver::isWholePrinter(unpacked.path.empty() ? source : unpacked.path)) return Known::Nothing;
    if (!mark.empty())
    {
        fs::create_directories(m_folder, ignored);
        std::ofstream(mark, std::ios::binary);
    }
    return Known::IsPrinter;
}

std::string FeatureStore::read(const std::string& path, ports::IComponentFeatureReader& reader, ComponentFile& file) const
{
    const fs::path source(path);
    const std::string hash = adapters::scanning::hashOfFile(source);
    if (hash.empty()) return "it can't be opened";

    file = {};
    adapters::TemporaryFile unpacked;
    if (adapters::isZipFile(source))
    {
        const std::string problem = adapters::unpackStep(source, unpacked);
        if (!problem.empty()) return problem;
    }
    const std::string problem = isMeshFile(source) ? resolver::readMeshFeatures(path, file)
        : reader.readFeatures(unpacked.path.empty() ? path : unpacked.path.string(), file);
    file.path = source.u8string();
    if (isMeshFile(source)) setForPrinting(source, file);
    const fs::path copy = copyOf(m_folder, hash);
    if (!problem.empty() || copy.empty()) return problem;

    try
    {
        json j = toJson(file);
        j["version"] = versionOf(source, reader);
        fs::create_directories(m_folder);
        // Under another name until it is complete, so that nobody finds half a file.
        adapters::TemporaryFile unfinished{ m_folder / (randomName() + ".tmp") };
        std::ofstream saved(unfinished.path, std::ios::binary);
        // Names that are not UTF-8 would make dump() throw.
        saved << j.dump(-1, ' ', false, json::error_handler_t::replace);
        saved.close();
        if (saved) fs::rename(unfinished.path, copy);
    }
    catch (const std::exception& error)
    {
        printf("[ComponentResolver] could not save what was found in %s: %s\n", file.path.c_str(), error.what());
    }
    return {};
}
