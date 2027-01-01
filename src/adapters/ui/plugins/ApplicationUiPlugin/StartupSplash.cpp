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
    // this shape works; the top and bottom are cropped in a small window.
    constexpr const char* k_bannerPath = "Assets/Images/splash.png";
    constexpr float k_bannerAspect = 1240.0f / 560.0f;

    constexpr float k_width = 780.0f;
    constexpr float k_minBannerHeight = 110.0f;
    constexpr float k_repositoriesHeight = 420.0f;
    constexpr float k_margin = 12.0f;      // to the edges of the workspace area
    constexpr float k_padding = 24.0f;
    constexpr float k_rowHeight = 24.0f;
    constexpr float k_closeSize = 26.0f;
    constexpr float k_tabsHeight = 32.0f;

    constexpr ImU32 k_errorColor = IM_COL32(240, 130, 110, 255);
    constexpr ImU32 k_tabLineColor = IM_COL32(150, 200, 110, 255);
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

        const ImVec2 textMin(pos.x + 34.0f, textY);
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
            ModalPanel::k_rounding, ImDrawFlags_RoundCornersTop);
    }
    else
    {
        dl->AddRectFilled(min, max, IM_COL32(30, 70, 48, 255), ModalPanel::k_rounding, ImDrawFlags_RoundCornersTop);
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

    const ImVec2 areaSize = ModalPanel::area().size;
    const float lineHeight = ImGui::GetTextLineHeight();
    // Tabs, folder field and status line, then heading and the lists.
    const float workspacesHeight = (lineHeight + 12.0f) + (6.0f + lineHeight) + 18.0f
        + (lineHeight + 6.0f) + k_rowHeight * (float)k_maxRecentShown
        + (6.0f + lineHeight);
    const float aroundTab = k_tabsHeight + k_padding * 2.0f;
    const float width = std::min(k_width, areaSize.x - k_margin * 2.0f);
    const float fullBanner = std::clamp(
        areaSize.y - k_margin * 2.0f - aroundTab - workspacesHeight, k_minBannerHeight, width / k_bannerAspect);

    // The same size for both tabs. The repositories need more of it, and in a
    // small window only the top of the banner is left.
    const ImVec2 panelSize(width, fullBanner + aroundTab + workspacesHeight);
    const float bannerHeight = m_tab == Tab::Workspaces ? fullBanner
        : std::clamp(panelSize.y - aroundTab - k_repositoriesHeight, k_closeSize + 16.0f, k_minBannerHeight);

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
    if (shownTab == Tab::Repositories)
        actions.drawRepositories(tabMin, ImVec2(contentWidth, panelMax.y - k_padding - tabMin.y));
    else if (auto clicked = drawWorkspaces(state, actions, tabMin, contentWidth))
        action = std::move(clicked);

    panel.end();

    if (action)
    {
        m_message.clear();
        action();
    }
}

std::function<void()> StartupSplash::drawWorkspaces(const State& state, const Actions& actions, ImVec2 topLeft, float contentWidth)
{
    std::function<void()> action;

    static const std::vector<std::string> k_none;
    const std::vector<std::string>& recent = state.recentPaths ? *state.recentPaths : k_none;
    const float lineHeight = ImGui::GetTextLineHeight();
    const float frameHeight = lineHeight + 12.0f;
    const float left = topLeft.x;
    float y = topLeft.y;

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

    const std::string& message = m_message.empty() ? state.gitProblem : m_message;
    if (!message.empty())
    {
        ImGui::SetCursorScreenPos(ImVec2(left, y));
        ImGui::PushStyleColor(ImGuiCol_Text, k_errorColor);
        ImGui::TextUnformatted(message.c_str());
        ImGui::PopStyleColor();
    }

    return action;
}
