#pragma once

#include <map>
#include <set>
#include <string>
#include <vector>

#include "ModelCache.h"
#include <nlohmann/json.hpp>  

namespace domain::v1 {



    class ModelInstance
    {
    public:

        ModelInstance();
        explicit ModelInstance(std::string existingId);
        ~ModelInstance() = default;

        // Identity
        std::string id;
        std::string name;
        std::string modelHash;

        // Where the STL file was, UTF-8. Only for a file that was not in the
        // STL library, otherwise empty.
        std::string fileLocation;

        // Placement
        Transform transform;

        // Is the transform for a mesh with its origin in the middle? Only for STEP
        // and 3MF files. Workspaces from before that have the place of the file's origin.
        bool centeredOrigin = false;
     
        // A hidden part stays on its plate, but is not drawn and not sliced.
        bool visible = true;

        // The same for parts nested in it, by their place in Mesh::parts. Hiding
        // one also hides those in it, whatever is in here for them.
        std::set<int> hiddenParts;

        // Components that were moved on their own, by their place in Mesh::parts. How
        // far from their place in the object, in mm along X and Y of the plate. The
        // parts in one move with it. See MeshPieces.h.
        std::map<int, glm::vec2> movedParts;

        glm::vec3 color{ 0.65f, 0.35f, 0.85f }; // Default purple

      
    private:


    };



    inline void to_json(nlohmann::json& j, const ModelInstance& instance)
    {
        j =
        {
            { "id", instance.id },
            { "name", instance.name },
            { "modelHash", instance.modelHash },

            { "transform", instance.transform }

        };
        if (!instance.fileLocation.empty())
            j["fileLocation"] = instance.fileLocation;
        if (instance.centeredOrigin)
            j["centeredOrigin"] = true;
        if (!instance.visible)
            j["visible"] = false;
        if (!instance.hiddenParts.empty())
            j["hiddenParts"] = instance.hiddenParts;
        for (const auto& [part, offset] : instance.movedParts)
            j["movedParts"].push_back({ { "part", part }, { "offset", { offset.x, offset.y } } });
    }

    inline void from_json(const nlohmann::json& j, ModelInstance& instance)
    {
        if (j.contains("id"))
            j.at("id").get_to(instance.id);

        if (j.contains("name"))
            j.at("name").get_to(instance.name);

        if (j.contains("modelHash"))
            j.at("modelHash").get_to(instance.modelHash);

        if (j.contains("fileLocation"))
            j.at("fileLocation").get_to(instance.fileLocation);

        if (j.contains("transform"))
            j.at("transform").get_to(instance.transform);

        instance.centeredOrigin = j.value("centeredOrigin", false);

        // Only saved for hidden parts.
        instance.visible = j.value("visible", true);
        instance.hiddenParts = j.value("hiddenParts", std::set<int>{});

        instance.movedParts.clear();
        if (const auto moved = j.find("movedParts"); moved != j.end() && moved->is_array())
            for (const auto& item : *moved)
            {
                if (!item.is_object() || !item.contains("part") || !item["part"].is_number_integer()) continue;
                const auto offset = item.find("offset");
                if (offset == item.end() || !offset->is_array() || offset->size() != 2
                    || !(*offset)[0].is_number() || !(*offset)[1].is_number()) continue;
                instance.movedParts[item["part"].get<int>()] = { (*offset)[0].get<float>(), (*offset)[1].get<float>() };
            }

    }
}