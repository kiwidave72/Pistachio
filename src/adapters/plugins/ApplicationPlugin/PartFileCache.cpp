#include "adapters/plugins/ApplicationPlugin/PartFileCache.h"

#include "adapters/scanning/FileHash.h"
#include "core/GuidUtils.h"
#include "domain/MeshParts.h"

#include <nlohmann/json.hpp>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <fstream>
#include <set>
#include <stdexcept>
#include <string>
#include <system_error>
#include <vector>

namespace fs = std::filesystem;
using domain::v1::IndexRange;
using domain::v1::Mesh;

namespace {

    // What goes into one file.
    struct Piece
    {
        int part = ports::IPartFileCache::k_wholeObject;
        int nested = 0;   // how many nested parts are in the file too
        std::vector<IndexRange> ranges;
    };

    std::vector<Piece> piecesOf(const Mesh& mesh, int part, ports::ExtractAs as)
    {
        const bool isWhole = part == ports::IPartFileCache::k_wholeObject;
        const int nested = isWhole ? static_cast<int>(mesh.parts.size()) : mesh.parts[part].nested;
        if (as == ports::ExtractAs::OneFile)
            return { { part, nested, { isWhole ? IndexRange{ 0, static_cast<uint32_t>(mesh.indices.size()) } : mesh.partRanges[part] } } };

        // An assembly normally has nothing of its own. If it does, such as loose
        // surfaces next to its bodies, that gets a file too, so nothing is lost.
        std::vector<Piece> pieces;
        for (int i = part; i <= part + nested; ++i)
            if (auto ranges = domain::v1::ownRanges(mesh, i); !ranges.empty()) pieces.push_back({ i, 0, std::move(ranges) });
        return pieces;
    }

    void put(std::vector<char>& bytes, const void* data, size_t size)
    {
        const char* start = static_cast<const char*>(data);
        bytes.insert(bytes.end(), start, start + size);
    }

    // The same triangles always have to give the same bytes, because those decide the
    // name of the file. So no part names in the header, and the normals are worked
    // out here: those of a saved copy can differ in the last digit from fresh ones.
    std::vector<char> binaryStl(const Mesh& mesh, const std::vector<IndexRange>& ranges)
    {
        uint32_t triangleCount = 0;
        for (const IndexRange& range : ranges) triangleCount += range.count / 3;

        char header[80] = "Extracted by Pistachio, in mm";   // must not start with "solid"
        std::vector<char> bytes;
        bytes.reserve(sizeof(header) + sizeof(triangleCount) + size_t{ triangleCount } * 50);
        put(bytes, header, sizeof(header));
        put(bytes, &triangleCount, sizeof(triangleCount));

        for (const IndexRange& range : ranges)
        {
            for (uint32_t i = range.first; i + 3 <= range.first + range.count; i += 3)
            {
                glm::vec3 corners[3];
                for (uint32_t corner = 0; corner < 3; ++corner)
                    corners[corner] = mesh.vertices[mesh.indices[i + corner]].position;
                const glm::vec3 across = glm::cross(corners[1] - corners[0], corners[2] - corners[0]);
                const float length = glm::length(across);
                const glm::vec3 normal = length > 0.0f ? across / length : glm::vec3(0.0f);
                const uint16_t unused = 0;
                put(bytes, &normal, sizeof(normal));
                put(bytes, corners, sizeof(corners));
                put(bytes, &unused, sizeof(unused));
            }
        }
        return bytes;
    }

    // Under another name until it is complete, so that a crash never leaves half a file.
    void writeFile(const fs::path& path, const char* bytes, size_t size)
    {
        const fs::path unfinished = path.parent_path() / (utils::generateGuid() + ".tmp");
        try
        {
            std::ofstream file(unfinished, std::ios::binary);
            file.write(bytes, static_cast<std::streamsize>(size));
            file.close();
            if (!file) throw std::runtime_error("can't write to the folder, the disk may be full");
            fs::rename(unfinished, path);
        }
        catch (...)
        {
            std::error_code ignored;
            fs::remove(unfinished, ignored);
            throw;
        }
    }

