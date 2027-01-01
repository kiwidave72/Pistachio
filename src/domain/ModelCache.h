#pragma once
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <array>
#include <cstdint>
#include <vector>
#include <string>
#include <regex>
#include <sstream>
#include <fstream>
#include <memory>
#include <mutex>
#include <unordered_map>

#include <nlohmann/json.hpp>

#include <glm/glm.hpp>

#include "domain/Transform.h"

// glm::vec3 to_json/from_json — REMOVED. Now provided via
// Transform.h -> domain/GlmJson.h, single canonical definition,
// no longer duplicated here.

namespace domain::v1 {

    class Vertex
    {
    public:
        glm::vec3 position;
        glm::vec3 normal;
    };

    //refactor to Vertex
    struct RawTriangle
    {
        glm::vec3 normal;
        glm::vec3 v[3];
    };

    struct TriangleView
    {
        const Vertex* v1;
        const Vertex* v2;
        const Vertex* v3;
    };


    class BoundingBox
    {
    public:
        glm::vec3 min;
        glm::vec3 max;

        glm::vec3 size() const
        {
            return {
                max.x - min.x,
                max.y - min.y,
                max.z - min.z
            };
        }

        glm::vec3 center() const
        {
            return {
                (min.x + max.x) * 0.5f,
                (min.y + max.y) * 0.5f,
                (min.z + max.z) * 0.5f
            };
        }
    };

    // Red, green, blue as on the screen, and 255 if there is a color or 0 if not.
    using VertexColor = std::array<uint8_t, 4>;

    // A part inside a mesh, from the assembly in a STEP or 3MF file. The triangles are
    // already where the assembly puts them.
    struct MeshPart
    {
        std::string name;    // UTF-8
        int parent = -1;     // in Mesh::parts, -1 for the outermost ones
        int nested = 0;      // how many parts are in it, at any depth

        // Where the file puts the part: from its own coordinates to those of the
        // file, both in mm. The same part in another place only differs in this.
        glm::dmat4 placement{ 1.0 };
    };

    struct IndexRange
    {
        uint32_t first = 0;
        uint32_t count = 0;
    };

    class Mesh
    {
    public:

        int Id = 0;

        std::string name;
        std::string fileName;
        std::string fileLocation;

        std::vector<Vertex> vertices;
        std::vector<uint32_t> indices;

        // The colors saved in the file, one for each vertex. Empty if it has
        // none, as for STL files. Only for drawing.
        std::vector<VertexColor> colors;

        // The parts nested in this one, each directly followed by those in it.
        // Empty for STL files. See also domain/MeshParts.h.
        std::vector<MeshPart> parts;
        // Which indices belong to each of them, including the parts in it.
        std::vector<IndexRange> partRanges;

        BoundingBox bounds;

        glm::vec3 center;

        // Where the origin of this mesh is in the coordinates of its file. Not 0
        // if it was moved: for STEP and 3MF files it goes to the middle of the bounds.
        glm::vec3 originInFile{ 0.0f };

        float cameradistance = 0.0f;
        float radius = 0.0f;

        TriangleView Mesh::triangle(size_t index) const
        {
            size_t i = index * 3;

            return
            {
                &vertices[indices[i]],
                &vertices[indices[i + 1]],
                &vertices[indices[i + 2]]
            };
        }
    };

    class Model {

    public:
        std::string Id;
        std::string name;
        std::string label;
        std::string fileName;
        std::string fileLocation;
        std::shared_ptr<Mesh> mesh;

    };

    // Use this instead of std::make_shared<Model>() in plugins. Models live on
    // in the cache and the workspace after a plugin is unloaded, and
    // make_shared would leave their cleanup code inside the plugin's DLL.
    std::shared_ptr<Model> createModel();

    // The same for meshes, as a copy of another one.
    std::shared_ptr<Mesh> createMesh(const Mesh& source);

    // Sets everything that follows from the vertices: bounds, center, radius
    // and cameradistance. There has to be at least one vertex.
    void measureMesh(Mesh& mesh);

    // 1. Convert Model instance to JSON
    inline void to_json(nlohmann::json& j, const Model& m) {
        j["Id"] = m.Id;
        j["name"] = m.name;
        j["label"] = m.label;
        j["fileName"] = m.fileName;
        j["fileLocation"] = m.fileLocation;

    }

    // 2. Convert JSON back into a Model instance
    inline void from_json(const nlohmann::json& j, Model& m) {

        // Deserialize primitive and string types safely
        if (j.contains("Id")) j["Id"].get_to(m.Id);
        if (j.contains("name")) j["name"].get_to(m.name);
        if (j.contains("label")) j["label"].get_to(m.label);
        if (j.contains("fileName")) j["fileName"].get_to(m.fileName);
        if (j.contains("fileLocation")) j["fileLocation"].get_to(m.fileLocation);

    }



    class ImportedAsset
    {
    public:
        std::string         Id;
        std::string name;          // clean display name (no xN/[A])
        std::string label;         // original filename stem
        std::string fileName;      // filename with extension
        std::string fileLocation;
        std::string description;   // e.g. "Print x3 | Accent colour [A]"
        int         quantity = 1;
        bool        isAccent = false;
    };


    // Every accessor takes the lock, because a slice reads the cache on
    // worker threads while the UI thread can add to it.
    class ModelCache
    {
    public:
        // Models, by file hash
        std::shared_ptr<Model> getModel(const std::string& hash) const;
        void setModel(const std::string& hash, std::shared_ptr<Model> model);

        // Meshes, by file path
        std::shared_ptr<Mesh> getMesh(const std::string& filePath) const;
        void setMesh(const std::string& filePath, std::shared_ptr<Mesh> mesh);
        void removeMesh(const std::string& filePath);

        // Assets point into the project that owns them. Null if not found.
        ImportedAsset* getAsset(const std::string& hash) const;
        ImportedAsset* getAssetByPath(const std::string& filePath) const;
        // By its Id (the file hash) and by its fileLocation.
        void addAsset(ImportedAsset* asset);
        void clearAssets();
        // Swaps the assets of the two caches.
        void swapAssets(ModelCache& other);

    private:
        std::unordered_map<std::string, ImportedAsset*> m_assets;         // by file hash
        std::unordered_map<std::string, ImportedAsset*> m_assetsByPath;   // identical files share a hash
        std::unordered_map<std::string, std::shared_ptr<Model>> m_models;
        std::unordered_map<std::string, std::shared_ptr<Mesh>> m_meshes;

        mutable std::mutex m_mutex;

    };
    // ModelCache.cpp



}