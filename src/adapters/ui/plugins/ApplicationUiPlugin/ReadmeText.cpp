#include "ReadmeText.h"

#include <imgui.h>

#include <cctype>
#include <sstream>
#include <utility>

namespace {

    const ImVec4 k_headingColor(0.68f, 0.84f, 0.50f, 1.0f);

    void replaceAll(std::string& text, const std::string& from, const std::string& to)
    {
        for (size_t at = text.find(from); at != std::string::npos; at = text.find(from, at + to.size()))
            text.replace(at, from.size(), to);
    }

    // Can go over several lines, so this is done before anything else.
    void removeComments(std::string& text)
    {
        for (size_t start = text.find("<!--"); start != std::string::npos; start = text.find("<!--", start))
        {
            const size_t end = text.find("-->", start);
            text.erase(start, end == std::string::npos ? std::string::npos : end + 3 - start);
        }
    }

    std::string withoutTags(const std::string& line)
    {
        std::string result;
        for (size_t i = 0; i < line.size(); ++i)
        {
            const char next = i + 1 < line.size() ? line[i + 1] : ' ';
            const size_t end = line[i] == '<' && (next == '/' || std::isalpha(static_cast<unsigned char>(next))) ? line.find('>', i) : std::string::npos;
            if (end == std::string::npos) { result += line[i]; continue; }

            // <https://example.com> is an address, not a tag.
            const std::string inside = line.substr(i + 1, end - i - 1);
            if (inside.rfind("http", 0) == 0) result += inside;
            i = end;
        }
        return result;
    }

    // "[text](address)" -> "text", and pictures, which start with '!', go. From the
    // inside out, because a picture can be the text of a link.
    std::string withoutLinks(std::string line)
    {
        for (size_t middle = line.find("]("); middle != std::string::npos; middle = line.find("](", middle))
        {
            const size_t start = line.rfind('[', middle);
            const size_t end = line.find(')', middle);
            if (start == std::string::npos || end == std::string::npos) { ++middle; continue; }

            const bool isPicture = start > 0 && line[start - 1] == '!';
            const std::string text = isPicture ? std::string{} : line.substr(start + 1, middle - start - 1);
            const size_t from = isPicture ? start - 1 : start;
            line.replace(from, end + 1 - from, text);
            middle = from;
        }
        return line;
    }

}

void ReadmeText::set(const std::string& markdown)
{
    if (markdown == m_source) return;
    m_source = markdown;
    m_lines.clear();
    m_width = 0.0f;

    std::string source = markdown;
    removeComments(source);

    bool isCode = false;
    std::istringstream lines(source);
    for (std::string line; std::getline(lines, line);)
    {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        replaceAll(line, "\t", "    ");
        if (line.rfind("```", 0) == 0) { isCode = !isCode; continue; }

        bool isHeading = false;
        if (!isCode)
        {
            line = withoutLinks(withoutTags(line));
            if (const size_t text = line.find_first_not_of('#'); text != 0 && text != std::string::npos && line[text] == ' ')
            {
                isHeading = true;
                line = line.substr(text + 1);
            }
            for (const char* mark : { "**", "__", "`" }) replaceAll(line, mark, "");
            replaceAll(line, "&nbsp;", " ");
            replaceAll(line, "&lt;", "<");
            replaceAll(line, "&gt;", ">");
            replaceAll(line, "&amp;", "&");
        }
        if (line.find_first_not_of(" *") == std::string::npos) line.clear();

        // Pictures leave a lot of empty lines behind.
        if (line.empty() && (m_lines.empty() || m_lines.back().text.empty())) continue;
        m_lines.push_back({ std::move(line), isHeading });
    }
}

void ReadmeText::render()
{
    const float width = ImGui::GetContentRegionAvail().x;
    if (width != m_width)
    {
        m_width = width;
        for (Line& line : m_lines)
            line.height = line.text.empty() ? ImGui::GetTextLineHeight() * 0.6f
                : ImGui::CalcTextSize(line.text.c_str(), nullptr, false, width).y + 2.0f;
    }

    ImGui::PushTextWrapPos(0.0f);
    for (const Line& line : m_lines)
    {
        // Only what can be seen, because some are very long.
        const ImVec2 start = ImGui::GetCursorScreenPos();
        if (!line.text.empty() && ImGui::IsRectVisible(ImVec2(width, line.height)))
        {
            if (line.isHeading) ImGui::PushStyleColor(ImGuiCol_Text, k_headingColor);
            ImGui::TextUnformatted(line.text.c_str());
            if (line.isHeading) ImGui::PopStyleColor();
        }
        ImGui::SetCursorScreenPos(start);
        ImGui::Dummy(ImVec2(width, line.height));
    }
    ImGui::PopTextWrapPos();
}
