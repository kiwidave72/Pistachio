#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

#include "adapters/rendering/FontFace.h"

#include <ft2build.h>
#include FT_FREETYPE_H

#include <algorithm>
#include <cstddef>

namespace {
    constexpr int k_border = 4;   // empty pixels around the text, so that its edges stay soft
    constexpr int k_extraWidth = 2 * k_border + 2;   // 2 for rounding each letter to pixels

    std::vector<uint32_t> decodeUtf8(const std::string& text)
    {
        std::vector<uint32_t> characters;
        for (size_t i = 0; i < text.size();)
        {
            const uint8_t lead = (uint8_t)text[i++];
            int more = 0;
            uint32_t character = lead;
            if (lead >= 0xF0 && lead < 0xF8) { more = 3; character = lead & 0x07; }
            else if (lead >= 0xE0 && lead < 0xF0) { more = 2; character = lead & 0x0F; }
            else if (lead >= 0xC0 && lead < 0xE0) { more = 1; character = lead & 0x1F; }
            else if (lead >= 0x80) character = '?';   // not UTF-8

            for (; more > 0; --more)
            {
                if (i >= text.size() || ((uint8_t)text[i] & 0xC0) != 0x80) { character = '?'; break; }
                character = (character << 6) | ((uint8_t)text[i++] & 0x3F);
            }
            characters.push_back(character < 0x20 ? ' ' : character);
        }
        return characters;
    }

    // Calls visit(x) for each character, with its glyph loaded in the face and
    // x where it starts, in 1/64 pixel. Returns where the last one ends.
    template <typename Visit>
    FT_Pos layOut(FT_Face face, const std::vector<uint32_t>& characters, FT_Int32 loadFlags, Visit visit)
    {
        FT_Pos x = 0;
        FT_UInt previous = 0;
        for (uint32_t character : characters)
        {
            const FT_UInt glyph = FT_Get_Char_Index(face, character);
            if (previous && glyph)
            {
                FT_Vector kerning{};
                if (FT_Get_Kerning(face, previous, glyph, FT_KERNING_UNFITTED, &kerning) == 0) x += kerning.x;
            }
            previous = glyph;
            if (FT_Load_Glyph(face, glyph, loadFlags | FT_LOAD_NO_HINTING) != 0) continue;
            visit(x);
            x += face->glyph->advance.x;
        }
        return x;
    }
}

FontFace::~FontFace()
{
    if (m_face) FT_Done_Face(m_face);
    if (m_library) FT_Done_FreeType(m_library);
}

std::string FontFace::arialPath()
{
#ifdef _WIN32
    char folder[MAX_PATH] = {};
    const UINT length = GetWindowsDirectoryA(folder, MAX_PATH);
    if (length > 0 && length < MAX_PATH) return std::string(folder) + "\\Fonts\\arial.ttf";
#endif
    return "arial.ttf";
}

bool FontFace::load(const std::string& path)
{
    if (!m_library && FT_Init_FreeType(&m_library) != 0) { m_library = nullptr; return false; }
    if (m_face) { FT_Done_Face(m_face); m_face = nullptr; }
    if (FT_New_Face(m_library, path.c_str(), 0, &m_face) != 0) { m_face = nullptr; return false; }
    return true;
}

// Pixels from the leftmost to the rightmost edge of the text, at the size that
// is set in the face.
int FontFace::lineWidth(const std::vector<uint32_t>& characters)
{
    FT_Pos left = 0, right = 0;
    const FT_Pos end = layOut(m_face, characters, FT_LOAD_DEFAULT, [&](FT_Pos x) {
        const FT_Glyph_Metrics& metrics = m_face->glyph->metrics;
        left = (std::min)(left, x + metrics.horiBearingX);
        right = (std::max)(right, x + metrics.horiBearingX + metrics.width);
    });
    return (int)(((std::max)(right, end) - left + 63) / 64);
}

int FontFace::ascender() const { return (int)((m_face->size->metrics.ascender + 63) / 64); }

int FontFace::lineHeight() const
{
    return ascender() + (int)((-m_face->size->metrics.descender + 63) / 64);
}

