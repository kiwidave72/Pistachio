#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include <glad/glad.h>

#include "StartupSplash.h"

#include "adapters/ui/IconsFontAwesome5.h"

#include <imgui.h>
#include <imgui_internal.h>
#include <stb_image.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>

#ifndef PISTACHIO_VERSION
#define PISTACHIO_VERSION ""
#endif

namespace
{
    // Relative to the working directory, like the icon fonts. Any image with
    // this shape works; the top and bottom are cropped in a small window.
    constexpr const char* k_bannerPath = "Assets/Images/splash.png";
    constexpr float k_bannerAspect = 1240.0f / 560.0f;

    constexpr float k_width = 620.0f;
    constexpr float k_minBannerHeight = 110.0f;
    constexpr float k_margin = 12.0f;      // to the edges of the workspace area
    constexpr float k_padding = 24.0f;
    constexpr float k_rounding = 8.0f;
    constexpr float k_rowHeight = 24.0f;
    constexpr float k_closeSize = 26.0f;

    // Top right corner of the app, holding ImGuiHost's minimize, maximize and
    // close buttons.
    const ImVec2 k_windowButtons(96.0f, 44.0f);

    constexpr ImU32 k_panelColor = IM_COL32(38, 41, 39, 255);
    constexpr ImU32 k_dimColor = IM_COL32(0, 0, 0, 120);
    constexpr ImU32 k_borderColor = IM_COL32(12, 14, 13, 255);
    constexpr ImU32 k_errorColor = IM_COL32(240, 130, 110, 255);
    constexpr ImU32 k_rowHoverColor = IM_COL32(120, 170, 90, 70);

    // Icon plus label, with no frame until hovered.
    bool listRow(const char* id, const char* icon, const std::string& label, float width, bool enabled)
    {
        if (!enabled) ImGui::BeginDisabled();

        const ImVec2 pos = ImGui::GetCursorScreenPos();
        const bool clicked = ImGui::InvisibleButton(id, ImVec2(width, k_rowHeight));

        ImDrawList* dl = ImGui::GetWindowDrawList();
        if (enabled && ImGui::IsItemHovered())
            dl->AddRectFilled(pos, ImVec2(pos.x + width, pos.y + k_rowHeight), k_rowHoverColor, 4.0f);

        const ImU32 color = ImGui::GetColorU32(ImGuiCol_Text);
        const float textY = pos.y + (k_rowHeight - ImGui::GetFontSize()) * 0.5f;
        dl->AddText(ImVec2(pos.x + 6.0f, textY + 1.0f), color, icon);

        const ImVec2 textMin(pos.x + 30.0f, textY);
        const ImVec2 textMax(pos.x + width - 6.0f, pos.y + k_rowHeight);
        ImGui::RenderTextEllipsis(dl, textMin, textMax, textMax.x, textMax.x, label.c_str(), nullptr, nullptr);

        if (!enabled) ImGui::EndDisabled();
        return clicked;
    }

    bool closeButton()
    {
        const ImVec2 pos = ImGui::GetCursorScreenPos();
        const bool clicked = ImGui::InvisibleButton("##close", ImVec2(k_closeSize, k_closeSize));

        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 c(pos.x + k_closeSize * 0.5f, pos.y + k_closeSize * 0.5f);
        dl->AddRectFilled(pos, ImVec2(pos.x + k_closeSize, pos.y + k_closeSize),
            ImGui::IsItemHovered() ? IM_COL32(190, 60, 50, 255) : IM_COL32(0, 0, 0, 90), 4.0f);
        constexpr float r = 5.0f;
        dl->AddLine(ImVec2(c.x - r, c.y - r), ImVec2(c.x + r, c.y + r), IM_COL32_WHITE, 1.8f);
        dl->AddLine(ImVec2(c.x - r, c.y + r), ImVec2(c.x + r, c.y - r), IM_COL32_WHITE, 1.8f);
        return clicked;
    }
}

