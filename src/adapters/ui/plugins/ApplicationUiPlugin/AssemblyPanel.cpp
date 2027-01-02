#include "adapters/ui/plugins/ApplicationUiPlugin/AssemblyPanel.h"

#include "adapters/ui/IconsFontAwesome5.h"

#include <imgui_internal.h>   // RenderTextEllipsis

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <utility>
#include <vector>

using ports::Assembly;
using ports::ComponentCombination;
using ports::ComponentMod;
using ports::MateConfidence;

namespace {

    const ImVec4 k_problemColor(1.0f, 0.55f, 0.45f, 1.0f);
    const ImVec4 k_doubtColor(1.0f, 0.78f, 0.35f, 1.0f);
    const ImVec4 k_keptColor(0.18f, 0.53f, 1.0f, 1.0f);

    constexpr float k_tileWidth = AssemblyPictures::k_width * 0.5f;
    constexpr float k_pictureHeight = AssemblyPictures::k_height * 0.5f;
    constexpr float k_tileGap = 10.0f;
    constexpr float k_rowTitleWidth = 124.0f;
    constexpr float k_minDetails = 230.0f, k_minView = 200.0f;
    // Seconds. Passing over a picture on the way to another does not show it.
    constexpr double k_pointDelay = 0.15;

    std::string stemOf(const std::string& path)
    {
        return std::filesystem::u8path(path).stem().u8string();
    }

    std::pair<const char*, ImVec4> confidenceText(MateConfidence confidence)
    {
        switch (confidence)
        {
        case MateConfidence::Certain: return { "certain", ImVec4(0.45f, 0.85f, 0.45f, 1.0f) };
        case MateConfidence::Likely: return { "likely", ImVec4(0.65f, 0.80f, 0.40f, 1.0f) };
        default: return { "possible", k_doubtColor };
        }
    }

    void tip(const char* text)
    {
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", text);
    }

    void section(const char* title)
    {
        ImGui::Spacing();
        ImGui::TextDisabled("%s", title);
        ImGui::Separator();
    }

    // The name of a part from a file is not a format.
    void wrapped(const std::string& text)
    {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextUnformatted(text.c_str());
        ImGui::PopTextWrapPos();
    }

    void wrappedDisabled(const std::string& text)
    {
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        wrapped(text);
        ImGui::PopStyleColor();
    }

    void colored(const ImVec4& color, const std::string& text)
    {
        ImGui::PushStyleColor(ImGuiCol_Text, color);
        wrapped(text);
        ImGui::PopStyleColor();
    }

    // A whole printer is most likely called assembly, but so are toolheads.
    bool looksLikePrinter(const std::string& path)
    {
        std::string name = stemOf(path);
        for (char& c : name) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        const auto has = [&](const char* word) { return name.find(word) != std::string::npos; };
        return (has("assembly") || has("printer")) && !has("head");
    }

    void colorSquare(const glm::vec3& color)
    {
        const float size = ImGui::GetFontSize() * 0.7f;
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const float top = at.y + (ImGui::GetTextLineHeight() - size) * 0.5f;
        ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(at.x, top), ImVec2(at.x + size, top + size),
            ImGui::GetColorU32(ImVec4(color.r, color.g, color.b, 1.0f)), 2.0f);
        ImGui::Dummy(ImVec2(size, ImGui::GetTextLineHeight()));
        ImGui::SameLine();
    }

}

float AssemblyPanel::detailsHeight(float height) const
{
    const Assembly& assembly = m_ctx.assembly()->assembly();
    if (assembly.files.empty() || height < k_minDetails + k_minView) return 0.0f;
    return std::max(k_minDetails, height * 0.45f);
}

void AssemblyPanel::render(ImVec2 topLeft, float maxWidth, float height, ImVec2 detailsTopLeft, ImVec2 detailsSize)
{
    const Assembly& assembly = m_ctx.assembly()->assembly();
    if (m_foundVersion != assembly.foundVersion)
    {
        // The numbers mean something else.
        m_foundVersion = assembly.foundVersion;
        m_lastMod = -1;
        m_pointed.reset();
        m_takenOff.reset();
    }
    m_hovered.reset();
    if (m_panel.begin(topLeft, maxWidth, height, "Assembly"))
    {
        ImGui::Separator();
        if (assembly.printer.empty() || m_isChoosing)
        {
            ImGui::BeginChild("##contents");
            renderFile(assembly);
            if (!assembly.problem.empty()) colored(k_problemColor, assembly.problem);
            renderChoosePrinter(assembly);
            ImGui::EndChild();
        }
        else
        {
            renderPrinter(assembly);
            if (!assembly.problem.empty()) colored(k_problemColor, assembly.problem);
            renderWork(assembly);
            ImGui::Separator();
            ImGui::BeginChild("##contents");
            if (assembly.hasFound) renderRows(assembly);
            renderSources(assembly);
            if (assembly.hasFound) renderOthers(assembly);
            ImGui::EndChild();
        }
        m_panel.end();
        followPointer();
        if (detailsSize.y > 0.0f) renderDetails(assembly, detailsTopLeft, detailsSize);
        m_pictures.update(*m_ctx.assembly());
    }
    else followPointer();
}

