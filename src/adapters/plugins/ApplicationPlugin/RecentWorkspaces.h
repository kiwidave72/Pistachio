#pragma once

#include "rootstock/core/IConfigPort.h"
#include "ports/IRecentWorkspaces.h"

#include <cstddef>

// Reads the list from the config every time, so there is no second copy.
class RecentWorkspaces final : public ports::IRecentWorkspaces
{
public:
    explicit RecentWorkspaces(ports::IConfigPort& config);

    std::vector<std::string> paths() const override;
    void add(const std::string& path) override;
    void remove(const std::string& path) override;

private:
    static constexpr std::size_t k_maxEntries = 10;

    // Not registered as a setting, since the config window has no editor for
    // lists.
    static constexpr const char* k_ns = "slicer.workspace";
    static constexpr const char* k_key = "recentFiles";

    void save(const std::vector<std::string>& paths);

    ports::IConfigPort& m_config;
};
