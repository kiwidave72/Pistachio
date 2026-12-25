#include "adapters/plugins/ApplicationPlugin/RecentWorkspaces.h"

#include <nlohmann/json.hpp>

#include <algorithm>

RecentWorkspaces::RecentWorkspaces(ports::IConfigPort& config)
    : m_config(config)
{
}

// Ignores anything that isn't a list of strings, the file is hand-editable.
std::vector<std::string> RecentWorkspaces::paths() const
{
    std::vector<std::string> result;

    const nlohmann::json stored = m_config.get(k_ns, k_key);
    if (!stored.is_array()) return result;

    for (const auto& entry : stored)
    {
        if (result.size() == k_maxEntries) break;
        if (!entry.is_string()) continue;

        const std::string path = entry.get<std::string>();
        if (!path.empty() && std::find(result.begin(), result.end(), path) == result.end())
            result.push_back(path);
    }
    return result;
}

void RecentWorkspaces::add(const std::string& path)
{
    std::vector<std::string> list = paths();
    list.erase(std::remove(list.begin(), list.end(), path), list.end());
    list.insert(list.begin(), path);
    if (list.size() > k_maxEntries)
        list.resize(k_maxEntries);
    save(list);
}

void RecentWorkspaces::remove(const std::string& path)
{
    std::vector<std::string> list = paths();
    list.erase(std::remove(list.begin(), list.end(), path), list.end());
    save(list);
}

void RecentWorkspaces::save(const std::vector<std::string>& paths)
{
    m_config.set(k_ns, k_key, paths);
    m_config.save();
}
