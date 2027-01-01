#pragma once

#include <string>
#include <vector>

// Shows the README of a repository as plain text: headings in a color, and
// without pictures, links and HTML.
class ReadmeText
{
public:
    // Does nothing if it is the text that is already there.
    void set(const std::string& markdown);

    // Takes the full width. Put it in a child window that scrolls.
    void render();

private:
    struct Line
    {
        std::string text;
        bool isHeading = false;
        float height = 0.0f;   // at m_width
    };

    std::string m_source;
    std::vector<Line> m_lines;
    float m_width = 0.0f;
};
