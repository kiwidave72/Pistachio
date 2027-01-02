#pragma once

#include "ports/IComponentResolver.h"

#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <vector>

// An assembly as it is saved in a JSON file: only what is shown, with where
// everything goes. So it opens without looking for toolheads. See "What is saved"
// in docs/Pistachio-Mating.md.
namespace assembly_file {

    // A CAD file, with what it takes to find it on another computer.
    struct CadFile
    {
        std::string path;           // UTF-8, as it is called in SavedAssembly::found
        std::string relativePath;   // from the folder of the JSON file. Empty on another drive
        std::string repositoryName; // empty if it is not in the library
        std::string repositoryUrl;  // empty for a plain folder
        std::string pathInRepository;
        std::string hash;           // see FileHash
    };

    // What the user has changed of what is shown.
    struct PartVisibility
    {
        int file = 0;   // by its place in Assembly::files
        ports::PartInFile part;
        bool isVisible = true;
    };

    struct SavedAssembly
    {
        std::string printer;
        std::vector<CadFile> files;
        // No more than one combination, and the mods that are shown with it.
        ports::ComponentResolveResult found;
        std::map<int, ports::BeamPlacing> placings;   // by the place of the mod in `found`
        std::vector<PartVisibility> visibility;
    };

    // Sets the relative paths, for a JSON file in this folder.
    std::string toText(SavedAssembly assembly, const std::filesystem::path& folder);

    // locate gets a file as it was saved, and returns where it is now. Throws a
    // std::runtime_error with a text for the user if this is not such a file.
    SavedAssembly fromText(const std::string& text, const std::function<std::string(const CadFile&)>& locate);

}
