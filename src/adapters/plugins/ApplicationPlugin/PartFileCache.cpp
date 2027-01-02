#include "adapters/plugins/ApplicationPlugin/PartFileCache.h"

#include "adapters/loaders/PartMeshLoader.h"
#include "adapters/scanning/FileHash.h"
#include "core/GuidUtils.h"
#include "domain/MeshParts.h"
#include "ports/IStepReader.h"

#include <nlohmann/json.hpp>

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <fstream>
#include <map>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <system_error>
#include <unordered_map>
#include <utility>
#include <vector>

namespace fs = std::filesystem;
using domain::v1::IndexRange;
using domain::v1::Mesh;

namespace {

    using Triangle = std::array<glm::dvec3, 3>;

    // From the part's own coordinates to those of the file, both in mm.
    glm::dmat4 placementOf(const Mesh& mesh, int part)
    {
        if (part == ports::IPartFileCache::k_wholeObject) return glm::dmat4(1.0);
        // Flattened by the file. Then it stays in the coordinates of the file.
        const double scale = glm::determinant(glm::dmat3(mesh.parts[part].placement));
        if (!std::isfinite(scale) || std::abs(scale) <= 1e-9) return glm::dmat4(1.0);
        return mesh.parts[part].placement;
    }

    // A part, or what is left of it without the parts in it, in its own coordinates.
    class Shape
    {
    public:
        Shape(const Mesh& mesh, int part, int nested, std::vector<IndexRange> ranges)
            : part(part), nested(nested), m_mesh(&mesh), m_ranges(std::move(ranges))
            , m_toOwn(glm::inverse(placementOf(mesh, part)))
            , m_isMirrored(glm::determinant(glm::dmat3(m_toOwn)) < 0.0)
        {
            for (const IndexRange& range : m_ranges) triangleCount += range.count / 3;

            forEachTriangle([&](const Triangle& triangle)
                {
                    const glm::dvec3 across = glm::cross(triangle[1] - triangle[0], triangle[2] - triangle[0]);
                    area += glm::length(across) / 2.0;
                    volume += glm::dot(triangle[0], across) / 6.0;
                });
        }

        // Calls visit with the three corners of each triangle.
        template<typename Visit>
        void forEachTriangle(Visit visit) const
        {
            for (const IndexRange& range : m_ranges)
            {
                for (uint32_t i = range.first; i + 3 <= range.first + range.count; i += 3)
                {
                    Triangle corners;
                    for (uint32_t corner = 0; corner < 3; ++corner)
                    {
                        const glm::dvec3 inFile = glm::dvec3(m_mesh->vertices[m_mesh->indices[i + corner]].position)
                            + glm::dvec3(m_mesh->originInFile);
                        corners[corner] = glm::dvec3(m_toOwn * glm::dvec4(inFile, 1.0));
                    }
                    // The readers keep the outside out, so they did this too.
                    if (m_isMirrored) std::swap(corners[1], corners[2]);
                    visit(corners);
                }
            }
        }

        int part;
        int nested;   // how many nested parts are in it too
        uint32_t triangleCount = 0;
        double area = 0.0;
        double volume = 0.0;

    private:
        const Mesh* m_mesh;
        std::vector<IndexRange> m_ranges;
        glm::dmat4 m_toOwn{ 1.0 };
        bool m_isMirrored = false;
    };

    // Everything that can be extracted, always in the same order.
    std::vector<Shape> shapesIn(const Mesh& mesh)
    {
        const int partCount = static_cast<int>(mesh.parts.size());
        std::vector<Shape> shapes;

        // An assembly normally has nothing of its own. If it does, such as loose
        // surfaces next to its bodies, that is a shape too, so nothing is lost.
        for (int i = ports::IPartFileCache::k_wholeObject; i < partCount; ++i)
            if (auto ranges = domain::v1::ownRanges(mesh, i); !ranges.empty()) shapes.emplace_back(mesh, i, 0, std::move(ranges));
        for (int i = 0; i < partCount; ++i)
            if (mesh.parts[i].nested > 0)
                shapes.emplace_back(mesh, i, mesh.parts[i].nested, std::vector<IndexRange>{ mesh.partRanges[i] });
        if (partCount > 0)
            shapes.emplace_back(mesh, ports::IPartFileCache::k_wholeObject, partCount,
                std::vector<IndexRange>{ { 0, static_cast<uint32_t>(mesh.indices.size()) } });
        return shapes;
    }