void StartupSplash::open(const std::string& libraryFolder)
{
    setFolder(libraryFolder);
    m_message.clear();
    m_open = true;
}

void StartupSplash::setFolder(const std::string& folder)
{
    std::snprintf(m_folder, sizeof(m_folder), "%s", folder.c_str());
}

void StartupSplash::loadBanner()
{
    if (m_bannerTried) return;
    m_bannerTried = true;

#ifdef _WIN32
    // GLAD is a static library, so this DLL has its own function pointers.
    auto loader = [](const char* name) -> void*
        {
            void* p = (void*)wglGetProcAddress(name);
            if (!p)
            {
                static HMODULE gl32 = LoadLibraryA("opengl32.dll");
                if (gl32) p = (void*)GetProcAddress(gl32, name);
            }
            return p;
        };
    if (!gladLoadGLLoader((GLADloadproc)loader))
    {
        printf("[StartupSplash] gladLoadGLLoader failed\n");
        return;
    }
#endif

    int w = 0, h = 0, channels = 0;
    stbi_set_flip_vertically_on_load(false);
    unsigned char* pixels = stbi_load(k_bannerPath, &w, &h, &channels, 4);
    if (!pixels)
    {
        printf("[StartupSplash] could not load %s\n", k_bannerPath);
        return;
    }

    glGenTextures(1, &m_bannerTexture);
    glBindTexture(GL_TEXTURE_2D, m_bannerTexture);
    // The image is twice the panel's width, hence the mipmaps.
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    glGenerateMipmap(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, 0);
    stbi_image_free(pixels);
}

void StartupSplash::drawBanner(float width, float height)
{
    loadBanner();

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 min = ImGui::GetCursorScreenPos();
    const ImVec2 max(min.x + width, min.y + height);

    if (m_bannerTexture)
    {
        const float visible = std::min(1.0f, height * k_bannerAspect / width);
        const float top = (1.0f - visible) * 0.5f;
        dl->AddImageRounded((ImTextureID)(intptr_t)m_bannerTexture, min, max,
            ImVec2(0.0f, top), ImVec2(1.0f, 1.0f - top), IM_COL32_WHITE,
            k_rounding, ImDrawFlags_RoundCornersTop);
    }
    else
    {
        dl->AddRectFilled(min, max, IM_COL32(30, 70, 48, 255), k_rounding, ImDrawFlags_RoundCornersTop);
        dl->AddText(ImGui::GetFont(), 40.0f,
            ImVec2(min.x + k_padding, min.y + height * 0.5f - 20.0f), IM_COL32(240, 244, 226, 255), "Pistachio");
    }

    const ImVec2 versionSize = ImGui::CalcTextSize(PISTACHIO_VERSION);
    dl->AddText(ImVec2(max.x - versionSize.x - k_closeSize - 16.0f, min.y + 8.0f + (k_closeSize - versionSize.y) * 0.5f), IM_COL32(240, 244, 226, 220), PISTACHIO_VERSION);

    ImGui::Dummy(ImVec2(width, height));
}

