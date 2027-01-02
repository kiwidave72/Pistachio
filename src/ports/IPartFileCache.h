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
#include <memory>
#include <set>
#include <string>

namespace ports {

    enum class ExtractAs
    {
        SeparateFiles,   // one for each innermost part
        OneFile          // the part with everything in it
    };

    struct ExtractResult
    {
        int parts = 0;
        int files = 0;          // fewer than parts if some have the same shape
        int newFiles = 0;       // the others were there already, and were kept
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
        // file hash, which has to be loaded. Hidden parts are extracted too. Parts
        // with the same shape share one file, in the part's own coordinates. Where each
        // of them is comes from the STEP or 3MF file, and goes in the list next to the
        // files. Can be called on any thread.
        // Progress goes from 0 to 1.
        virtual ExtractResult extract(const std::string& modelHash, int nestedPart, ExtractAs as,
            const std::function<void(float)>& progress = {}) = 0;

        // The parts of this model that were extracted, now or earlier, and still have
        // their file. By their place in Mesh::parts. Never null. Quick enough to ask in
        // every frame.
        virtual std::shared_ptr<const std::set<int>> extractedParts(const std::string& modelHash) = 0;
    };

} // namespace ports