// The JSON file that the assembly is saved in.
void AssemblyPanel::renderFile(const Assembly& assembly)
{
    if (ImGui::SmallButton("Open..."))
    {
        m_actions.openAssemblyDialog();
        m_isChoosing = false;
    }
    tip("Open an assembly that was saved");
    if (!assembly.files.empty())
    {
        ImGui::SameLine();
        if (ImGui::SmallButton(assembly.savedFile.empty() ? "Save..." : "Save")) m_actions.saveAssembly(false);
        tip(assembly.savedFile.empty() ? "Save this printer, its toolhead and its mods in a file" : assembly.savedFile.c_str());
        if (!assembly.savedFile.empty())
        {
            ImGui::SameLine();
            if (ImGui::SmallButton("Save as...")) m_actions.saveAssembly(true);
        }
    }
    if (!assembly.savedFile.empty())
    {
        ImGui::SameLine();
        ImGui::TextDisabled("%s", std::filesystem::u8path(assembly.savedFile).filename().u8string().c_str());
        tip(assembly.savedFile.c_str());
    }
}

void AssemblyPanel::renderChoosePrinter(const Assembly& assembly)
{
    renderWork(assembly);
    wrapped("Choose the CAD file of your printer. It is a STEP file, or a ZIP file with one in it.");
    ImGui::Spacing();
    if (ImGui::Button(ICON_FA_FOLDER_OPEN "  Browse..."))
    {
        if (const auto path = m_actions.browsePrinter())
        {
            m_ctx.assembly()->openPrinter(*path);
            m_isChoosing = false;
        }
    }
    if (m_isChoosing)
    {
        ImGui::SameLine();
        if (ImGui::Button("Cancel")) m_isChoosing = false;
    }

    ImGui::Spacing();
    section("In your library");
    if (!assembly.hasLibraryFiles) return;
    if (assembly.libraryFiles.empty())
    {
        wrapped("There are no STEP, STL or 3MF files in your repositories and folders.");
        if (ImGui::Button("Repositories...")) m_openRepositories();
        return;
    }
    std::vector<std::string> files = assembly.libraryFiles;
    std::stable_partition(files.begin(), files.end(), looksLikePrinter);
    for (const std::string& path : files)
    {
        ImGui::PushID(path.c_str());
        if (ImGui::Selectable("##file"))
        {
            m_ctx.assembly()->openPrinter(path);
            m_isChoosing = false;
        }
        tip(path.c_str());
        ImGui::SameLine(0.0f, 0.0f);
        ImGui::TextUnformatted(stemOf(path).c_str());
        const std::string source = m_ctx.assembly()->sourceName(path);
        ImGui::SameLine();
        ImGui::TextDisabled("%s", source.c_str());
        ImGui::PopID();
    }
}

void AssemblyPanel::renderPrinter(const Assembly& assembly)
{
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(stemOf(assembly.printer).c_str());
    tip(assembly.printer.c_str());
    ImGui::SameLine();
    if (ImGui::SmallButton("Change...")) m_isChoosing = true;
    tip("Choose another printer");
    ImGui::SameLine(0.0f, 24.0f);
    renderFile(assembly);
    // One line for all of these, or else the pictures would move under the pointer.
    const std::string file = stemOf(assembly.workFile);
    if (assembly.work == Assembly::Work::LoadingToolhead) ImGui::TextDisabled("Reading %s...", file.c_str());
    else if (assembly.work == Assembly::Work::ReadingForPicture) ImGui::TextDisabled("Making a picture of %s...", file.c_str());
    else if (assembly.hasFound) ImGui::TextDisabled("Point at a picture to see it on the printer. Click to keep it, and again to take it off.");
}

// Which repositories to look for toolheads in.
void AssemblyPanel::renderSources(const Assembly& assembly)
{
    if (assembly.sources.empty()) return;
    const auto included = std::count_if(assembly.sources.begin(), assembly.sources.end(), [](const auto& source) { return source.isIncluded; });
    ImGui::SetNextItemOpen(!assembly.hasFound, ImGuiCond_Once);
    if (!ImGui::TreeNode("##sources", "Look in (%d of %d)", (int)included, (int)assembly.sources.size())) return;

    std::string changed;
    for (const auto& source : assembly.sources)
    {
        ImGui::PushID(source.id.c_str());
        bool isIncluded = source.isIncluded;
        if (ImGui::Checkbox(source.name.c_str(), &isIncluded)) changed = source.id;
        tip("Look for toolheads and mods in this repository");
        ImGui::SameLine();
        ImGui::TextDisabled("%d", source.files);
        ImGui::PopID();
    }
    ImGui::TreePop();
    if (changed.empty()) return;
    const auto source = std::find_if(assembly.sources.begin(), assembly.sources.end(), [&](const auto& s) { return s.id == changed; });
    m_ctx.assembly()->setSourceIncluded(changed, !source->isIncluded);
}

