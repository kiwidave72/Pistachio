#pragma once

#include <cstdint>
#include <string>
#include <vector>

// FreeType's own names for its handles, so that ft2build.h stays in the .cpp.
struct FT_LibraryRec_;
struct FT_FaceRec_;

// One line of text as a picture: one byte per pixel, 0 for nothing and 255 for
// letter, top row first.
struct TextImage
{
    int width = 0, height = 0;
    int fontSize = 0;   // pixels, can be smaller than asked for, see renderLine()
    std::vector<uint8_t> pixels;

    bool empty() const { return pixels.empty(); }
};

// A font file, read with FreeType. Knows nothing about OpenGL.
class FontFace
{
public:
    FontFace() = default;
    ~FontFace();
    FontFace(const FontFace&) = delete;
    FontFace& operator=(const FontFace&) = delete;

    // Arial from the Windows fonts folder. It may not be shipped with the app.
    static std::string arialPath();

    bool load(const std::string& path);

    // `text` is UTF-8. The height only depends on the font size, not on the
    // letters. Text that would be wider than `maxWidth` gets a smaller font.
    TextImage renderLine(const std::string& text, int fontSize, int maxWidth);

    // How wide renderLine() makes the picture if there is no maximum.
    int lineWidth(const std::string& text, int fontSize);

private:
    int measure(const std::vector<uint32_t>& characters);

    FT_LibraryRec_* m_library = nullptr;
    FT_FaceRec_* m_face = nullptr;
};
