#include "adapters/plugins/ApplicationPlugin/FormerStlFolder.h"

#include <nlohmann/json.hpp>

namespace {

    constexpr const char* k_ns = "slicer.library";
    constexpr const char* k_folder = "folder";
    constexpr const char* k_moved = "movedToList";
    // For a clone of Voron-2 next to this repository.
    constexpr const char* k_defaultFolder = "../Voron-2/STLs";

}

std::string FormerStlFolder::folder() const
{
    const nlohmann::json configured = m_config.get(k_ns, k_folder);
    if (configured.is_string() && !configured.get<std::string>().empty()) return configured.get<std::string>();
    return k_defaultFolder;
}

bool FormerStlFolder::isMoved() const
{
    const nlohmann::json moved = m_config.get(k_ns, k_moved);
    return moved.is_boolean() && moved.get<bool>();
}

void FormerStlFolder::setMoved()
{
    m_config.set(k_ns, k_moved, true);
    m_config.save();
}