void AssemblyPanel::renderWork(const Assembly& assembly)
{
    if (assembly.work == Assembly::Work::LoadingToolhead || assembly.work == Assembly::Work::ReadingForPicture) return;   // see renderPrinter()
    if (assembly.work == Assembly::Work::None)
    {
        if (!assembly.printer.empty() && !assembly.hasFound && !m_isChoosing && ImGui::Button("Find toolheads and mods"))
            m_ctx.assembly()->findToolheads();
        return;
    }
    ImGui::Spacing();
    const char dots[4] = { '.', '.', '.', '\0' };
    const char* shownDots = dots + 2 - static_cast<int>(ImGui::GetTime() * 2.0) % 3;
    const std::string file = stemOf(assembly.workFile);
    switch (assembly.work)
    {
    case Assembly::Work::LookingForFiles: ImGui::TextDisabled("Looking for parts%s", shownDots); break;
    case Assembly::Work::ReadingPrinter:
        ImGui::TextDisabled("Reading %s%s", file.c_str(), shownDots);
        ImGui::TextDisabled("A whole printer takes minutes the first time.");
        break;
    case Assembly::Work::FindingToolheads:
        ImGui::TextDisabled("Finding toolheads and mods%s", shownDots);
        wrappedDisabled("Reads every file of the repositories that are ticked. That can take long the first time.");
        if (ImGui::SmallButton("Stop")) m_ctx.assembly()->stopFinding();
        tip("Stops after the file that it is reading. What was read is kept for next time.");
        break;
    default: break;
    }
}

std::vector<AssemblyPanel::Toolhead> AssemblyPanel::toolheads(const Assembly& assembly) const
{
    // By the name of the repository, in the order that they were found in, so the best is first.
    std::vector<Toolhead> all;
    const auto& combinations = assembly.found.combinations;
    for (int i = 0; i < static_cast<int>(combinations.size()); ++i)
    {
        const std::string name = m_ctx.assembly()->sourceName(combinations[i].mates.back().file);
        auto known = std::find_if(all.begin(), all.end(), [&](const Toolhead& toolhead) { return toolhead.name == name; });
        if (known == all.end()) known = all.insert(known, { name, {} });
        known->combinations.push_back(i);
    }
    return all;
}

std::string AssemblyPanel::connectionName(const ComponentCombination& combination) const
{
    if (combination.mates.size() < 2) return "On the X rail";
    const auto& holder = combination.mates[combination.mates.size() - 2];
    const std::string source = m_ctx.assembly()->sourceName(holder.file), file = stemOf(holder.file);
    return "On " + source + (source == file ? "" : ", " + file);
}

std::string AssemblyPanel::modName(const Assembly& assembly, int index) const
{
    const auto& mods = assembly.found.mods;
    const ComponentMod& mod = mods[index];
    std::string name = stemOf(mod.file);
    // Downloads often have a folder for each size, with the same names in them.
    if (std::any_of(mods.begin(), mods.end(), [&](const ComponentMod& other) { return other.file != mod.file && stemOf(other.file) == name; }))
        name = std::filesystem::u8path(mod.file).parent_path().filename().u8string() + " / " + name;
    // A file can have several in it.
    if (!mod.leftOut.empty() && name.find(mod.part) == std::string::npos) name += ", " + mod.part;
    return name;
}

// On its toolhead, and on that one's best place. Those for the printer are always shown
// on the printer as it is, so that their pictures stay the same.
ports::AssemblyPick AssemblyPanel::pictureOfMod(const Assembly& assembly, int mod) const
{
    const std::string& toolhead = assembly.found.mods[mod].toolhead;
    const auto& combinations = assembly.found.combinations;
    const auto best = std::find_if(combinations.begin(), combinations.end(), [&](const auto& c) { return c.mates.back().file == toolhead; });
    return { toolhead.empty() || best == combinations.end() ? Assembly::k_asInFile : static_cast<int>(best - combinations.begin()), mod };
}

