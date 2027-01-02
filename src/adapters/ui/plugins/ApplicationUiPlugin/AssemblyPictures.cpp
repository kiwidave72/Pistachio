#include "adapters/ui/plugins/ApplicationUiPlugin/AssemblyPictures.h"

#include <stb_image.h>
#define STBI_WRITE_NO_STDIO
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <sstream>
#include <system_error>
#include <utility>

namespace fs = std::filesystem;

using ports::Assembly;
using ports::AssemblyPick;

namespace {

    constexpr int k_version = 1;             // of how they are drawn
    constexpr size_t k_maxFiles = 2000;      // about 100 MB
    constexpr int k_maxReadInFrame = 6;

    fs::path defaultFolder()
    {
#ifdef _WIN32
        const wchar_t* appData = _wgetenv(L"LOCALAPPDATA");
#else
        const char* appData = std::getenv("XDG_CACHE_HOME");
#endif
        return appData && *appData ? fs::path(appData) / "Pistachio" / "AssemblyPictures" : fs::path();
    }

    // Those that were made the longest ago.
    void removeOld(const fs::path& folder)
    {
        std::error_code error;
        std::vector<std::pair<fs::file_time_type, fs::path>> files;
        for (fs::directory_iterator it(folder, error), end; !error && it != end; it.increment(error))
        {
            std::error_code ignored;
            if (it->path().extension() == ".png") files.push_back({ it->last_write_time(ignored), it->path() });
        }
        if (files.size() <= k_maxFiles) return;
        std::sort(files.begin(), files.end());
        for (size_t i = 0; i < files.size() - k_maxFiles / 2; ++i) fs::remove(files[i].second, error);
    }

    // Which file it is, and whether it has changed.
    void addFile(std::ostream& text, const std::string& path)
    {
        std::error_code ignored;
        const fs::path file = fs::u8path(path);
        text << path << '|' << fs::file_size(file, ignored) << '|' << fs::last_write_time(file, ignored).time_since_epoch().count() << '|';
    }

    void addPlace(std::ostream& text, const glm::dmat4& place)
    {
        for (int column = 0; column < 4; ++column)
            for (int row = 0; row < 3; ++row) text << std::lround(place[column][row] * 100.0) << ',';
        text << '|';
    }

    void addNames(std::ostream& text, const std::vector<ports::PartInFile>& parts)
    {
        for (const auto& part : parts) text << part.parent << '/' << part.name << ',';
        text << '|';
    }

}

AssemblyPictures::AssemblyPictures()
    : m_folder(defaultFolder()), m_scene([this]() { return m_drawn; })
{
    if (!m_folder.empty()) removeOld(m_folder);
}

std::string AssemblyPictures::nameOf(const Assembly& assembly, const AssemblyPick& pick)
{
    std::ostringstream text;
    text << k_version << '|';
    addFile(text, assembly.printer);
    if (pick.combination >= 0)
    {
        addNames(text, assembly.found.replacedParts);
        for (const auto& mate : assembly.found.combinations[pick.combination].mates)
        {
            addFile(text, mate.file);
            addPlace(text, mate.placement);
            addNames(text, mate.leftOut);
        }
    }
    if (pick.mod >= 0)
    {
        const auto& mod = assembly.found.mods[pick.mod];
        text << "mod|" << mod.part << '|';
        addFile(text, mod.file);
        for (const auto& place : mod.placements) addPlace(text, place);
        addNames(text, mod.leftOut);
        addNames(text, mod.replaced);
        addNames(text, mod.moved);
    }

    uint64_t hash = 14695981039346656037ull;   // FNV-1a, the same in every version of Pistachio
    for (const char c : text.str()) hash = (hash ^ static_cast<unsigned char>(c)) * 1099511628211ull;
    char name[17];
    std::snprintf(name, sizeof(name), "%016llx", static_cast<unsigned long long>(hash));
    return name;
}

