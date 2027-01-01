#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>

namespace adapters::scanning {

    // The hash by which workspaces and the caches know a file: 64 bit FNV-1a of
    // its bytes. Changing it would make every saved workspace lose its parts.
    class FileHash
    {
    public:
        void add(const char* bytes, std::size_t count)
        {
            for (std::size_t i = 0; i < count; ++i)
            {
                m_hash ^= static_cast<std::uint8_t>(bytes[i]);
                m_hash *= 1099511628211ULL;
            }
        }

        // 16 hexadecimal digits.
        std::string text() const
        {
            char hex[17];
            std::snprintf(hex, sizeof(hex), "%016llx", static_cast<unsigned long long>(m_hash));
            return hex;
        }

    private:
        std::uint64_t m_hash = 14695981039346656037ULL;
    };

}
