#include "StlLoaderAdapter.h"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <unordered_map>

namespace {
    // Corners at exactly the same place, on faces that point the same way, are
    // one vertex. Normals only have to match to about 0.1 degrees, because
    // rounding makes them differ a little between triangles of one flat face.
    struct CornerKey
    {
        float position[3];
        int32_t normal[3];

        CornerKey(const glm::vec3& p, const glm::vec3& n)
        {
            for (int i = 0; i < 3; ++i)
            {
                position[i] = p[i] + 0.0f;   // turns -0 into 0, which hash differently
                normal[i] = (int32_t)std::lround(n[i] * 1000.0f);
            }
        }
        bool operator==(const CornerKey& other) const { return std::memcmp(this, &other, sizeof(*this)) == 0; }
    };
    static_assert(sizeof(CornerKey) == 24, "compared and hashed as bytes");

    struct CornerHash
    {
        size_t operator()(const CornerKey& key) const noexcept
        {
            uint32_t words[6];
            std::memcpy(words, &key, sizeof(words));
            uint64_t h = 14695981039346656037ull;
            for (uint32_t w : words) { h ^= w; h *= 1099511628211ull; h ^= h >> 32; }
            return (size_t)h;
        }
    };
}

StlLoaderAdapter::StlLoaderAdapter(ModelCache& cache)
    : m_cache(cache)
{
}


bool StlLoaderAdapter::loadBinaryStl(const std::string& path, std::vector<RawTriangle>& out)
{
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;

    char header[80];
    f.read(header, 80);
    if (!f) return false;

    uint32_t triCount = 0;
    f.read(reinterpret_cast<char*>(&triCount), 4);
    if (!f || triCount == 0) return false;

    // Also catches files that are not STL at all, such as a saved web page.
    f.seekg(0, std::ios::end);
    const uint64_t triBytes = static_cast<uint64_t>(f.tellg()) - 84;
    if (triBytes / 50 < triCount) return false;
    f.seekg(84);

    out.reserve(triCount);
    for (uint32_t i = 0; i < triCount; ++i)
    {
        RawTriangle t;
        float buf[12];
        f.read(reinterpret_cast<char*>(buf), 48);
        uint16_t attr;
        f.read(reinterpret_cast<char*>(&attr), 2);
        if (!f) break;

        t.normal = { buf[0], buf[1], buf[2] };
        t.v[0] = { buf[3], buf[4], buf[5] };
        t.v[1] = { buf[6], buf[7], buf[8] };
        t.v[2] = { buf[9], buf[10], buf[11] };
        out.push_back(t);
    }
    return !out.empty();
}

bool StlLoaderAdapter::isAsciiStl(const std::string& path)
{
    std::ifstream f(path);
    std::string word;
    f >> word;
    return (word == "solid");
}

bool StlLoaderAdapter::loadAsciiStl(const std::string& path, std::vector<RawTriangle>& out)
{
    std::ifstream f(path);
    if (!f) return false;

    std::string tok;
    RawTriangle tri{};
    int vertIdx = 0;
    bool inFacet = false;

    while (f >> tok)
    {
        if (tok == "facet")
        {
            std::string norm; float nx, ny, nz;
            f >> norm >> nx >> ny >> nz;
            tri.normal = { nx,ny,nz };
            vertIdx = 0;
            inFacet = true;
        }
        else if (tok == "vertex" && inFacet && vertIdx < 3)
        {
            float x, y, z;
            f >> x >> y >> z;
            tri.v[vertIdx++] = { x,y,z };
        }
        else if (tok == "endfacet" && inFacet)
        {
            if (vertIdx == 3) out.push_back(tri);
            inFacet = false;
        }
    }
    return !out.empty();
}



std::vector<RawTriangle> StlLoaderAdapter::Triangle() {
    return tris;
}

std::shared_ptr<Mesh> StlLoaderAdapter::getMesh() { return m_mesh; }

bool StlLoaderAdapter::load(const std::string& filePath)
{
    if (auto cached = m_cache.getMesh(filePath))
    {
        m_mesh = cached;
        return true;
    }


    std::vector<RawTriangle> rawTris;
    // Some programs start their binary files with "solid" too.
    bool ok = (isAsciiStl(filePath) && loadAsciiStl(filePath, rawTris))
        || loadBinaryStl(filePath, rawTris);

    if (!ok || rawTris.empty()) return false;

    m_mesh = std::make_shared<Mesh>();

    m_mesh->fileName = filePath.substr(filePath.find_last_of("/\\") + 1);
    m_mesh->fileLocation = filePath;

    glm::vec3 minP{ 1e30f }, maxP{ -1e30f };

    std::unordered_map<CornerKey, uint32_t, CornerHash> corners;
    corners.reserve(rawTris.size() * 2);
    m_mesh->indices.reserve(rawTris.size() * 3);

    for (const auto& raw : rawTris)
    {
        // Recompute face normal for robustness
        glm::vec3 e1 = raw.v[1] - raw.v[0];
        glm::vec3 e2 = raw.v[2] - raw.v[0];
        glm::vec3 n = glm::normalize(glm::cross(e1, e2));
        // Also true for NaN, which a triangle without an area gives.
        if (!(glm::length(n) >= 0.5f)) n = raw.normal;
        if (!(glm::length(n) <= 2.0f)) n = glm::vec3(0.0f);   // nonsense in the file

        // Faces that point different ways do not share corners, so that the
        // edges between them stay sharp.
        for (const glm::vec3& position : raw.v)
        {
            const auto found = corners.emplace(CornerKey(position, n), (uint32_t)m_mesh->vertices.size());
            if (found.second)
            {
                Vertex vertex;
                vertex.position = position;
                vertex.normal = n;
                m_mesh->vertices.push_back(vertex);
            }
            m_mesh->indices.push_back(found.first->second);
        }

        minP = glm::min(minP, glm::min(raw.v[0], glm::min(raw.v[1], raw.v[2])));
        maxP = glm::max(maxP, glm::max(raw.v[0], glm::max(raw.v[1], raw.v[2])));
    }

    // Bounding box
    m_mesh->bounds.min = minP;
    m_mesh->bounds.max = maxP;

    // Derived properties
    glm::vec3 ext = maxP - minP;
    m_mesh->center = (minP + maxP) * 0.5f;
    m_mesh->radius = glm::length(ext) * 0.5f;
    if (m_mesh->radius < 1e-5f) m_mesh->radius = 1.0f;
    m_mesh->cameradistance = m_mesh->radius * 3.0f;

    //printf("[StlLoader] Loaded %zu triangles, %zu vertices from %s\n",
    //    rawTris.size(), m_mesh->vertices->size(), filePath.c_str());

    m_cache.setMesh(filePath, m_mesh);

    return true;
}