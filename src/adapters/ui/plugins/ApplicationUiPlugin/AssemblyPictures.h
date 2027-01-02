#pragma once

// -----------------------------------------------------------------------
// AssemblyPictures.h
//
// Small pictures of everything that fits on a printer: each on the printer as it is
// in its file. Made one at a time when they are on screen for the first time, and
// kept in %LOCALAPPDATA%\Pistachio\AssemblyPictures, because reading the files of a
// whole library takes long. That folder can be deleted at any time.
// -----------------------------------------------------------------------

#include "adapters/ui/plugins/ApplicationUiPlugin/AssemblyGLRender.h"
#include "ports/IAssemblyService.h"

#include <glad/glad.h>

#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

class AssemblyPictures
{
public:
    static constexpr int k_width = 336, k_height = 200;   // pixels, for a tile half this size

    AssemblyPictures();

    // 0 while there is none. Call it only for what is on screen. Needs OpenGL.
    GLuint get(ports::IAssemblyService& service, const ports::AssemblyPick& pick);
    // Once in every frame, after the calls of get(). Makes one of those that are missing.
    void update(ports::IAssemblyService& service);

private:
    struct Entry
    {
        GLuint texture = 0;
        std::filesystem::path file;   // empty if there is no place for it
    };
    // What the picture depends on, as a file name.
    static std::string nameOf(const ports::Assembly& assembly, const ports::AssemblyPick& pick);
    static GLuint textureOf(const unsigned char* pixels);
    bool make(ports::IAssemblyService& service, const ports::AssemblyPick& pick, Entry& entry);

    std::filesystem::path m_folder;
    std::map<std::string, Entry> m_entries;   // by their names
    // The names, by combination and mod, for this version of the list.
    std::map<std::pair<int, int>, std::string> m_names;
    int m_foundVersion = -1;
    std::vector<ports::AssemblyPick> m_missing;   // in this frame
    int m_readInFrame = 0;

    const ports::Assembly* m_drawn = nullptr;
    AssemblyGLRender m_scene;
};
