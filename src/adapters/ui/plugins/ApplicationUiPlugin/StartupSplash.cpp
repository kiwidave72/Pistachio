#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include <glad/glad.h>

#include "StartupSplash.h"

#include "ModalPanel.h"
#include "adapters/ui/IconsFontAwesome5.h"

#include <imgui.h>
#include <imgui_internal.h>
#include <stb_image.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <utility>

#ifndef PISTACHIO_VERSION
#define PISTACHIO_VERSION ""
#endif

namespace
{
    // Relative to the working directory, like the icon fonts. Any image with
    // this shape works, if what matters is in the middle half of its height:
    // the top and bottom are cropped.
    constexpr const char* k_bannerPath = "Assets/Images/splash.png";
    constexpr float k_bannerAspect = 1240.0f / 560.0f;
    constexpr float k_bannerVisible = 0.52f;   // part of its height, at least
    constexpr ImU32 k_bannerColor = IM_COL32(37, 62, 52, 255);   // next to it, in a wide window

    constexpr float k_minBannerHeight = 72.0f;
    constexpr float k_maxBannerHeight = 300.0f;
    constexpr float k_minTabHeight = 420.0f;   // the banner gets smaller before the tab does
    constexpr float k_margin = 12.0f;          // to the edges of the workspace area
    constexpr float k_padding = 24.0f;
    constexpr float k_closeSize = 26.0f;
    constexpr float k_tabsHeight = 32.0f;
    constexpr float k_cardHeight = 48.0f;
    constexpr float k_cardGap = 6.0f;

    constexpr ImU32 k_errorColor = IM_COL32(240, 130, 110, 255);
    constexpr ImU32 k_tabLineColor = IM_COL32(150, 200, 110, 255);
    constexpr ImU32 k_cardColor = IM_COL32(50, 54, 51, 255);
    constexpr ImU32 k_cardHoverColor = IM_COL32(66, 86, 58, 255);

    // A wide button with an icon, a title and a dimmed line under it.
    bool card(const char* id, const char* icon, const std::string& title, const std::string& detail, float width, bool enabled)
    {
        if (!enabled) ImGui::BeginDisabled();

        const ImVec2 min = ImGui::GetCursorScreenPos();
        const ImVec2 max(min.x + width, min.y + k_cardHeight);
        const bool clicked = ImGui::InvisibleButton(id, ImVec2(width, k_cardHeight));

        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(min, max, enabled && ImGui::IsItemHovered() ? k_cardHoverColor : k_cardColor, 6.0f);

        const float lineHeight = ImGui::GetFontSize();
        const ImU32 color = ImGui::GetColorU32(ImGuiCol_Text);
        dl->AddText(ImVec2(min.x + 16.0f, min.y + (k_cardHeight - lineHeight) * 0.5f + 1.0f), color, icon);

        const auto line = [&](float y, const std::string& text)
            {
                const ImVec2 textMax(max.x - 12.0f, y + lineHeight + 4.0f);
                ImGui::RenderTextEllipsis(dl, ImVec2(min.x + 50.0f, y), textMax, textMax.x, textMax.x, text.c_str(), nullptr, nullptr);
            };
        const float top = min.y + (k_cardHeight - lineHeight * 2.0f - 2.0f) * 0.5f;
        line(top, title);
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        line(top + lineHeight + 2.0f, detail);
        ImGui::PopStyleColor();

        if (!enabled) ImGui::EndDisabled();
        return clicked;
    }