void AssemblyPanel::renderRows(const Assembly& assembly)
{
    std::vector<Tile> tiles;
    for (const Toolhead& toolhead : toolheads(assembly))
    {
        const auto kept = std::find(toolhead.combinations.begin(), toolhead.combinations.end(), assembly.kept);
        const int index = kept != toolhead.combinations.end() ? *kept : toolhead.combinations.front();
        const auto [level, color] = confidenceText(assembly.found.combinations[index].confidence);
        const size_t ways = toolhead.combinations.size();
        tiles.push_back({ { index, -1 }, toolhead.name, ways > 1 ? std::string(level) + ", " + std::to_string(ways) + " ways" : level,
            assembly.found.combinations[index].mates.back().file, color, kept != toolhead.combinations.end() });
    }
    tiles.push_back({ { Assembly::k_asInFile, -1 }, "In the printer's file", "what it has now", "The toolhead in the printer's file",
        ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled), assembly.kept == Assembly::k_asInFile });
    renderRow("Toolhead", tiles);

    // Those for the toolhead first. They are in the order of their kinds already.
    const auto& mods = assembly.found.mods;
    for (const bool isOnPrinter : { false, true })
    {
        std::vector<std::pair<std::string, std::vector<Tile>>> kinds;
        for (int i = 0; i < static_cast<int>(mods.size()); ++i)
        {
            const ComponentMod& mod = mods[i];
            if ((mod.toolhead.empty() && !mod.isOnToolheadNow) != isOnPrinter || !m_ctx.assembly()->isModAvailable(i)) continue;
            if (kinds.empty() || kinds.back().first != mod.kind) kinds.push_back({ mod.kind, {} });
            const auto [level, color] = confidenceText(mod.confidence);
            kinds.back().second.push_back({ pictureOfMod(assembly, i), modName(assembly, i), level,
                mod.file + "\nfrom " + m_ctx.assembly()->sourceName(mod.file), color, assembly.keptMods.count(i) != 0 });
        }
        ImGui::PushID(isOnPrinter);
        for (const auto& [kind, tilesOfKind] : kinds) renderRow(kind.c_str(), tilesOfKind);
        ImGui::PopID();
    }
    if (assembly.found.combinations.empty() && !assembly.isOnlySaved)
        wrapped("There is no toolhead in the ticked repositories that fits on this printer.");

    ImGui::Spacing();
    if (assembly.work == Assembly::Work::None || assembly.work == Assembly::Work::ReadingForPicture || !assembly.isOnlySaved)
    {
        if (ImGui::SmallButton(assembly.isOnlySaved ? "Find what else fits" : "Look again")) m_ctx.assembly()->findToolheads();
        tip(assembly.isOnlySaved ? "Looks for other toolheads and mods in the ticked repositories" : "After you have added a repository or a folder");
        ImGui::SameLine();
    }
    if (ImGui::SmallButton("Repositories...")) m_openRepositories();
    tip("Add more toolheads and mods");
}

void AssemblyPanel::renderRow(const char* title, const std::vector<Tile>& tiles)
{
    ImGui::PushID(title);
    const float left = ImGui::GetCursorPosX();
    const float width = ImGui::GetContentRegionAvail().x - k_rowTitleWidth;
    const int inLine = std::max(1, static_cast<int>((width + k_tileGap) / (k_tileWidth + k_tileGap)));
    const bool isOpen = m_openRows.count(title) != 0;
    const int count = static_cast<int>(tiles.size());

    // What was picked is always shown.
    std::vector<const Tile*> shown;
    for (const Tile& tile : tiles) shown.push_back(&tile);
    if (!isOpen && count > inLine)
    {
        int last = inLine;
        for (int i = inLine; i < count && last > 0; ++i)
            if (tiles[i].isKept) std::swap(shown[i], shown[--last]);
        shown.resize(inLine);
    }

    ImGui::BeginGroup();
    ImGui::PushTextWrapPos(left + k_rowTitleWidth - k_tileGap);
    ImGui::TextUnformatted(title);
    ImGui::PopTextWrapPos();
    ImGui::TextDisabled(count == 1 ? "1 fits" : "%d fit", count);
    if (count > inLine && ImGui::SmallButton(isOpen ? "Show fewer" : "Show all"))
    {
        if (isOpen) m_openRows.erase(title);
        else m_openRows.insert(title);
    }
    ImGui::EndGroup();
    ImGui::SameLine(left + k_rowTitleWidth);
    ImGui::BeginGroup();
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(k_tileGap, k_tileGap));
    for (size_t i = 0; i < shown.size(); ++i)
    {
        if (i % inLine != 0) ImGui::SameLine();
        renderTile(*shown[i]);
    }
    ImGui::PopStyleVar();
    ImGui::EndGroup();
    ImGui::Separator();
    ImGui::PopID();
}