std::vector<FontFace::Line> FontFace::wrap(const std::string& text, int maxWidth, int maxLines)
{
    const std::vector<uint32_t> characters = decodeUtf8(text);
    const int room = maxWidth - k_extraWidth;
    auto fits = [&](const std::vector<uint32_t>& line) { return lineWidth(line) <= room; };

    std::vector<Line> lines;
    size_t start = 0;
    while (start < characters.size())
    {
        while (start < characters.size() && characters[start] == ' ') ++start;
        if (start == characters.size()) break;

        // As many characters as fit, but at least one.
        std::vector<uint32_t> line{ characters[start] };
        size_t end = start + 1;
        while (end < characters.size())
        {
            line.push_back(characters[end]);
            if (!fits(line)) { line.pop_back(); break; }
            ++end;
        }

        if (end < characters.size() && (int)lines.size() + 1 == maxLines)
        {
            const uint32_t dots = 0x2026;
            while (!line.empty() && line.back() == ' ') line.pop_back();
            line.push_back(dots);
            while (line.size() > 1 && !fits(line)) line.erase(line.end() - 2);
            end = characters.size();
        }
        else if (end < characters.size() && characters[end] != ' ')
        {
            // Go back to the end of a word. A word that is wider than a whole
            // line is broken where the line is full.
            size_t wordEnd = end;
            while (wordEnd > start && characters[wordEnd - 1] != ' ' && characters[wordEnd - 1] != '-'
                && characters[wordEnd - 1] != '_') --wordEnd;
            if (wordEnd > start) end = wordEnd;
            line.assign(characters.begin() + start, characters.begin() + end);
        }
        while (line.size() > 1 && line.back() == ' ') line.pop_back();

        const int width = lineWidth(line);
        lines.push_back({ std::move(line), width });
        start = end;
    }
    return lines;
}

TextImage FontFace::emptyImage(const std::vector<Line>& lines) const
{
    TextImage image;
    for (const Line& line : lines) image.width = (std::max)(image.width, line.width + k_extraWidth);
    if (!lines.empty()) image.height = (int)lines.size() * lineHeight() + 2 * k_border;
    return image;
}

TextImage FontFace::measure(const std::string& text, int fontSize, int maxWidth, int maxLines)
{
    if (!m_face || FT_Set_Pixel_Sizes(m_face, 0, (FT_UInt)fontSize) != 0) return {};
    return emptyImage(wrap(text, maxWidth, maxLines));
}

TextImage FontFace::render(const std::string& text, int fontSize, int maxWidth, int maxLines)
{
    if (!m_face || FT_Set_Pixel_Sizes(m_face, 0, (FT_UInt)fontSize) != 0) return {};

    const std::vector<Line> lines = wrap(text, maxWidth, maxLines);
    TextImage image = emptyImage(lines);
    image.pixels.assign((size_t)image.width * image.height, 0);

    int baseline = k_border + ascender();
    for (const Line& line : lines)
    {
        // The first letter can start a little left of 0.
        FT_Pos left = 0;
        layOut(m_face, line.characters, FT_LOAD_DEFAULT, [&](FT_Pos x) {
            left = (std::min)(left, x + m_face->glyph->metrics.horiBearingX);
        });

        const int lineLeft = (image.width - line.width) / 2;
        layOut(m_face, line.characters, FT_LOAD_RENDER, [&](FT_Pos x) {
            const FT_GlyphSlot glyph = m_face->glyph;
            const FT_Bitmap& bitmap = glyph->bitmap;
            if (bitmap.pixel_mode != FT_PIXEL_MODE_GRAY) return;

            const int toX = lineLeft + (int)((x - left + 32) / 64) + glyph->bitmap_left;
            const int toY = baseline - glyph->bitmap_top;
            for (int row = 0; row < (int)bitmap.rows; ++row)
                for (int column = 0; column < (int)bitmap.width; ++column)
                {
                    const int px = toX + column, py = toY + row;
                    if (px < 0 || px >= image.width || py < 0 || py >= image.height) continue;
                    uint8_t& pixel = image.pixels[(size_t)py * image.width + px];
                    pixel = (std::max)(pixel, bitmap.buffer[(ptrdiff_t)row * bitmap.pitch + column]);
                }
        });
        baseline += lineHeight();
    }
    return image;
}
