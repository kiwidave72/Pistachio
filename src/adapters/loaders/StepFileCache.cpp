#include "adapters/loaders/StepFileCache.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <fstream>
#include <random>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace fs = std::filesystem;
using domain::v1::Mesh;
using domain::v1::VertexColor;

namespace {

    constexpr const char* k_extension = ".stepcache";
    constexpr const char* k_unfinishedExtension = ".tmp";

    // Change the last digits when the layout of the file changes. Copies with the old
    // ones are then made again from the STEP file.
    constexpr char k_format[8] = { 'P', 'S', 'T', 'E', 'P', 'C', '0', '2' };

    // So many vertices after each other have this color.
    struct ColorRun
    {
        uint32_t count = 0;
        VertexColor color{};
    };

    // As stored in the file, followed by the name and the placement.
    struct PartRecord
    {
        int32_t parent = -1;
        int32_t nested = 0;
        uint32_t first = 0;
        uint32_t count = 0;
        uint32_t nameLength = 0;
    };

    uint64_t checksum(const char* data, size_t size)
    {
        uint64_t sum = 14695981039346656037ULL ^ size;
        const auto add = [&sum](uint64_t word)
            {
                sum = (sum ^ word) * 1099511628211ULL;
                sum ^= sum >> 32;
            };
        size_t i = 0;
        for (; i + 8 <= size; i += 8)
        {
            uint64_t word;
            std::memcpy(&word, data + i, 8);
            add(word);
        }
        for (; i < size; ++i) add(static_cast<unsigned char>(data[i]));
        return sum;
    }

    // The normal case after an update, so not a problem like the other reasons not to use
    // a copy. It gets replaced, because the new one has the same name.
    std::shared_ptr<Mesh> outdated(const fs::path& path)
    {
        printf("[StepCache] the saved copy %s is from an earlier version, making a new one from the STEP file\n",
            path.filename().u8string().c_str());
        return nullptr;
    }

    class Writer
    {
    public:
        template<typename T>
        void put(const T& value) { put(&value, 1); }

        template<typename T>
        void put(const T* values, size_t count)
        {
            const char* start = reinterpret_cast<const char*>(values);
            bytes.insert(bytes.end(), start, start + count * sizeof(T));
        }

        std::vector<char> bytes;
    };

    // Throws if the file is shorter than it says.
    class Reader
    {
    public:
        Reader(const char* data, size_t size) : m_next(data), m_left(size) {}

        template<typename T>
        T get()
        {
            T value;
            std::memcpy(&value, take(1, sizeof(T)), sizeof(T));
            return value;
        }

        std::string text(size_t length)
        {
            const char* start = take(length, 1);
            return std::string(start, length);
        }

        const char* take(uint64_t count, size_t size)
        {
            if (count > m_left / size) throw std::runtime_error("it is too short");
            const char* start = m_next;
            m_next += count * size;
            m_left -= static_cast<size_t>(count) * size;
            return start;
        }

        bool isAtEnd() const { return m_left == 0; }

    private:
        const char* m_next;
        size_t m_left;
    };

    // Only what comes out of the STEP reader: three vertices of its own for every
    // triangle, in order, with the normal of the triangle.
    bool canBeSaved(const Mesh& mesh)
    {
        const size_t count = mesh.vertices.size();
        if (count == 0 || count % 3 != 0 || mesh.indices.size() != count) return false;
        if (!mesh.colors.empty() && mesh.colors.size() != count) return false;
        if (mesh.parts.size() != mesh.partRanges.size()) return false;
        for (size_t i = 0; i < count; ++i)
            if (mesh.indices[i] != i) return false;
        return true;
    }

    std::vector<ColorRun> colorRuns(const std::vector<VertexColor>& colors)
    {
        std::vector<ColorRun> runs;
        for (const VertexColor& color : colors)
        {
            if (runs.empty() || runs.back().color != color) runs.push_back({ 0, color });
            ++runs.back().count;
        }
        return runs;
    }

    std::vector<char> readAll(const fs::path& path)
    {
        std::ifstream file(path, std::ios::binary | std::ios::ate);
        if (!file) return {};
        std::vector<char> bytes(static_cast<size_t>(file.tellg()));
        file.seekg(0);
        if (!file.read(bytes.data(), static_cast<std::streamsize>(bytes.size()))) return {};
        return bytes;
    }