void AssemblyPanel::renderTile(const Tile& tile)
{
    const float line = ImGui::GetTextLineHeight();
    const ImVec2 size(k_tileWidth, k_pictureHeight + line * 3.0f + 14.0f);
    const ImVec2 min = ImGui::GetCursorScreenPos(), max(min.x + size.x, min.y + size.y);
    ImGui::PushID(tile.pick.combination);
    ImGui::PushID(tile.pick.mod);
    const bool isClicked = ImGui::InvisibleButton("##tile", size);
    const bool isHovered = ImGui::IsItemHovered();
    ImGui::PopID();
    ImGui::PopID();
    if (isHovered)
    {
        m_hovered = tile.pick;
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (ImGui::GetTime() - m_hoveredSince > 1.0 && m_lastHovered == tile.pick) ImGui::SetTooltip("%s\n%s", tile.name.c_str(), tile.tip.c_str());
    }
    if (!ImGui::IsRectVisible(min, max)) return;

    ImDrawList* list = ImGui::GetWindowDrawList();
    list->AddRectFilled(min, max, ImGui::GetColorU32(isHovered ? ImGuiCol_FrameBgHovered : ImGuiCol_FrameBg), 4.0f);
    picture(tile.pick, min, ImVec2(size.x, k_pictureHeight));
    const float textTop = min.y + k_pictureHeight + 5.0f;
    // On two lines. The second starts anywhere, because names of files have no spaces.
    const float left = min.x + 8.0f, right = max.x - 6.0f;
    const char* name = tile.name.c_str();
    const char* end = name + tile.name.size();
    const char* rest = end;
    if (ImGui::CalcTextSize(name, end).x > right - left)
        ImGui::GetFont()->CalcTextSizeA(ImGui::GetFontSize(), right - left, 0.0f, name, end, &rest);
    list->AddText(ImVec2(left, textTop), ImGui::GetColorU32(ImGuiCol_Text), name, rest);
    while (rest < end && *rest == ' ') ++rest;
    if (rest < end)
        ImGui::RenderTextEllipsis(list, ImVec2(left, textTop + line), ImVec2(right, textTop + line * 2.0f + 2.0f), right, right, rest, end, nullptr);
    list->AddText(ImVec2(left, textTop + line * (rest < end ? 2.0f : 1.0f) + 2.0f), ImGui::GetColorU32(tile.noteColor), tile.note.c_str());
    if (tile.isKept) list->AddRect(min, max, ImGui::GetColorU32(k_keptColor), 4.0f, 0, 2.5f);
    if (isClicked) click(tile);
}

void AssemblyPanel::picture(const ports::AssemblyPick& pick, ImVec2 topLeft, ImVec2 size)
{
    ImDrawList* list = ImGui::GetWindowDrawList();
    const ImVec2 max(topLeft.x + size.x, topLeft.y + size.y);
    if (const GLuint texture = m_pictures.get(*m_ctx.assembly(), pick))
    {
        list->AddImageRounded((ImTextureID)(intptr_t)texture, topLeft, max, ImVec2(0, 0), ImVec2(1, 1), IM_COL32_WHITE, 4.0f);
        return;
    }
    list->AddRectFilled(topLeft, max, IM_COL32(20, 20, 26, 255), 4.0f);
    const char* icon = m_ctx.assembly()->isUnreadable(pick) ? ICON_FA_TIMES : ICON_FA_IMAGE;
    const ImVec2 iconSize = ImGui::CalcTextSize(icon);
    list->AddText(ImVec2((topLeft.x + max.x - iconSize.x) * 0.5f, (topLeft.y + max.y - iconSize.y) * 0.5f),
        ImGui::GetColorU32(ImGuiCol_TextDisabled), icon);
}

void AssemblyPanel::click(const Tile& tile)
{
    auto& service = *m_ctx.assembly();
    const int mod = tile.pick.mod;
    if (mod >= 0 && tile.isKept)
    {
        service.setModKept(mod, false);
        m_takenOff = tile.pick;
        m_lastMod = -1;
        return;
    }
    if (mod >= 0) service.setModKept(mod, true);
    else if (!tile.isKept) service.keep(tile.pick.combination);
    m_lastMod = mod;
    m_views.showAssemblyPart(mod);
}

// Shows what the pointer is on, for as long as it is there.
void AssemblyPanel::followPointer()
{
    const double now = ImGui::GetTime();
    if (m_hovered != m_lastHovered)
    {
        m_lastHovered = m_hovered;
        m_hoveredSince = now;
    }
    if (m_takenOff && m_hovered != m_takenOff) m_takenOff.reset();
    if (now - m_hoveredSince < k_pointDelay && m_hovered != m_pointed) return;

    auto& service = *m_ctx.assembly();
    const Assembly& assembly = service.assembly();
    m_pointed = m_takenOff ? std::nullopt : m_hovered;
    if (!m_pointed)
    {
        service.look(std::nullopt);
        m_views.peekAtAssemblyPart(std::nullopt);
        return;
    }
    const bool isKept = m_pointed->mod >= 0 ? assembly.keptMods.count(m_pointed->mod) != 0 : assembly.kept == m_pointed->combination;
    service.look(isKept ? std::nullopt : m_pointed);
    m_views.peekAtAssemblyPart(m_pointed->mod);
}

