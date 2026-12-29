#pragma once

#include "domain/ModelCache.h"
#include "domain/Project.h"
#include "domain/ProjectFolder.h"

#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

// The search box above the parts tree, and which rows are left when it is used:
// the parts with the text in their name, and what those are in.
class PartSearch
{
public:
    // The box takes the full width.
    void renderBox();

    // False until enough is typed. Everything is shown then.
    bool isActive() const { return !m_wanted.empty(); }
    const std::string& text() const { return m_text; }

    // Whether the name has the text in it, in capitals or not.
    bool matches(const std::string& name) const;

    // Whether there is anything to show of these.
    bool finds(const domain::v1::Project& project, const domain::v1::ModelCache& models);
    bool finds(const domain::v1::BuildPlate& plate, const domain::v1::ModelCache& models);
    bool finds(const domain::v1::ModelInstance& instance, const domain::v1::ModelCache& models);
    bool finds(const domain::v1::ProjectFolder& folder) const;

    // For every part in the mesh, whether it is shown. Null if none is.
    const std::vector<bool>* nestedFinds(const std::shared_ptr<domain::v1::Mesh>& mesh);

private:
    std::string m_text;     // as typed
    std::string m_wanted;   // in lower case, empty if it is too short

    // Kept until the text changes, because a big assembly has thousands of parts.
    struct NestedFinds
    {
        std::weak_ptr<domain::v1::Mesh> mesh;
        std::vector<bool> shown;
        bool any = false;
    };
    std::unordered_map<const domain::v1::Mesh*, NestedFinds> m_nested;
};
