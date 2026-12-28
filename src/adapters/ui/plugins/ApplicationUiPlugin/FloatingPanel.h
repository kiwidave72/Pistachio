#pragma once

#include "rootstock/ui/IGuiHost.h"

#include <imgui.h>

#include <string>

// A panel that floats over the left side of the 3D view, which shows through
// it. It has a title, a close button, and a right edge that can be dragged.
// The host remembers whether it was open.
class FloatingPanel
{
public:
    // name is the one in imgui.ini. closeTip says how to get the panel back.
    FloatingPanel(IGuiHost& host, const char* name, const char* closeTip, float width, bool openAtFirst)
        : m_host(host), m_name(name), m_closeTip(closeTip), m_width(width)
        , m_open(host.wasWindowOpen(name, openAtFirst)) {}

    bool isOpen() const { return m_open; }
    void setOpen(bool open);

    // How much of the left side of the space it takes up, 0 if it is not shown.
    // It gets no wider than maxWidth.
    float coveredWidth(float maxWidth, float height) const;

    // Returns false if the panel is not shown. Otherwise draws what is around
    // the contents, in the current window and on top of what that draws, and
    // needs a call to end().
    bool begin(ImVec2 topLeft, float maxWidth, float height, const std::string& title);
    void end();

private:
    void renderWidthHandle();

    IGuiHost& m_host;
    const char* m_name;
    const char* m_closeTip;
    float m_width;
    bool m_open;

    // Only valid between begin() and end().
    ImVec2 m_topLeft{};
    ImVec2 m_size{};
    float m_maxWidth = 0.0f;
};