// Under the view: of what is pointed at, or else of what was clicked last.
void AssemblyPanel::renderDetails(const Assembly& assembly, ImVec2 topLeft, ImVec2 size)
{
    ImGui::SetCursorScreenPos(topLeft);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14.0f, 10.0f));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImGui::GetStyleColorVec4(ImGuiCol_WindowBg));
    ImGui::BeginChild("##assemblyDetails", size, false, ImGuiWindowFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();

    if (m_views.assemblyScene()->selected()) renderSelected(assembly);
    if (m_lastMod >= 0 && !assembly.keptMods.count(m_lastMod)) m_lastMod = -1;
    const int mod = m_pointed ? m_pointed->mod : m_lastMod;
    if (!assembly.hasFound) ImGui::TextDisabled("What fits is shown on the left once it is found.");
    else if (mod >= 0) renderMod(assembly, mod, assembly.keptMods.count(mod) == 0);
    else
    {
        const int combination = m_pointed ? m_pointed->combination : assembly.kept;
        renderToolhead(assembly, combination, combination != assembly.kept);
    }
    if (assembly.hasFound) renderKept(assembly);

    section("View");
    ImGui::Checkbox("Look inside", m_views.assemblyScene()->lookInside());
    tip("Leaves out what is in front of the toolhead, such as the door");
    ImGui::SameLine();
    ImGui::Checkbox("Colors from the CAD files", m_views.assemblyScene()->cadColors());
    ImGui::EndChild();
}

namespace {

    void heading(const std::string& title, MateConfidence confidence, const std::string& source, bool isLooking)
    {
        ImGui::TextUnformatted(title.c_str());
        ImGui::SameLine();
        const auto [level, color] = confidenceText(confidence);
        ImGui::TextColored(color, "%s", level);
        ImGui::SameLine();
        ImGui::TextDisabled("%s", source.c_str());
        if (isLooking) colored(k_doubtColor, "Only looking. Click the picture to keep it.");
    }

}

void AssemblyPanel::renderToolhead(const Assembly& assembly, int index, bool isLooking)
{
    if (index < 0)
    {
        ImGui::TextUnformatted("The toolhead in the printer's file");
        if (isLooking) colored(k_doubtColor, "Only looking. Click the picture to keep it.");
        return;
    }
    const ComponentCombination& combination = assembly.found.combinations[index];
    const auto all = toolheads(assembly);
    const auto toolhead = std::find_if(all.begin(), all.end(), [&](const Toolhead& t)
        { return std::find(t.combinations.begin(), t.combinations.end(), index) != t.combinations.end(); });
    heading(toolhead->name, combination.confidence, stemOf(combination.mates.back().file), isLooking);

    const auto label = [&](int i) { return connectionName(assembly.found.combinations[i]) + " (" + confidenceText(assembly.found.combinations[i].confidence).first + ")"; };
    ImGui::TextDisabled("How it connects");
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::BeginCombo("##connects", label(index).c_str()))
    {
        for (const int i : toolhead->combinations)
        {
            ImGui::PushID(i);
            if (ImGui::Selectable(label(i).c_str(), i == index) && i != index)
            {
                m_ctx.assembly()->keep(i);
                m_lastMod = -1;
            }
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }

    const bool isShown = assembly.shown == index;
    for (size_t i = 0; i < combination.mates.size(); ++i)
    {
        const auto& mate = combination.mates[i];
        if (isShown && !*m_views.assemblyScene()->cadColors()) colorSquare(AssemblyGLRender::fileColor(assembly.files[i + 1].color));
        wrapped(stemOf(mate.file));
        tip(mate.file.c_str());
        for (const std::string& reason : mate.reasons) wrappedDisabled(reason);
        for (const std::string& doubt : mate.doubts) colored(k_doubtColor, doubt);
        if (mate.leftOut.empty()) continue;
        wrappedDisabled(std::to_string(mate.leftOut.size()) + (mate.leftOut.size() == 1 ? " part of this file is" : " parts of this file are") + " not needed here");
        if (ImGui::IsItemHovered())
        {
            std::string names = "Such as its own rail, carriage and belts:";
            for (size_t part = 0; part < std::min<size_t>(mate.leftOut.size(), 20); ++part) names += "\n" + mate.leftOut[part].name;
            if (mate.leftOut.size() > 20) names += "\n...";
            tip(names.c_str());
        }
    }

    const double lower = assembly.found.lowestNow - combination.nozzle.z;
    char text[128];
    const char* what = combination.hasNozzle ? "Nozzle" : "Hot end";
    if (std::fabs(lower) < 0.05) std::snprintf(text, sizeof(text), "%s as low as the toolhead in the printer's file", what);
    else std::snprintf(text, sizeof(text), "%s %.1f mm %s than the toolhead in the printer's file", what, std::fabs(lower), lower > 0.0 ? "lower" : "higher");
    wrapped(text);

    if (!combination.overlaps.empty() && ImGui::TreeNode("##overlaps", combination.overlaps.size() == 1 ? "%d part may touch the rail or frame" : "%d parts may touch the rail or frame", (int)combination.overlaps.size()))
    {
        for (const std::string& part : combination.overlaps) wrapped(part);
        ImGui::TreePop();
    }
    if (isShown) renderReplaced(assembly);
}

