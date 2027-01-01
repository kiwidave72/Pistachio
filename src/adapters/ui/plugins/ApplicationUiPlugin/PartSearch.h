#pragma once

#include "domain/ModelCache.h"
#include "domain/Project.h"
#include "domain/ProjectFolder.h"

#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

// The search box above the parts tree, and which rows are left when it is used:
// the parts with the text in their name, and what those are in.
class PartSearch
{
public:
    // For the parts in one mesh. Kept until the text changes, because a big
    // assembly has thousands of parts.
    struct NestedFinds
    {
        std::weak_ptr<domain::v1::Mesh> mesh;
        std::vector<int> found;     // the places of those with the text in their name
        std::vector<bool> shown;    // for every part, whether it or a part in it was found
    };

    // The box with its buttons takes the full width. `anyVisible` is whether one
    // of the found parts on the plates is visible, nothing if there are none.
    // Returns whether the button to hide or show them was clicked.
    bool renderBox(std::optional<bool> anyVisible);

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

    // Null if nothing in the mesh was found.
    const NestedFinds* nestedFinds(const std::shared_ptr<domain::v1::Mesh>& mesh);

private:
    std::string m_text;     // as typed
    std::string m_wanted;   // in lower case, empty if it is too short

    std::unordered_map<const domain::v1::Mesh*, NestedFinds> m_nested;
};
