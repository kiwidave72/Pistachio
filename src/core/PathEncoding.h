#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <system_error>

namespace core {

    // The STL library and the loaders take paths in the system encoding, not
    // UTF-8. Empty if the path has characters that encoding does not have.
    inline std::optional<std::string> toSystemPath(const std::string& utf8Path)
    {
        try
        {
            return std::filesystem::u8path(utf8Path).string();
        }
        catch (const std::system_error&)
        {
            return std::nullopt;
        }
    }

}