void AssemblyPanel::renderMod(const Assembly& assembly, int index, bool isLooking)
{
    const ComponentMod& mod = assembly.found.mods[index];
    heading(modName(assembly, index), mod.confidence, m_ctx.assembly()->sourceName(mod.file), isLooking);
    const auto file = std::find_if(assembly.files.begin(), assembly.files.end(), [&](const auto& f) { return f.mod == index; });
    if (!*m_views.assemblyScene()->cadColors() && file != assembly.files.end()) colorSquare(AssemblyGLRender::fileColor(file->color));
    if (mod.seat) wrapped("Is screwed to a beam of the frame");
    else wrapped((mod.replaced.empty() ? "On " : "In place of ") + mod.partBefore);
    for (const std::string& reason : mod.reasons) wrappedDisabled(reason);
    for (const std::string& doubt : mod.doubts) colored(k_doubtColor, doubt);
    if (mod.seat && !isLooking) renderPlacing(assembly, index);
}

// Everything that was picked.
void AssemblyPanel::renderKept(const Assembly& assembly)
{
    section("On the printer");
    const auto line = [&](const ports::AssemblyPick& pick, const std::string& name, int mod)
        {
            const ImVec2 size(44.0f, 26.0f);
            const ImVec2 topLeft = ImGui::GetCursorScreenPos();
            picture(pick, topLeft, size);
            ImGui::PushID(mod);
            if (ImGui::InvisibleButton("##zoom", size))
            {
                m_lastMod = mod;
                m_views.showAssemblyPart(mod);
            }
            tip("Zoom in on it");
            ImGui::SameLine();
            ImGui::AlignTextToFramePadding();
            const float button = ImGui::CalcTextSize("Take off").x + ImGui::GetStyle().FramePadding.x * 2.0f;
            const float right = ImGui::GetWindowContentRegionMax().x - button;
            const ImVec2 at = ImGui::GetCursorScreenPos();
            const float end = ImGui::GetWindowPos().x + right - 8.0f;
            ImGui::RenderTextEllipsis(ImGui::GetWindowDrawList(), ImVec2(at.x, at.y + 5.0f), ImVec2(end, at.y + size.y), end, end, name.c_str(), nullptr, nullptr);
            bool isTakenOff = false;
            if (mod >= 0 || assembly.kept >= 0)
            {
                ImGui::SameLine(right);
                isTakenOff = ImGui::Button("Take off");
            }
            else ImGui::NewLine();
            ImGui::PopID();
            return isTakenOff;
        };

    std::string name = "The toolhead in the printer's file";
    if (assembly.kept >= 0)
    {
        const auto& combination = assembly.found.combinations[assembly.kept];
        name = m_ctx.assembly()->sourceName(combination.mates.back().file);
    }
    std::optional<int> takenOff;
    if (line({ assembly.kept, -1 }, name, -1)) takenOff = -1;
    for (const int mod : assembly.keptMods)
        if (line(pictureOfMod(assembly, mod), modName(assembly, mod), mod)) takenOff = mod;
    if (!takenOff) return;
    if (*takenOff < 0) m_ctx.assembly()->keep(Assembly::k_asInFile);
    else m_ctx.assembly()->setModKept(*takenOff, false);
}