    bool isWanted(const Mesh& mesh, const Shape& shape, int part, ports::ExtractAs as)
    {
        const bool isWhole = part == ports::IPartFileCache::k_wholeObject;
        const int nested = isWhole ? static_cast<int>(mesh.parts.size()) : mesh.parts[part].nested;
        if (as == ports::ExtractAs::OneFile) return shape.part == part && shape.nested == nested;
        return shape.nested == 0 && shape.part >= part && shape.part <= part + nested;
    }

    // Finds out if there is a point close to another one.
    class Points
    {
    public:
        explicit Points(const Shape& shape)
        {
            shape.forEachTriangle([&](const Triangle& triangle)
                {
                    for (const glm::dvec3& point : triangle)
                        if (!hasNear(point)) m_cells[cellOf(point)].push_back(point);
                });
        }

        bool hasAllOf(const Points& others) const
        {
            for (const auto& [cell, points] : others.m_cells)
                for (const glm::dvec3& point : points)
                    if (!hasNear(point)) return false;
            return true;
        }

    private:
        static constexpr double k_tolerance = 0.001;   // mm
        static constexpr double k_cellSize = 0.1;

        static uint64_t cellOf(const glm::dvec3& point)
        {
            uint64_t cell = 0;
            for (int axis = 0; axis < 3; ++axis)
                cell = cell * 2097169 + static_cast<uint64_t>(static_cast<int64_t>(std::floor(point[axis] / k_cellSize)));
            return cell;   // two cells with the same number only cost time
        }

        bool hasNear(const glm::dvec3& point) const
        {
            uint64_t last = 0;
            for (int side = 0; side < 8; ++side)
            {
                const glm::dvec3 offset((side & 1) ? k_tolerance : -k_tolerance, (side & 2) ? k_tolerance : -k_tolerance,
                    (side & 4) ? k_tolerance : -k_tolerance);
                const uint64_t cell = cellOf(point + offset);
                if (side > 0 && cell == last) continue;
                last = cell;
                const auto found = m_cells.find(cell);
                if (found == m_cells.end()) continue;
                for (const glm::dvec3& other : found->second)
                    if (glm::distance(point, other) <= k_tolerance) return true;
            }
            return false;
        }

        std::unordered_map<uint64_t, std::vector<glm::dvec3>> m_cells;
    };

    // The mesh has every part in its place, with rounded numbers. Taken back to its own
    // coordinates, the same part is therefore never exactly the same. And a STEP file can
    // have the same part twice, with the triangles of a flat face in another way.
    bool isSameShape(const Shape& a, const Shape& b)
    {
        const auto isClose = [](double one, double other, double size) { return std::abs(one - other) <= 1e-4 * size; };
        if (a.triangleCount != b.triangleCount || !isClose(a.area, b.area, a.area)
            || !isClose(a.volume, b.volume, std::pow(a.area, 1.5))) return false;

        const Points pointsOfA(a), pointsOfB(b);
        return pointsOfA.hasAllOf(pointsOfB) && pointsOfB.hasAllOf(pointsOfA);
    }

    // The first shape that is the same, which can be the shape itself. Its triangles are
    // used for all of them, whichever of them is extracted, so that they get one file.
    size_t firstSame(const std::vector<Shape>& shapes, size_t shape)
    {
        for (size_t i = 0; i < shape; ++i)
            if (isSameShape(shapes[i], shapes[shape])) return i;
        return shape;
    }

