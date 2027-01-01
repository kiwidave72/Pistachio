#include "adapters/plugins/PrusaSlicerPlugin/PlateStl.h"

#include "domain/MeshParts.h"

#include <array>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <set>
#include <vector>

namespace prusa {

    namespace {

        // A binary STL triangle: normal, three corners, and two unused bytes.
        // The normal is left at 0, readers then work it out from the corners.
        constexpr size_t k_triangleBytes = 50;

        void addPart(std::vector<char>& triangles, const domain::v1::Mesh& mesh,
            const std::set<int>& hiddenParts, const glm::mat4& toBed)
        {
            for (const auto& range : domain::v1::visibleRanges(mesh, hiddenParts))
            for (size_t i = range.first; i + 2 < size_t(range.first) + range.count; i += 3)
            {
                std::array<float, 12> numbers{};
                for (size_t corner = 0; corner < 3; ++corner)
                {
                    const glm::vec3 local = mesh.vertices[mesh.indices[i + corner]].position;
                    const glm::vec3 onBed = glm::vec3(toBed * glm::vec4(local, 1.0f));
                    for (int axis = 0; axis < 3; ++axis) numbers[3 + corner * 3 + axis] = onBed[axis];
                }
                const size_t at = triangles.size();
                triangles.resize(at + k_triangleBytes);
                std::memcpy(triangles.data() + at, numbers.data(), sizeof(numbers));
            }
        }

    }

    std::string savePlateAsStl(const domain::v1::WorkspaceStore& store, const domain::v1::ModelCache& cache,
        const std::string& buildPlateId, const std::filesystem::path& file)
    {
        std::vector<char> triangles;
        std::string missing;
        store.read([&](const domain::v1::Workspace& ws)
            {
                for (const auto* project : ws.projects)
                {
                    if (!project) continue;
                    for (const auto* plate : project->buildPlates)
                    {
                        if (!plate || plate->Id != buildPlateId || !plate->visible) continue;
                        for (const auto& part : plate->modelInstances)
                        {
                            if (!part || !part->visible) continue;
                            const auto model = cache.getModel(part->modelHash);
                            if (model && model->mesh) addPart(triangles, *model->mesh, part->hiddenParts, part->transform.matrix());
                            else missing += "\n  " + part->name;
                        }
                    }
                }
            });
        if (!missing.empty()) return "these parts are not loaded:" + missing;
        if (triangles.empty()) return "there are no visible parts on the build plate";

        // The header must not start with "solid", which means a text STL.
        std::array<char, 80> header{};
        std::strcpy(header.data(), "Pistachio build plate");
        const uint32_t count = static_cast<uint32_t>(triangles.size() / k_triangleBytes);

        std::ofstream out(file, std::ios::binary);
        out.write(header.data(), header.size());
        out.write(reinterpret_cast<const char*>(&count), sizeof(count));
        out.write(triangles.data(), static_cast<std::streamsize>(triangles.size()));
        out.close();
        return out ? std::string{} : "could not write " + file.u8string();
    }

} // namespace prusa