// Where on the frame, for a mod that is screwed to a beam.
void AssemblyPanel::renderPlacing(const Assembly& assembly, int index)
{
    const auto known = assembly.placings.find(index);
    const auto* version = m_ctx.assembly()->modVersion(index);
    if (known == assembly.placings.end() || !version) return;
    ports::BeamPlacing placing = known->second;
    const auto& beams = assembly.found.beams;
    const auto& beam = beams[placing.beam];
    bool isChanged = false;

    ImGui::PushItemWidth(std::min(190.0f, ImGui::GetContentRegionAvail().x * 0.6f));
    if (ImGui::BeginCombo("Beam", beam.name.c_str()))
    {
        for (int i = 0; i < static_cast<int>(beams.size()); ++i)
        {
            ImGui::PushID(i);
            if (ImGui::Selectable(beams[i].name.c_str(), i == placing.beam) && i != placing.beam)
            {
                placing = ports::moveToBeam(beams, placing, i);
                isChanged = true;
            }
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    if (ImGui::BeginCombo("Side", ports::sideName(beams[placing.beam], placing.side)))
    {
        for (int side = 0; side < ports::BeamPlacing::k_sides; ++side)
            if (ImGui::Selectable(ports::sideName(beams[placing.beam], side), side == placing.side))
            {
                placing.side = side;
                isChanged = true;
            }
        ImGui::EndCombo();
    }

    const int most = ports::mostOnBeam(beams[placing.beam], version->reach);
    placing.count = std::min(placing.count, most);
    if (most > 1 && ImGui::SliderInt("How many", &placing.count, 1, most)) isChanged = true;
    const float shift = static_cast<float>(ports::mostShift(beams[placing.beam], version->reach, placing.count));
    float by = static_cast<float>(placing.shift);
    if (shift > 0.5f && ImGui::SliderFloat("Move along", &by, -shift, shift, "%.0f mm"))
    {
        placing.shift = by;
        isChanged = true;
    }
    ImGui::PopItemWidth();
    if (ImGui::SmallButton("Turn around"))
    {
        placing.isTurned = !placing.isTurned;
        isChanged = true;
    }
    tip("The other way around, on the same side of the beam");
    if (!version->name.empty()) wrapped("The one for this toolhead: " + version->name);
    if (version->reach.width() > beams[placing.beam].length() + 1.0) colored(k_doubtColor, "it is longer than this beam");
    if (isChanged) m_ctx.assembly()->setModPlacing(index, placing);
}

void AssemblyPanel::renderReplaced(const Assembly& assembly)
{
    if (!ImGui::TreeNode("##replaced", assembly.replacedParts.size() == 1 ? "%d part comes off the printer" : "%d parts come off the printer", (int)assembly.replacedParts.size())) return;
    const auto& printer = assembly.files.front();
    for (const int part : assembly.replacedParts)
    {
        bool visible = printer.hiddenParts.count(part) == 0;
        ImGui::PushID(part);
        if (ImGui::Checkbox("##visible", &visible)) m_ctx.assembly()->setPartVisible(0, part, visible);
        tip("Show it with the new toolhead");
        ImGui::SameLine();
        ImGui::TextUnformatted(printer.mesh->parts[part].name.c_str());
        ImGui::PopID();
    }
    ImGui::TreePop();
}

void AssemblyPanel::renderOthers(const Assembly& assembly)
{
    const auto list = [](const char* id, const char* title, const std::vector<std::string>& files, bool isPath)
        {
            if (files.empty() || !ImGui::TreeNode(id, "%s (%d)", title, (int)files.size())) return;
            for (const std::string& file : files)
            {
                wrapped(isPath ? stemOf(file) : file);
                if (isPath) tip(file.c_str());
            }
            ImGui::TreePop();
        };
    const auto& found = assembly.found;
    if (found.unfinished.empty() && found.unused.empty() && found.printers.empty() && found.problems.empty()) return;
    ImGui::Spacing();
    ImGui::Separator();
    list("##unfinished", "Fits, but its toolhead is missing", found.unfinished, true);
    list("##unused", "Don't know where these go", found.unused, true);
    list("##printers", "Whole printers, left out", found.printers, true);
    list("##problems", "Could not be read", found.problems, false);
}

// The part that was clicked in the 3D view.
void AssemblyPanel::renderSelected(const Assembly& assembly)
{
    const auto selected = *m_views.assemblyScene()->selected();
    if (selected.file >= static_cast<int>(assembly.files.size())) return;
    const auto& file = assembly.files[selected.file];
    const auto& parts = file.mesh->parts;

    section("Selected part");
    if (selected.part < 0 || selected.part >= static_cast<int>(parts.size()))
    {
        ImGui::TextUnformatted(stemOf(file.path).c_str());
        return;
    }
    const auto& part = parts[selected.part];
    ImGui::TextUnformatted(part.name.c_str());
    ImGui::TextDisabled("in %s", part.parent >= 0 ? parts[part.parent].name.c_str() : stemOf(file.path).c_str());
    bool visible = file.hiddenParts.count(selected.part) == 0;
    if (ImGui::Checkbox("Visible", &visible)) m_ctx.assembly()->setPartVisible(selected.file, selected.part, visible);
    if (part.parent >= 0)
    {
        ImGui::SameLine();
        if (ImGui::Button("Select what it is in")) m_views.assemblyScene()->select(AssemblyGLRender::PartId{ selected.file, part.parent });
    }
}
