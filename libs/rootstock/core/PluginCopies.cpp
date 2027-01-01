#include "rootstock/core/PluginCopies.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <map>
#include <optional>
#include <string>
#include <system_error>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#endif

namespace fs = std::filesystem;

namespace {

    struct PluginCopy
    {
        fs::path path;
        std::string plugin;
        std::uint64_t time = 0;
        std::uint64_t processId = 0;
    };

    // Takes "_<number>" off the end of the name.
    std::optional<std::uint64_t> takeNumber(std::string& name)
    {
        const std::size_t underscore = name.rfind('_');
        if (underscore == std::string::npos) return std::nullopt;

        const std::string digits = name.substr(underscore + 1);
        const bool isNumber = !digits.empty() && digits.size() < 19
            && digits.find_first_not_of("0123456789") == std::string::npos;
        if (!isNumber) return std::nullopt;

        name.resize(underscore);
        return std::stoull(digits);
    }

    // The loaders name a copy <plugin>_<time>_<process id>.dll. Any other file is
    // not ours to delete.
    std::optional<PluginCopy> parseCopy(const fs::path& path)
    {
        if (path.extension() != ".dll") return std::nullopt;

        PluginCopy copy;
        copy.path = path;
        copy.plugin = path.stem().u8string();
        const auto processId = takeNumber(copy.plugin);
        const auto time = processId ? takeNumber(copy.plugin) : std::nullopt;
        if (!time || copy.plugin.empty()) return std::nullopt;

        copy.processId = *processId;
        copy.time = *time;
        return copy;
    }

#ifdef _WIN32
    bool isOtherRunningProcess(std::uint64_t processId)
    {
        if (processId == ::GetCurrentProcessId()) return false;

        HANDLE process = ::OpenProcess(SYNCHRONIZE, FALSE, static_cast<DWORD>(processId));
        if (!process) return ::GetLastError() == ERROR_ACCESS_DENIED;

        const bool running = ::WaitForSingleObject(process, 0) == WAIT_TIMEOUT;
        ::CloseHandle(process);
        return running;
    }
#else
    // Plugins only load on Windows, so there is nothing to tell apart here.
    bool isOtherRunningProcess(std::uint64_t) { return true; }
#endif

}

void removeOldPluginCopies(const fs::path& pluginsDir)
{
    std::error_code error;
    std::map<std::string, std::vector<PluginCopy>> copiesByPlugin;
    for (fs::directory_iterator it(pluginsDir / "_loaded", error), end; !error && it != end; it.increment(error))
    {
        if (auto copy = parseCopy(it->path()))
            copiesByPlugin[copy->plugin].push_back(std::move(*copy));
    }

    int removed = 0;
    for (auto& [plugin, copies] : copiesByPlugin)
    {
        std::error_code ignored;
        if (fs::exists(pluginsDir / fs::u8path(plugin + ".dll"), ignored))
        {
            const auto newest = std::max_element(copies.begin(), copies.end(),
                [](const PluginCopy& a, const PluginCopy& b) { return a.time < b.time; });
            copies.erase(newest);
        }

        // One that can't be deleted now is tried again the next time.
        for (const PluginCopy& copy : copies)
            if (!isOtherRunningProcess(copy.processId) && fs::remove(copy.path, ignored)) ++removed;
    }

    if (removed > 0)
        printf("[PluginCopies] removed %d old plugin copies from %s\n", removed, pluginsDir.filename().u8string().c_str());
}