    // Returns where what is under it starts.
    float heading(const char* text, ImVec2 pos)
    {
        ImGui::SetCursorScreenPos(pos);
        ImGui::TextDisabled("%s", text);
        return pos.y + ImGui::GetTextLineHeight() + 8.0f;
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

void StartupSplash::open(const std::string& libraryFolder, Tab tab)
{
    m_tab = tab;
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
    // Often drawn smaller than it is, hence the mipmaps.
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

    dl->AddRectFilled(min, max, k_bannerColor, ModalPanel::k_rounding, ImDrawFlags_RoundCornersTop);
    if (m_bannerTexture)
    {
        // As wide as the panel, or as far as the height allows. Then it fades out.
        const float imageWidth = std::min(width, std::floor(height * k_bannerAspect / k_bannerVisible));
        const ImVec2 imageMax(min.x + imageWidth, max.y);
        const bool isCut = imageWidth < width;
        const float visible = std::min(1.0f, height * k_bannerAspect / imageWidth);
        const float top = (1.0f - visible) * 0.5f;
        dl->AddImageRounded((ImTextureID)(intptr_t)m_bannerTexture, min, imageMax,
            ImVec2(0.0f, top), ImVec2(1.0f, 1.0f - top), IM_COL32_WHITE, ModalPanel::k_rounding,
            isCut ? ImDrawFlags_RoundCornersTopLeft : ImDrawFlags_RoundCornersTop);
        if (isCut)
        {
            constexpr ImU32 k_clear = k_bannerColor & ~IM_COL32_A_MASK;
            dl->AddRectFilledMultiColor(ImVec2(imageMax.x - imageWidth * 0.11f, min.y), imageMax,
                k_clear, k_bannerColor, k_bannerColor, k_clear);
        }
    }
    else
    {
        dl->AddText(ImGui::GetFont(), 40.0f,
            ImVec2(min.x + k_padding, min.y + height * 0.5f - 20.0f), IM_COL32(240, 244, 226, 255), "Pistachio");
    }

    const ImVec2 versionSize = ImGui::CalcTextSize(PISTACHIO_VERSION);
    dl->AddText(ImVec2(max.x - versionSize.x - k_closeSize - 16.0f, min.y + 8.0f + (k_closeSize - versionSize.y) * 0.5f), IM_COL32(240, 244, 226, 220), PISTACHIO_VERSION);

    ImGui::Dummy(ImVec2(width, height));
}

// Two words that look like tabs. The selected one has a line under it.
void StartupSplash::drawTabs(const State& state)
{
    const auto tab = [&](Tab which, const std::string& label)
        {
            const ImVec2 pos = ImGui::GetCursorScreenPos();
            const ImVec2 size(ImGui::CalcTextSize(label.c_str()).x, k_tabsHeight);
            ImGui::PushID(static_cast<int>(which));
            if (ImGui::InvisibleButton("##tab", size)) m_tab = which;
            ImGui::PopID();

            const bool isSelected = m_tab == which;
            ImDrawList* dl = ImGui::GetWindowDrawList();
            dl->AddText(ImVec2(pos.x, pos.y + (size.y - ImGui::GetFontSize()) * 0.5f),
                ImGui::GetColorU32(isSelected || ImGui::IsItemHovered() ? ImGuiCol_Text : ImGuiCol_TextDisabled), label.c_str());
            if (isSelected)
                dl->AddRectFilled(ImVec2(pos.x, pos.y + size.y - 3.0f), ImVec2(pos.x + size.x, pos.y + size.y), k_tabLineColor);
            ImGui::SameLine(0.0f, k_padding);
        };
    tab(Tab::Workspaces, "Workspaces");
    tab(Tab::Repositories, state.newCommits > 0 ? "Repositories (" + std::to_string(state.newCommits) + " new)" : "Repositories");
}

void StartupSplash::render(const State& state, const Actions& actions)
{
    if (!m_open) return;

    // As big as fits, and the same for both tabs.
    const ImVec2 areaSize = ModalPanel::area().size;
    const ImVec2 panelSize(std::floor(areaSize.x - k_margin * 2.0f), std::floor(areaSize.y - k_margin * 2.0f));
    const float width = panelSize.x;
    const float aroundTab = k_tabsHeight + k_padding * 2.0f;
    const float bannerHeight = std::floor(std::clamp(
        std::min(panelSize.y * 0.28f, panelSize.y - aroundTab - k_minTabHeight), k_minBannerHeight, k_maxBannerHeight));

    // Filled in while drawing, run at the end.
    std::function<void()> action;

    const ModalPanel panel("##StartupSplash", panelSize);
    const ImVec2 panelMin = panel.min();
    const ImVec2 panelMax = panel.max();

    drawBanner(width, bannerHeight);

    ImGui::SetCursorScreenPos(ImVec2(panelMax.x - k_closeSize - 8.0f, panelMin.y + 8.0f));
    if (closeButton())
        action = [this]() { close(); };

    const float left = panelMin.x + k_padding;
    const float contentWidth = width - k_padding * 2.0f;
    const Tab shownTab = m_tab;
    ImGui::SetCursorScreenPos(ImVec2(left, panelMin.y + bannerHeight + 4.0f));
    drawTabs(state);

    const ImVec2 tabMin(left, panelMin.y + bannerHeight + k_tabsHeight + k_padding);
    const ImVec2 tabSize(contentWidth, panelMax.y - k_padding - tabMin.y);
    if (shownTab == Tab::Repositories)
        actions.drawRepositories(tabMin, tabSize);
    else if (auto clicked = drawWorkspaces(state, actions, tabMin, tabSize))
        action = std::move(clicked);

    panel.end();

    if (action)
    {
        m_message.clear();
        action();
    }
}

// New, open and the STL folder on the left, the recent files on the right.
std::function<void()> StartupSplash::drawWorkspaces(const State& state, const Actions& actions, ImVec2 topLeft, ImVec2 size)
{
    std::function<void()> action;

    constexpr float k_columnGap = 40.0f;
    const float leftWidth = std::floor(std::clamp(size.x * 0.34f, 260.0f, 520.0f));
    const float right = topLeft.x + leftWidth + k_columnGap;
    const float rightWidth = size.x - leftWidth - k_columnGap;
    const float lineHeight = ImGui::GetTextLineHeight();

    // Not until the library is there: a workspace's parts come from it.
    const bool canOpen = !state.scanning;

    // ---- Workspace ----
    float y = heading("Workspace", topLeft);
    ImGui::SetCursorScreenPos(ImVec2(topLeft.x, y));
    if (card("##new", ICON_FA_FILE, "New", "Start with an empty build plate", leftWidth, canOpen))
        action = [this, &actions]() { if (actions.newWorkspace()) close(); };
    y += k_cardHeight + k_cardGap;
    ImGui::SetCursorScreenPos(ImVec2(topLeft.x, y));
    if (card("##open", ICON_FA_FOLDER_OPEN, "Open...", "Choose a workspace file", leftWidth, canOpen))
        action = [this, &actions]() { if (actions.openWorkspace()) close(); };
    y += k_cardHeight + k_padding;

    // ---- STL folder ----
    y = heading("STL folder", ImVec2(topLeft.x, y));
    ImGui::SetCursorScreenPos(ImVec2(topLeft.x, y));
    if (state.scanning) ImGui::BeginDisabled();
    ImGui::SetNextItemWidth(leftWidth);
    const bool entered = ImGui::InputText("##folder", m_folder, sizeof(m_folder), ImGuiInputTextFlags_EnterReturnsTrue);
    y += ImGui::GetFrameHeight() + 8.0f;
    ImGui::SetCursorScreenPos(ImVec2(topLeft.x, y));
    const ImVec2 buttonSize((leftWidth - 8.0f) * 0.5f, 0.0f);
    if (ImGui::Button("Browse...", buttonSize))
        action = [this, &actions]()
        {
            if (const auto folder = actions.browseFolder())
            {
                setFolder(*folder);
                actions.scanFolder(m_folder);
            }
        };
    ImGui::SameLine(0.0f, 8.0f);
    if (ImGui::Button("Scan", buttonSize) || entered)
        action = [this, &actions]() { actions.scanFolder(m_folder); };
    if (state.scanning) ImGui::EndDisabled();
    y += ImGui::GetFrameHeight() + 8.0f;

    const auto wrapped = [&](const std::string& text, ImU32 color)
        {
            ImGui::SetCursorScreenPos(ImVec2(topLeft.x, y));
            ImGui::PushStyleColor(ImGuiCol_Text, color);
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + leftWidth);
            ImGui::TextUnformatted(text.c_str());
            ImGui::PopTextWrapPos();
            ImGui::PopStyleColor();
            y = ImGui::GetItemRectMax().y + 8.0f;
        };
    wrapped(state.libraryStatus, state.libraryFailed ? k_errorColor : ImGui::GetColorU32(ImGuiCol_TextDisabled));
    const std::string& message = m_message.empty() ? state.gitProblem : m_message;
    if (!message.empty()) wrapped(message, k_errorColor);

    // ---- Recent files ----
    // As many as fit.
    static const std::vector<std::string> k_none;
    const std::vector<std::string>& recent = state.recentPaths ? *state.recentPaths : k_none;
    y = heading("Recent files", ImVec2(right, topLeft.y));
    if (recent.empty())
    {
        ImGui::SetCursorScreenPos(ImVec2(right, y + (k_cardHeight - lineHeight) * 0.5f));
        ImGui::TextDisabled("Workspaces that you open or save appear here");
    }
    for (std::size_t i = 0; i < recent.size() && y + k_cardHeight <= topLeft.y + size.y; ++i)
    {
        const std::string& path = recent[i];
        const std::filesystem::path file = std::filesystem::u8path(path);
        ImGui::PushID((int)i);
        ImGui::SetCursorScreenPos(ImVec2(right, y));
        if (card("##recent", ICON_FA_FILE_ALT, file.filename().u8string(), file.parent_path().u8string(), rightWidth, canOpen))
            action = [this, &actions, path]() { if (actions.openRecent(path)) close(); };
        if (ImGui::IsItemHovered() && ImGui::CalcTextSize(path.c_str()).x > rightWidth - 62.0f)
            ImGui::SetTooltip("%s", path.c_str());
        ImGui::PopID();
        y += k_cardHeight + k_cardGap;
    }

    return action;
}
