#pragma once

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstddef>
#include <string>
#include <vector>

// Most recently loaded workspace files, newest first. Paths are UTF-8, which
// both ImGui and the JSON config file expect.
class RecentWorkspaces
{
public:
    static constexpr std::size_t k_maxEntries = 10;

    // Moves the path to the front, dropping the oldest entry when full.
    void add(const std::string& path)
    {
        remove(path);
        m_paths.insert(m_paths.begin(), path);
        if (m_paths.size() > k_maxEntries)
            m_paths.resize(k_maxEntries);
    }

    void remove(const std::string& path)
    {
        m_paths.erase(std::remove(m_paths.begin(), m_paths.end(), path), m_paths.end());
    }

    const std::vector<std::string>& paths() const { return m_paths; }

    nlohmann::json toJson() const { return m_paths; }

    // Ignores anything that isn't a list of strings, the file is hand-editable.
    void fromJson(const nlohmann::json& j)
    {
        m_paths.clear();
        if (!j.is_array()) return;

        for (const auto& entry : j)
        {
            if (m_paths.size() == k_maxEntries) break;
            if (!entry.is_string()) continue;

            const std::string path = entry.get<std::string>();
            if (!path.empty() && std::find(m_paths.begin(), m_paths.end(), path) == m_paths.end())
                m_paths.push_back(path);
        }
    }

private:
    std::vector<std::string> m_paths;
};
