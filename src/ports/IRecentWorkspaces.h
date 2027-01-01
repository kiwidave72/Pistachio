#pragma once

#include <string>
#include <vector>

namespace ports {

    // The workspace files opened most recently, newest first. Paths are UTF-8.
    // Changes are saved to the config file straight away, so the list survives
    // a crash. Implemented by the pistachio_application plugin.
    class IRecentWorkspaces
    {
    public:
        virtual ~IRecentWorkspaces() = default;

        virtual std::vector<std::string> paths() const = 0;

        // Moves the path to the front, dropping the oldest entry when full.
        virtual void add(const std::string& path) = 0;
        virtual void remove(const std::string& path) = 0;
    };

} // namespace ports