    nlohmann::json describe(const Mesh& mesh, const Piece& piece, const std::string& objectName, const std::string& fileName)
    {
        const bool isWhole = piece.part == ports::IPartFileCache::k_wholeObject;
        std::vector<std::string> around;   // from the outside in
        for (int i = isWhole ? -1 : mesh.parts[piece.part].parent; i >= 0; i = mesh.parts[i].parent)
            around.insert(around.begin(), mesh.parts[i].name);
        return { { "name", isWhole ? objectName : mesh.parts[piece.part].name }, { "in", around },
            { "nestedParts", piece.nested }, { "file", fileName } };
    }

    // Adds these parts to the ones extracted from the same object before.
    void updateList(const fs::path& path, const domain::v1::Model& model, const std::string& objectName,
        const std::vector<nlohmann::json>& extracted)
    {
        nlohmann::json list;
        if (std::ifstream file(path); file) list = nlohmann::json::parse(file, nullptr, false);

        nlohmann::json parts = nlohmann::json::array();
        if (list.is_object() && list.contains("parts") && list["parts"].is_array()) parts = list["parts"];
        std::set<nlohmann::json> known(parts.begin(), parts.end());
        for (const auto& part : extracted)
            if (known.insert(part).second) parts.push_back(part);

        const glm::vec3& origin = model.mesh->originInFile;
        list = { { "header", { { "type", "extractedParts" }, { "version", 1 } } },
            { "object", { { "name", objectName }, { "file", fs::path(model.fileLocation).u8string() }, { "hash", model.Id },
                { "originInFile", { origin.x, origin.y, origin.z } } } },
            { "parts", std::move(parts) } };
        const std::string text = list.dump(2, ' ', false, nlohmann::json::error_handler_t::replace);
        writeFile(path, text.data(), text.size());
    }

}

fs::path PartFileCache::defaultFolder()
{
#ifdef _WIN32
    const wchar_t* appData = _wgetenv(L"LOCALAPPDATA");
#else
    const char* appData = std::getenv("XDG_CACHE_HOME");
#endif
    return appData && *appData ? fs::path(appData) / "Pistachio" / "ExtractedParts" : fs::path();
}

ports::ExtractResult PartFileCache::extract(const std::string& modelHash, int nestedPart, ports::ExtractAs as,
    const std::function<void(float)>& progress)
{
    ports::ExtractResult result;
    result.folder = m_folder.u8string();

    const auto model = m_models.getModel(modelHash);
    const Mesh* mesh = model ? model->mesh.get() : nullptr;
    if (!mesh || nestedPart < k_wholeObject || nestedPart >= static_cast<int>(mesh->parts.size()))
        result.problem = "the part is not loaded";
    else if (m_folder.empty())
        result.problem = "there is no folder for it, LOCALAPPDATA is not set";
    if (!result.problem.empty()) return result;

    const std::lock_guard<std::mutex> lock(m_mutex);
    try
    {
        fs::create_directories(m_folder);

        const std::string objectName = fs::path(model->fileName).u8string();
        const std::vector<Piece> pieces = piecesOf(*mesh, nestedPart, as);
        std::vector<nlohmann::json> extracted;
        for (const Piece& piece : pieces)
        {
            const std::vector<char> stl = binaryStl(*mesh, piece.ranges);
            adapters::scanning::FileHash hash;
            hash.add(stl.data(), stl.size());
            const std::string fileName = hash.text() + ".stl";

            std::error_code notThere;
            if (fs::file_size(m_folder / fileName, notThere) == stl.size() && !notThere) ++result.alreadyThere;
            else
            {
                writeFile(m_folder / fileName, stl.data(), stl.size());
                ++result.saved;
            }
            extracted.push_back(describe(*mesh, piece, objectName, fileName));
            if (progress) progress(static_cast<float>(extracted.size()) / static_cast<float>(pieces.size()));
        }
        updateList(m_folder / (modelHash + ".json"), *model, objectName, extracted);
        printf("[PartFileCache] %s: %d part(s) extracted, %d already there\n", objectName.c_str(), result.saved,
            result.alreadyThere);
    }
    catch (const std::exception& error)
    {
        result.problem = error.what();
        printf("[PartFileCache] stopped: %s\n", error.what());
    }
    return result;
}
