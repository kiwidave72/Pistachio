#pragma once

// -----------------------------------------------------------------------
// IPartFileCache.h
//
// Saves the parts nested in a STEP or 3MF file as files of their own, when the
// user asks for it. Implemented by the pistachio_application plugin. Resolve it
// from core::ServiceRegistry at the point of use.
// See "Extracting nested parts" in docs/Pistachio-Library.md.
// -----------------------------------------------------------------------

#include <functional>
#include <string>

namespace ports {

    enum class ExtractAs
    {
        SeparateFiles,   // one for each innermost part
        OneFile          // the part with everything in it
    };

    struct ExtractResult
    {
        int saved = 0;
        int alreadyThere = 0;   // a file with the same contents was there, and was kept
        std::string folder;     // UTF-8

        // Why it stopped, in words for the user. Empty if all went well.
        // What was saved before that stays.
        std::string problem;
    };

    class IPartFileCache
    {
    public:
        // The whole object, in place of a part nested in it.
        static constexpr int k_wholeObject = -1;

        virtual ~IPartFileCache() = default;

        // Extracts a part by its place in Mesh::parts, from the model with this
        // file hash, which has to be loaded. Hidden parts are extracted too. Every
        // file has the origin of the whole object, so at the same transform as the
        // object it is exactly where the part was. Can be called on any thread.
        // Progress goes from 0 to 1.
        virtual ExtractResult extract(const std::string& modelHash, int nestedPart, ExtractAs as,
            const std::function<void(float)>& progress = {}) = 0;
    };

} // namespace ports
