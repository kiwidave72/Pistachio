#include "adapters/plugins/ComponentResolverPlugin/FeatureStore.h"

#include "adapters/scanning/FileHash.h"
#include "ports/IComponentFeatureReader.h"

#include <miniz.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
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

    std::string hashOf(const fs::path& path)
    {
        std::ifstream file(path, std::ios::binary);
        if (!file) return {};
        adapters::scanning::FileHash hash;
        std::vector<char> buffer(1 << 20);
        while (file)
        {
            file.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
            hash.add(buffer.data(), static_cast<size_t>(file.gcount()));
        }
        return hash.text();
    }

    std::string randomName()
    {
        std::random_device random;
        char name[17];
        std::snprintf(name, sizeof(name), "%08x%08x", random(), random());
        return name;
    }

    std::string extensionOf(const std::string& name)
    {
        std::string extension = fs::u8path(name).extension().string();
        for (char& c : extension) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return extension;
    }

    // Deletes the file when it is no longer needed.
    struct TemporaryFile
    {
        fs::path path;
        ~TemporaryFile()
        {
            std::error_code ignored;
            if (!path.empty()) fs::remove(path, ignored);
        }
    };

    // Saves the biggest STEP file in the archive. Its name in there is not used, so
    // that it can't be written anywhere else.
    std::string unpackStep(const fs::path& archive, TemporaryFile& unpacked)
    {
        mz_zip_archive zip{};
        // miniz takes UTF-8.
        if (!mz_zip_reader_init_file(&zip, archive.u8string().c_str(), 0)) return "this is not a ZIP file, or it is damaged";

        int biggest = -1;
        mz_uint64 size = 0;
        for (mz_uint i = 0; i < mz_zip_reader_get_num_files(&zip); ++i)
        {
            mz_zip_archive_file_stat entry;
            if (!mz_zip_reader_file_stat(&zip, i, &entry) || entry.m_is_directory) continue;
            const std::string extension = extensionOf(entry.m_filename);
            if ((extension != ".step" && extension != ".stp") || entry.m_uncomp_size <= size) continue;
            biggest = static_cast<int>(i);
            size = entry.m_uncomp_size;
        }

        std::string problem;
        if (biggest < 0) problem = "there is no STEP file in this ZIP file";
        else
        {
            unpacked.path = fs::temp_directory_path() / ("pistachio-" + randomName() + ".step");
            if (!mz_zip_reader_extract_to_file(&zip, static_cast<mz_uint>(biggest), unpacked.path.u8string().c_str(), 0))
                problem = "the STEP file in it can't be unpacked, it is damaged or the disk is full";
        }
        mz_zip_reader_end(&zip);
        return problem;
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

std::string FeatureStore::load(const std::string& path, ports::IComponentFeatureReader& reader, ComponentFile& file) const
{
    const fs::path source(path);
    const std::string hash = hashOf(source);
    if (hash.empty()) return "it can't be opened";

    const std::string version = std::to_string(k_format) + ", " + reader.featureVersion();
    const fs::path copy = m_folder.empty() ? fs::path() : m_folder / (hash + ".json");
    std::error_code ignored;
    if (!copy.empty() && fs::exists(copy, ignored))
    {
        try
        {
            std::ifstream saved(copy, std::ios::binary);
            const json j = json::parse(saved);
            if (j.at("version").get<std::string>() == version)
            {
                fromJson(j, file);
                file.path = source.u8string();
                return {};
            }
        }
        catch (const std::exception& error)
        {
            printf("[ComponentResolver] can't use %s: %s\n", copy.filename().u8string().c_str(), error.what());
        }
        file = {};
    }

    TemporaryFile unpacked;
    if (extensionOf(source.u8string()) == ".zip")
    {
        const std::string problem = unpackStep(source, unpacked);
        if (!problem.empty()) return problem;
    }
    const std::string problem = reader.readFeatures(unpacked.path.empty() ? path : unpacked.path.string(), file);
    file.path = source.u8string();
    if (!problem.empty() || copy.empty()) return problem;

    try
    {
        json j = toJson(file);
        j["version"] = version;
        fs::create_directories(m_folder);
        // Under another name until it is complete, so that nobody finds half a file.
        TemporaryFile unfinished{ m_folder / (randomName() + ".tmp") };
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
