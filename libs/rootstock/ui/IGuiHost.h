#pragma once

// Narrow host-facing UI interface.
//
// Intent:
// - Host owns the window + ImGui context/backends.
// - UI adapter/plugin may supply GPU texture handles for window chrome icons.
// - Keep this interface free of Walnut types so it can be used across hot-loaded modules.

#include <imgui.h>

struct IGuiHost
{
    virtual ~IGuiHost() = default;

    virtual void* nativeWindowHandle() const = 0;

    virtual void setWindowControlIcons(
        ImTextureID minimize,
        ImTextureID maximize,
        ImTextureID restore,
        ImTextureID close,
        ImVec2 size
    ) = 0;

    // Whether a window is open, kept in imgui.ini next to its position and size.
    // The host stores only the title and the state, so nothing here points into a
    // plugin that has been unloaded. Use the title passed to ImGui::Begin().
    // Read the state in onLoad, and report it every frame.
    virtual bool wasWindowOpen(const char* title, bool fallback) const = 0;
    virtual void rememberWindowOpen(const char* title, bool open) = 0;
};