GLuint AssemblyPictures::textureOf(const unsigned char* pixels)
{
    GLuint texture = 0;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB8, k_width, k_height, 0, GL_RGB, GL_UNSIGNED_BYTE, pixels);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);
    return texture;
}

GLuint AssemblyPictures::get(ports::IAssemblyService& service, const AssemblyPick& pick)
{
    const Assembly& assembly = service.assembly();
    if (assembly.files.empty() || !glad_glGenTextures) return 0;
    if (m_foundVersion != assembly.foundVersion)
    {
        m_foundVersion = assembly.foundVersion;
        m_names.clear();
        // Pictures of things that are not in the list any more are on disk.
        for (const auto& [name, entry] : m_entries)
            if (entry.texture) glDeleteTextures(1, &entry.texture);
        m_entries.clear();
    }

    std::string& name = m_names[{ pick.combination, pick.mod }];
    if (name.empty()) name = nameOf(assembly, pick);
    auto known = m_entries.find(name);
    if (known == m_entries.end())
    {
        if (m_readInFrame >= k_maxReadInFrame) return 0;
        ++m_readInFrame;
        Entry entry;
        if (!m_folder.empty())
        {
            entry.file = m_folder / (name + ".png");
            std::ifstream file(entry.file, std::ios::binary);
            const std::vector<char> bytes{ std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>() };
            int width = 0, height = 0, channels = 0;
            if (stbi_uc* pixels = bytes.empty() ? nullptr
                : stbi_load_from_memory(reinterpret_cast<const stbi_uc*>(bytes.data()), static_cast<int>(bytes.size()), &width, &height, &channels, 3))
            {
                if (width == k_width && height == k_height) entry.texture = textureOf(pixels);
                stbi_image_free(pixels);
            }
        }
        known = m_entries.emplace(name, std::move(entry)).first;
    }
    if (!known->second.texture) m_missing.push_back(pick);
    return known->second.texture;
}

void AssemblyPictures::update(ports::IAssemblyService& service)
{
    m_readInFrame = 0;
    for (const AssemblyPick& pick : std::exchange(m_missing, {}))
    {
        if (service.isUnreadable(pick)) continue;
        const auto name = m_names.find({ pick.combination, pick.mod });
        if (name == m_names.end()) continue;
        make(service, pick, m_entries[name->second]);
        return;
    }
}

bool AssemblyPictures::make(ports::IAssemblyService& service, const AssemblyPick& pick, Entry& entry)
{
    m_drawn = service.readForPicture(pick);
    if (!m_drawn) return false;

    const int mod = pick.mod < 0 ? -1 : 0;
    m_scene.setLooksAtOutside(mod == 0 && AssemblyGLRender::isOutside(m_drawn->found.mods.front()));
    // Most of those are inside the toolhead, next to parts of the same color.
    m_scene.setHighlightedMod(mod == 0 && m_drawn->files.back().isOfToolhead ? 0 : -1);
    CameraState camera;
    const float fovY = camera.fovYRadians;
    camera = m_scene.cameraForPart(mod, fovY, static_cast<float>(k_width) / k_height);
    camera.fovYRadians = fovY;
    m_scene.render(k_width, k_height, camera, ViewportRenderContext{});
    m_drawn = nullptr;
    if (!m_scene.getTexture()) return false;

    std::vector<unsigned char> pixels(static_cast<size_t>(k_width) * k_height * 3);
    glBindTexture(GL_TEXTURE_2D, m_scene.getTexture());
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGB, GL_UNSIGNED_BYTE, pixels.data());
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    glBindTexture(GL_TEXTURE_2D, 0);
    entry.texture = textureOf(pixels.data());
    if (entry.file.empty()) return true;

    // Without it, the picture is made again next time.
    std::error_code ignored;
    fs::create_directories(m_folder, ignored);
    std::ofstream file(entry.file, std::ios::binary);
    stbi_write_png_to_func([](void* to, void* data, int size) { static_cast<std::ofstream*>(to)->write(static_cast<const char*>(data), size); },
        &file, k_width, k_height, 3, pixels.data(), k_width * 3);
    return true;
}