    void put(std::vector<char>& bytes, const void* data, size_t size)
    {
        const char* start = static_cast<const char*>(data);
        bytes.insert(bytes.end(), start, start + size);
    }

    // The same triangles always have to give the same bytes, because those decide the
    // name of the file. So no part names in the header, and the normals are worked
    // out here: those of a saved copy can differ in the last digit from fresh ones.
    std::vector<char> binaryStl(const Shape& shape)
    {
        char header[80] = "Extracted by Pistachio, in mm";   // must not start with "solid"
        std::vector<char> bytes;
        bytes.reserve(sizeof(header) + sizeof(shape.triangleCount) + size_t{ shape.triangleCount } * 50);
        put(bytes, header, sizeof(header));
        put(bytes, &shape.triangleCount, sizeof(shape.triangleCount));

        shape.forEachTriangle([&](const Triangle& triangle)
            {
                // + 0.0f makes 0 of -0.
                const glm::vec3 corners[3] = { glm::vec3(triangle[0]) + 0.0f, glm::vec3(triangle[1]) + 0.0f, glm::vec3(triangle[2]) + 0.0f };
                const glm::vec3 across = glm::cross(corners[1] - corners[0], corners[2] - corners[0]);
                const float length = glm::length(across);
                const glm::vec3 normal = length > 0.0f ? across / length : glm::vec3(0.0f);
                const uint16_t unused = 0;
                put(bytes, &normal, sizeof(normal));
                put(bytes, corners, sizeof(corners));
                put(bytes, &unused, sizeof(unused));
            });
        return bytes;
    }

    // A file under another name until it is complete, so that a crash never leaves half
    // a file. Deleted again if it is not kept.
    class UnfinishedFile
    {
    public:
        explicit UnfinishedFile(const fs::path& folder) : m_path(folder / (utils::generateGuid() + ".tmp")) {}
        UnfinishedFile(const UnfinishedFile&) = delete;
        UnfinishedFile& operator=(const UnfinishedFile&) = delete;
        ~UnfinishedFile()
        {
            std::error_code ignored;
            fs::remove(m_path, ignored);
        }

        const fs::path& path() const { return m_path; }

        void write(const char* bytes, size_t size) const
        {
            std::ofstream file(m_path, std::ios::binary);
            file.write(bytes, static_cast<std::streamsize>(size));
            file.close();
            if (!file) throw std::runtime_error("can't write to the folder, the disk may be full");
        }

        void keepAs(const fs::path& path) const { fs::rename(m_path, path); }

    private:
        fs::path m_path;
    };

    // Empty if it can't be read.
    std::string hashOf(const fs::path& path)
    {
        std::ifstream file(path, std::ios::binary);
        if (!file) return {};
        adapters::scanning::FileHash hash;
        std::vector<char> buffer(1 << 16);
        while (file.read(buffer.data(), static_cast<std::streamsize>(buffer.size())) || file.gcount() > 0)
            hash.add(buffer.data(), static_cast<size_t>(file.gcount()));
        return hash.text();
    }

    // Is it there, and not damaged?
    bool isComplete(const fs::path& file)
    {
        return hashOf(file) == file.stem().u8string();
    }

    // Gives it the name that goes with its contents, unless that file is there already.
    std::string keep(const UnfinishedFile& unfinished, const char* extension, ports::ExtractResult& result)
    {
        const std::string name = hashOf(unfinished.path()) + extension;
        const fs::path path = unfinished.path().parent_path() / name;
        if (!isComplete(path))
        {
            unfinished.keepAs(path);
            ++result.newFiles;
        }
        return name;
    }

    nlohmann::json toJson(const glm::dvec4& vector)
    {
        return { vector.x, vector.y, vector.z };
    }