    // Different for every call, because two windows can save the same file.
    std::string randomName()
    {
        std::random_device random;
        char name[17];
        std::snprintf(name, sizeof(name), "%08x%08x", random(), random());
        return name;
    }

}

fs::path adapters::StepFileCache::defaultFolder()
{
#ifdef _WIN32
    const wchar_t* appData = _wgetenv(L"LOCALAPPDATA");
#else
    const char* appData = std::getenv("XDG_CACHE_HOME");
#endif
    return appData && *appData ? fs::path(appData) / "Pistachio" / "StepCache" : fs::path();
}

fs::path adapters::StepFileCache::pathOf(const Key& key) const
{
    return m_folder / (key.fileHash + k_extension);
}

std::shared_ptr<Mesh> adapters::StepFileCache::load(const Key& key) const
{
    if (m_folder.empty() || key.fileHash.empty()) return nullptr;

    const fs::path path = pathOf(key);
    try
    {
        const std::vector<char> bytes = readAll(path);
        if (bytes.empty()) return nullptr;

        uint64_t sum = 0;
        if (bytes.size() < sizeof(k_format) + sizeof(sum)) throw std::runtime_error("it is too short");
        const size_t size = bytes.size() - sizeof(sum);
        std::memcpy(&sum, bytes.data() + size, sizeof(sum));

        Reader reader(bytes.data(), size);
        if (std::memcmp(reader.take(sizeof(k_format), 1), k_format, sizeof(k_format)) != 0)
            return outdated(path);
        if (checksum(bytes.data(), size) != sum) throw std::runtime_error("it is damaged");
        if (reader.text(reader.get<uint32_t>()) != key.readerVersion)
            return outdated(path);
        if (reader.get<uint64_t>() != key.fileSize) throw std::runtime_error("it is of another file");

        const auto mesh = domain::v1::createMesh({});

        const uint32_t vertexCount = reader.get<uint32_t>();
        const char* positions = reader.take(vertexCount, sizeof(glm::vec3));
        if (vertexCount == 0 || vertexCount % 3 != 0) throw std::runtime_error("it has no triangles");
        mesh->vertices.resize(vertexCount);
        mesh->indices.resize(vertexCount);
        for (uint32_t i = 0; i < vertexCount; i += 3)
        {
            glm::vec3 corners[3];
            std::memcpy(corners, positions + i * sizeof(glm::vec3), sizeof(corners));
            const glm::vec3 across = glm::cross(corners[1] - corners[0], corners[2] - corners[0]);
            const glm::vec3 normal = across / glm::length(across);
            for (uint32_t corner = 0; corner < 3; ++corner)
            {
                mesh->vertices[i + corner].position = corners[corner];
                mesh->vertices[i + corner].normal = normal;
                mesh->indices[i + corner] = i + corner;
            }
        }

        const uint32_t runCount = reader.get<uint32_t>();
        if (runCount > 0) mesh->colors.reserve(vertexCount);
        for (uint32_t i = 0; i < runCount; ++i)
        {
            const ColorRun run = reader.get<ColorRun>();
            if (run.count > vertexCount - mesh->colors.size()) throw std::runtime_error("it has too many colors");
            mesh->colors.insert(mesh->colors.end(), run.count, run.color);
        }
        if (runCount > 0 && mesh->colors.size() != vertexCount) throw std::runtime_error("it has too few colors");

        const uint32_t partCount = reader.get<uint32_t>();
        for (uint32_t i = 0; i < partCount; ++i)
        {
            const PartRecord part = reader.get<PartRecord>();
            std::string name = reader.text(part.nameLength);
            mesh->parts.push_back({ std::move(name), part.parent, part.nested, reader.get<glm::dmat4>() });
            mesh->partRanges.push_back({ part.first, part.count });
        }
        if (!reader.isAtEnd()) throw std::runtime_error("it is too long");
        domain::v1::measureMesh(*mesh);

        // makeRoom() goes by this time.
        std::error_code ignored;
        fs::last_write_time(path, fs::file_time_type::clock::now(), ignored);
        return mesh;
    }
    catch (const std::exception& error)
    {
        printf("[StepCache] can't use %s: %s\n", path.filename().u8string().c_str(), error.what());
        return nullptr;
    }
}