void StartupSplash::render(const State& state, const Actions& actions)
{
    if (!m_open) return;

    // Centred between the title bar and the status bar.
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImVec2 areaPos = vp->Pos;
    ImVec2 areaSize = vp->Size;
    if (const ImGuiWindow* dock = ImGui::FindWindowByName("DockSpaceWindow"))
    {
        areaPos = dock->Pos;
        areaSize = dock->Size;
    }

    static const std::vector<std::string> k_none;
    const std::vector<std::string>& recent = state.recentPaths ? *state.recentPaths : k_none;

    const float lineHeight = ImGui::GetTextLineHeight();
    const float frameHeight = lineHeight + 12.0f;
    // Heading, folder field and status line, then heading and the lists.
    const float bodyHeight = k_padding * 2.0f + 18.0f
        + (lineHeight + 8.0f) + frameHeight + (6.0f + lineHeight)
        + (lineHeight + 6.0f) + k_rowHeight * (float)k_maxRecentShown
        + (6.0f + lineHeight);
    const float width = std::min(k_width, areaSize.x - k_margin * 2.0f);
    const float bannerHeight = std::clamp(
        areaSize.y - k_margin * 2.0f - bodyHeight, k_minBannerHeight, width / k_bannerAspect);

    const ImVec2 panelSize(width, bannerHeight + bodyHeight);
    const ImVec2 panelMin(
        std::floor(areaPos.x + (areaSize.x - panelSize.x) * 0.5f),
        std::floor(areaPos.y + std::max(0.0f, (areaSize.y - panelSize.y) * 0.5f)));
    const ImVec2 panelMax(panelMin.x + panelSize.x, panelMin.y + panelSize.y);

    // A dimmed window over the whole app keeps the mouse away from everything
    // behind. Not an ImGui popup: those close whenever another window, such as
    // the task progress one, appears.
    ImGui::SetNextWindowPos(vp->Pos);
    ImGui::SetNextWindowSize(vp->Size);
    ImGui::SetNextWindowViewport(vp->ID);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, k_rounding);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, k_dimColor);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, k_panelColor);
    ImGui::PushStyleColor(ImGuiCol_Border, k_borderColor);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, IM_COL32(24, 26, 25, 255));
    ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(72, 78, 74, 255));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, IM_COL32(96, 130, 76, 255));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, IM_COL32(82, 114, 64, 255));

    constexpr ImGuiWindowFlags k_flags =
        ImGuiWindowFlags_NoDecoration |
        ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoDocking |
        ImGuiWindowFlags_NoSavedSettings;

    // Filled in while drawing, run at the end.
    std::function<void()> action;

    ImGui::Begin("##StartupSplash", nullptr, k_flags);
    ImGui::PopStyleVar(2);   // window padding and border, tooltips need their own
    ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
    // The app itself can still be minimized and closed.
    ImGui::SetWindowHitTestHole(ImGui::GetCurrentWindow(),
        ImVec2(vp->Pos.x + vp->Size.x - k_windowButtons.x, vp->Pos.y), k_windowButtons);
    // Keeps the keyboard here too, windows that appear take the focus. Not
    // during a click on the minimize or close button, it would cancel it.
    if (!ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && !ImGui::IsAnyItemActive())
        ImGui::SetWindowFocus();

    // Shadow
    for (int i = 6; i > 0; --i)
        ImGui::GetWindowDrawList()->AddRectFilled(
            ImVec2(panelMin.x - i * 2.0f, panelMin.y - i * 2.0f + 4.0f),
            ImVec2(panelMax.x + i * 2.0f, panelMax.y + i * 2.0f + 4.0f),
            IM_COL32(0, 0, 0, 22), k_rounding + i * 2.0f);

    ImGui::SetCursorScreenPos(panelMin);
    ImGui::BeginChild("##panel", panelSize, false,
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8.0f, 6.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 4.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.0f, 0.0f));

    drawBanner(width, bannerHeight);

    ImGui::SetCursorScreenPos(ImVec2(panelMax.x - k_closeSize - 8.0f, panelMin.y + 8.0f));
    if (closeButton())
        action = [this]() { close(); };

    const float left = panelMin.x + k_padding;
    const float contentWidth = width - k_padding * 2.0f;
    float y = panelMin.y + bannerHeight + k_padding;

    // ---- Setup ----
    ImGui::SetCursorScreenPos(ImVec2(left, y));
    ImGui::TextDisabled("Setup");
    y += lineHeight + 8.0f;

    ImGui::SetCursorScreenPos(ImVec2(left, y + 6.0f));
    ImGui::TextUnformatted("STL folder");

    constexpr float k_labelWidth = 84.0f;
    constexpr float k_browseWidth = 76.0f;
    constexpr float k_scanWidth = 64.0f;
    ImGui::SetCursorScreenPos(ImVec2(left + k_labelWidth, y));
    if (state.scanning) ImGui::BeginDisabled();
    ImGui::SetNextItemWidth(contentWidth - k_labelWidth - k_browseWidth - k_scanWidth - 16.0f);
    const bool entered = ImGui::InputText("##folder", m_folder, sizeof(m_folder), ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::SameLine();
    if (ImGui::Button("Browse...", ImVec2(k_browseWidth, 0.0f)))
        action = [this, &actions]()
        {
            if (const auto folder = actions.browseFolder())
            {
                setFolder(*folder);
                actions.scanFolder(m_folder);
            }
        };
    ImGui::SameLine();
    if (ImGui::Button("Scan", ImVec2(k_scanWidth, 0.0f)) || entered)
        action = [this, &actions]() { actions.scanFolder(m_folder); };
    if (state.scanning) ImGui::EndDisabled();
    y += frameHeight + 6.0f;

    ImGui::SetCursorScreenPos(ImVec2(left + k_labelWidth, y));
    ImGui::PushStyleColor(ImGuiCol_Text,
        state.libraryFailed ? k_errorColor : ImGui::GetColorU32(ImGuiCol_TextDisabled));
    ImGui::TextUnformatted(state.libraryStatus.c_str());
    ImGui::PopStyleColor();
    y += lineHeight + 18.0f;

    // ---- Workspaces ----
    // Not until the library is there: a workspace's parts come from it.
    const bool canOpen = !state.scanning;
    const float columnWidth = (contentWidth - k_padding) * 0.5f;
    const float right = left + columnWidth + k_padding;

    ImGui::SetCursorScreenPos(ImVec2(left, y));
    ImGui::TextDisabled("Workspace");
    ImGui::SetCursorScreenPos(ImVec2(right, y));
    ImGui::TextDisabled("Recent Files");
    y += lineHeight + 6.0f;

    ImGui::SetCursorScreenPos(ImVec2(left - 6.0f, y));
    if (listRow("##new", ICON_FA_FILE, "New", columnWidth, canOpen))
        action = [this, &actions]() { if (actions.newWorkspace()) close(); };
    ImGui::SetCursorScreenPos(ImVec2(left - 6.0f, y + k_rowHeight));
    if (listRow("##open", ICON_FA_FOLDER_OPEN, "Open...", columnWidth, canOpen))
        action = [this, &actions]() { if (actions.openWorkspace()) close(); };

    if (recent.empty())
    {
        ImGui::SetCursorScreenPos(ImVec2(right, y + (k_rowHeight - lineHeight) * 0.5f));
        ImGui::TextDisabled("No recent files");
    }
    for (std::size_t i = 0; i < recent.size() && i < k_maxRecentShown; ++i)
    {
        const std::string& path = recent[i];
        ImGui::PushID((int)i);
        ImGui::SetCursorScreenPos(ImVec2(right - 6.0f, y + k_rowHeight * (float)i));
        if (listRow("##recent", ICON_FA_FILE_ALT, std::filesystem::u8path(path).filename().u8string(), columnWidth + 6.0f, canOpen))
            action = [this, &actions, path]() { if (actions.openRecent(path)) close(); };
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", path.c_str());
        ImGui::PopID();
    }
    y += k_rowHeight * (float)k_maxRecentShown + 6.0f;

    if (!m_message.empty())
    {
        ImGui::SetCursorScreenPos(ImVec2(left, y));
        ImGui::PushStyleColor(ImGuiCol_Text, k_errorColor);
        ImGui::TextUnformatted(m_message.c_str());
        ImGui::PopStyleColor();
    }

    ImGui::PopStyleVar(3);
    ImGui::EndChild();
    ImGui::GetWindowDrawList()->AddRect(panelMin, panelMax, k_borderColor, k_rounding);
    ImGui::End();
    ImGui::PopStyleColor(7);
    ImGui::PopStyleVar();

    if (action)
    {
        m_message.clear();
        action();
    }
}
