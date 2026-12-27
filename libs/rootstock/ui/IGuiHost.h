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
    // Read the state in onLoad, and report it when it changes.
    virtual bool wasWindowOpen(const char* title, bool fallback) const = 0;
    virtual void rememberWindowOpen(const char* title, bool open) = 0;

    // The name of the open document as UTF-8, shown after the program's name in
    // the title bar and the taskbar. Empty if there is none. Cheap enough to call
    // every frame, but only on the main thread.
    virtual void setDocumentName(const char* name) = 0;

    // The area below the ribbon, for ImGui::SetNextWindowDockID(). Lets a window
    // without a title bar fill it, which nobody could dock by hand.
    virtual ImGuiID mainDockspaceId() const = 0;
};