bool adapters::StepFileCache::isOutdated(const Key& key) const
{
    if (m_folder.empty() || key.fileHash.empty()) return false;

    std::ifstream file(pathOf(key), std::ios::binary);
    char format[sizeof(k_format)];
    if (!file.read(format, sizeof(format))) return false;
    // The last two are the version. With anything else before them it is damaged.
    if (std::memcmp(format, k_format, sizeof(k_format) - 2) != 0) return false;
    if (std::memcmp(format, k_format, sizeof(k_format)) != 0) return true;

    uint32_t length = 0;
    if (!file.read(reinterpret_cast<char*>(&length), sizeof(length))) return false;
    if (length != key.readerVersion.size()) return true;
    std::string version(length, '\0');
    return file.read(version.data(), length) && version != key.readerVersion;
}

bool adapters::StepFileCache::save(const Key& key, const Mesh& mesh, std::uintmax_t mostBytes) const
{
    if (m_folder.empty() || key.fileHash.empty() || !canBeSaved(mesh)) return false;

    fs::path unfinished;
    try
    {
        const std::vector<ColorRun> runs = colorRuns(mesh.colors);

        Writer writer;
        writer.bytes.reserve(mesh.vertices.size() * sizeof(glm::vec3) + runs.size() * sizeof(ColorRun)
            + mesh.parts.size() * 64 + 1024);
        writer.put(k_format);
        writer.put(static_cast<uint32_t>(key.readerVersion.size()));
        writer.put(key.readerVersion.data(), key.readerVersion.size());
        writer.put(static_cast<uint64_t>(key.fileSize));

        writer.put(static_cast<uint32_t>(mesh.vertices.size()));
        for (const auto& vertex : mesh.vertices) writer.put(vertex.position);

        writer.put(static_cast<uint32_t>(runs.size()));
        writer.put(runs.data(), runs.size());

        writer.put(static_cast<uint32_t>(mesh.parts.size()));
        for (size_t i = 0; i < mesh.parts.size(); ++i)
        {
            const auto& part = mesh.parts[i];
            const auto& range = mesh.partRanges[i];
            writer.put(PartRecord{ part.parent, part.nested, range.first, range.count,
                static_cast<uint32_t>(part.name.size()) });
            writer.put(part.name.data(), part.name.size());
            writer.put(part.placement);
        }
        writer.put(checksum(writer.bytes.data(), writer.bytes.size()));

        // Under another name until it is complete, so that a crash or a second
        // window never leaves or finds half a file.
        fs::create_directories(m_folder);
        unfinished = m_folder / (randomName() + k_unfinishedExtension);
        {
            std::ofstream file(unfinished, std::ios::binary);
            file.write(writer.bytes.data(), static_cast<std::streamsize>(writer.bytes.size()));
            file.close();
            if (!file) throw std::runtime_error("the disk may be full");
        }
        fs::rename(unfinished, pathOf(key));
        makeRoom(pathOf(key), mostBytes);
        return true;
    }
    catch (const std::exception& error)
    {
        printf("[StepCache] could not save a copy: %s\n", error.what());
        std::error_code ignored;
        if (!unfinished.empty()) fs::remove(unfinished, ignored);
        return false;
    }
}

void adapters::StepFileCache::makeRoom(const fs::path& newest, std::uintmax_t mostBytes) const
{
    struct Copy
    {
        fs::path path;
        std::uintmax_t size = 0;
        fs::file_time_type lastUsed;
    };
    std::vector<Copy> copies;
    std::uintmax_t total = 0;
    std::error_code ignored;

    for (const auto& entry : fs::directory_iterator(m_folder, ignored))
    {
        std::error_code error;
        Copy copy{ entry.path(), entry.file_size(error), {} };
        if (!error) copy.lastUsed = entry.last_write_time(error);
        if (error) continue;   // another window may have just deleted it

        // Left over from a crash. A newer one can still be in use.
        if (copy.path.extension() == k_unfinishedExtension
            && fs::file_time_type::clock::now() - copy.lastUsed > std::chrono::hours(24))
            fs::remove(copy.path, ignored);

        if (copy.path.extension() != k_extension) continue;
        total += copy.size;
        if (copy.path != newest) copies.push_back(std::move(copy));
    }

    std::sort(copies.begin(), copies.end(), [](const Copy& a, const Copy& b) { return a.lastUsed < b.lastUsed; });
    for (const Copy& copy : copies)
    {
        if (total <= mostBytes) return;
        if (!fs::remove(copy.path, ignored)) continue;
        total -= copy.size;
        printf("[StepCache] deleted %s to make room\n", copy.path.filename().u8string().c_str());
    }
}
