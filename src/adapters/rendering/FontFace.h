#pragma once

#include <cstdint>
#include <string>
#include <vector>

// FreeType's own names for its handles, so that ft2build.h stays in the .cpp.
struct FT_LibraryRec_;
struct FT_FaceRec_;

// Text as a picture: one byte per pixel, 0 for nothing and 255 for letter, top
// row first.
struct TextImage
{
    int width = 0, height = 0;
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

    // `text` is UTF-8. Text that is wider than `maxWidth` pixels is wrapped,
    // with the lines centered. If it needs more than `maxLines`, it is cut off
    // and ends in dots. The height only depends on the number of lines.
    TextImage render(const std::string& text, int fontSize, int maxWidth, int maxLines);

    // The size of the picture that render() makes, without the pixels.
    TextImage measure(const std::string& text, int fontSize, int maxWidth, int maxLines);

private:
    struct Line { std::vector<uint32_t> characters; int width = 0; };
    std::vector<Line> wrap(const std::string& text, int maxWidth, int maxLines);
    int lineWidth(const std::vector<uint32_t>& characters);
    TextImage emptyImage(const std::vector<Line>& lines) const;
    int lineHeight() const;
    int ascender() const;

    FT_LibraryRec_* m_library = nullptr;
    FT_FaceRec_* m_face = nullptr;
};