    // Without the name of its file. `nested` is how many of the parts in it are included.
    nlohmann::json describe(const Mesh& mesh, int part, int nested, const std::string& objectName)
    {
        const bool isWhole = part == ports::IPartFileCache::k_wholeObject;
        std::vector<std::string> around;   // from the outside in
        for (int i = isWhole ? -1 : mesh.parts[part].parent; i >= 0; i = mesh.parts[i].parent)
            around.insert(around.begin(), mesh.parts[i].name);

        const glm::dmat4 placement = placementOf(mesh, part);
        return { { "name", isWhole ? objectName : mesh.parts[part].name }, { "in", around },
            { "nestedParts", nested }, { "position", toJson(placement[3]) },
            { "axes", { toJson(placement[0]), toJson(placement[1]), toJson(placement[2]) } } };
    }

    // The list of the parts that were extracted from an object. Empty if there is none,
    // or if it is damaged.
    nlohmann::json readList(const fs::path& path)
    {
        nlohmann::json list;
        if (std::ifstream file(path); file) list = nlohmann::json::parse(file, nullptr, false);
        if (list.is_object() && list.contains("parts") && list["parts"].is_array()) return list["parts"];
        return nlohmann::json::array();
    }

    // Adds these parts to the ones extracted from the same object before.
    void updateList(const fs::path& path, const domain::v1::Model& model, const std::string& objectName,
        const std::vector<nlohmann::json>& extracted)
    {
        nlohmann::json parts = readList(path);
        std::set<nlohmann::json> known(parts.begin(), parts.end());
        for (const auto& part : extracted)
            if (known.insert(part).second) parts.push_back(part);

        const glm::vec3& origin = model.mesh->originInFile;
        const nlohmann::json list = { { "header", { { "type", "extractedParts" }, { "version", 1 } } },
            { "object", { { "name", objectName }, { "file", fs::path(model.fileLocation).u8string() }, { "hash", model.Id },
                { "originInFile", { origin.x, origin.y, origin.z } } } },
            { "parts", std::move(parts) } };
        const std::string text = list.dump(2, ' ', false, nlohmann::json::error_handler_t::replace);
        const UnfinishedFile file(path.parent_path());
        file.write(text.data(), text.size());
        file.keepAs(path);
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
        const std::vector<Shape> shapes = shapesIn(*mesh);
        std::vector<size_t> wanted;
        for (size_t i = 0; i < shapes.size(); ++i)
            if (isWanted(*mesh, shapes[i], nestedPart, as)) wanted.push_back(i);

        std::vector<nlohmann::json> extracted;
        std::map<size_t, std::string> files;   // by the shape that is in it
        std::map<size_t, size_t> originals;
        for (const size_t i : wanted)
        {
            extracted.push_back(describe(*mesh, shapes[i].part, shapes[i].nested, objectName));
            originals[i] = firstSame(shapes, i);
            files[originals[i]];
        }

        const fs::path source(model->fileLocation);
        if (adapters::isStepFile(source))
        {
            // Reading the STEP file can take minutes, so not for what is there already.
            const nlohmann::json known = readList(m_folder / (modelHash + ".json"));
            std::map<nlohmann::json, std::string> knownFiles;
            for (nlohmann::json part : known)
            {
                const std::string name = part.is_object() ? part.value("file", std::string()) : std::string();
                if (fs::path(name).extension() != ".step") continue;
                part.erase("file");
                knownFiles[part] = name;
            }
            for (size_t k = 0; k < wanted.size(); ++k)
            {
                std::string& file = files[originals[wanted[k]]];
                const auto found = knownFiles.find(extracted[k]);
                if (file.empty() && found != knownFiles.end() && isComplete(m_folder / found->second)) file = found->second;
            }

            std::vector<size_t> missing;
            std::vector<ports::StepPart> parts;
            std::vector<std::unique_ptr<UnfinishedFile>> unfinished;
            for (const auto& [shape, file] : files)
            {
                if (!file.empty()) continue;
                missing.push_back(shape);
                unfinished.push_back(std::make_unique<UnfinishedFile>(m_folder));
                parts.push_back({ shapes[shape].part, shapes[shape].nested > 0, unfinished.back()->path() });
            }
            if (!missing.empty())
            {
                auto* reader = m_services.resolve<ports::IStepReader>();
                if (!reader) throw std::runtime_error("this build of Pistachio can't read STEP files");
                if (hashOf(source) != modelHash)
                    throw std::runtime_error(source.filename().u8string() + " is gone or has changed since it was opened");

                const std::string problem = reader->saveParts(model->fileLocation, *mesh, parts, [&](size_t i)
                    {
                        files[missing[i]] = keep(*unfinished[i], ".step", result);
                        if (progress) progress(static_cast<float>(i + 1) / static_cast<float>(missing.size()));
                    });
                if (!problem.empty()) throw std::runtime_error(problem);
            }
        }
        else
        {
            size_t done = 0;
            for (auto& [shape, file] : files)
            {
                const std::vector<char> stl = binaryStl(shapes[shape]);
                const UnfinishedFile unfinished(m_folder);
                unfinished.write(stl.data(), stl.size());
                file = keep(unfinished, ".stl", result);
                if (progress) progress(static_cast<float>(++done) / static_cast<float>(files.size()));
            }
        }

        std::set<std::string> fileNames;
        for (size_t k = 0; k < wanted.size(); ++k)
        {
            extracted[k]["file"] = files[originals[wanted[k]]];
            fileNames.insert(files[originals[wanted[k]]]);
        }
        result.parts = static_cast<int>(wanted.size());
        result.files = static_cast<int>(fileNames.size());
        updateList(m_folder / (modelHash + ".json"), *model, objectName, extracted);
        {
            const std::lock_guard<std::mutex> extractedLock(m_extractedMutex);
            m_extracted.erase(modelHash);
        }
        printf("[PartFileCache] %s: %d part(s) in %d file(s), %d new\n", objectName.c_str(), result.parts, result.files,
            result.newFiles);
    }
    catch (const std::exception& error)
    {
        result.problem = error.what();
        printf("[PartFileCache] stopped: %s\n", error.what());
    }
    return result;
}

std::shared_ptr<const std::set<int>> PartFileCache::extractedParts(const std::string& modelHash)
{
    static const auto k_none = std::make_shared<const std::set<int>>();
    const std::lock_guard<std::mutex> lock(m_extractedMutex);
    if (const auto known = m_extracted.find(modelHash); known != m_extracted.end()) return known->second;

    const auto model = m_models.getModel(modelHash);
    if (!model || !model->mesh) return k_none;   // can be loaded later

    // The list has no numbers, so look for each part in it.
    std::set<nlohmann::json> listed;
    std::map<std::string, bool> files;   // is it there?
    for (nlohmann::json part : model->mesh->parts.empty() || m_folder.empty() ? nlohmann::json::array()
        : readList(m_folder / (modelHash + ".json")))
    {
        if (!part.is_object() || !part.contains("file") || !part["file"].is_string()) continue;
        const std::string name = part["file"].get<std::string>();
        const auto [file, isNew] = files.try_emplace(name, false);
        std::error_code error;
        if (isNew) file->second = fs::exists(m_folder / name, error);
        part.erase("file");
        if (file->second) listed.insert(std::move(part));
    }

    auto extracted = std::make_shared<std::set<int>>();
    const Mesh& mesh = *model->mesh;
    const std::string objectName = fs::path(model->fileName).u8string();
    for (int i = 0; !listed.empty() && i < static_cast<int>(mesh.parts.size()); ++i)
        if (listed.count(describe(mesh, i, 0, objectName))
            || (mesh.parts[i].nested > 0 && listed.count(describe(mesh, i, mesh.parts[i].nested, objectName))))
            extracted->insert(i);
    return m_extracted[modelHash] = std::move(extracted);
}
