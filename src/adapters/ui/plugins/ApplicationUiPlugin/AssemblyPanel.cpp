#include "adapters/ui/plugins/ApplicationUiPlugin/AssemblyPanel.h"

#include "adapters/ui/IconsFontAwesome5.h"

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

void AssemblyPanel::render(ImVec2 topLeft, float maxWidth, float height)
{
    const Assembly& assembly = m_ctx.assembly()->assembly();
    if (!m_panel.begin(topLeft, maxWidth, height, "Assembly")) return;
    ImGui::Separator();

    const bool choosing = assembly.printer.empty() || m_isChoosing;
    const auto& selected = m_views.assemblyScene()->selected();
    const float below = !choosing && selected ? ImGui::GetTextLineHeightWithSpacing() * 2.0f + ImGui::GetFrameHeightWithSpacing() * 2.0f : 0.0f;
    ImGui::BeginChild("##contents", ImVec2(0.0f, -below));
    renderFile(assembly);
    if (!assembly.problem.empty()) colored(k_problemColor, assembly.problem);
    if (choosing)
    {
        renderChoosePrinter(assembly);
    }
    else
    {
        renderPrinter(assembly);
        renderSources(assembly);
        renderWork(assembly);
        if (assembly.hasFound) renderCombinations(assembly);
    }
    ImGui::EndChild();
    if (below > 0.0f) renderSelected(assembly);
    m_panel.end();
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
        wrappedDisabled(std::filesystem::u8path(assembly.savedFile).filename().u8string());
        tip(assembly.savedFile.c_str());
    }
    ImGui::Spacing();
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
    if (!*m_views.assemblyScene()->cadColors()) colorSquare(AssemblyGLRender::fileColor(0));
    wrapped(stemOf(assembly.printer));
    tip(assembly.printer.c_str());
    if (ImGui::SmallButton("Change printer...")) m_isChoosing = true;
    ImGui::Spacing();

    if (ImGui::Button("Toolhead")) m_views.focusAssembly(BuildPlateViews::AssemblyFocus::Toolhead);
    tip("Zoom in on the toolhead");
    ImGui::SameLine();
    if (ImGui::Button("Whole printer")) m_views.focusAssembly(BuildPlateViews::AssemblyFocus::Printer);
    ImGui::Checkbox("Look inside", m_views.assemblyScene()->lookInside());
    tip("Leaves out what is in front of the toolhead, such as the door");
    ImGui::Checkbox("Colors from the CAD files", m_views.assemblyScene()->cadColors());
}

// Which repositories to look for toolheads in.
void AssemblyPanel::renderSources(const Assembly& assembly)
{
    if (assembly.sources.empty()) return;
    const auto included = std::count_if(assembly.sources.begin(), assembly.sources.end(), [](const auto& source) { return source.isIncluded; });
    ImGui::SetNextItemOpen(true, ImGuiCond_Once);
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
    case Assembly::Work::LoadingToolhead: ImGui::TextDisabled("Reading %s%s", file.c_str(), shownDots); break;
    case Assembly::Work::FindingToolheads:
        ImGui::TextDisabled("Finding toolheads and mods%s", shownDots);
        wrappedDisabled("Reads every file of the repositories that are ticked. That can take long the first time.");
        if (ImGui::SmallButton("Stop")) m_ctx.assembly()->stopFinding();
        tip("Stops after the file that it is reading. What was read is kept for next time.");
        break;
    default: break;
    }
}

void AssemblyPanel::renderCombinations(const Assembly& assembly)
{
    const auto& combinations = assembly.found.combinations;
    ImGui::Spacing();
    section(assembly.isOnlySaved ? "Toolhead in the saved file" : "Toolheads that fit");

    ImGui::PushID("asInFile");
    if (ImGui::RadioButton("The one in the printer's file", assembly.shown == Assembly::k_asInFile))
        m_ctx.assembly()->show(Assembly::k_asInFile);
    ImGui::PopID();

    // Under the name of the toolhead. Both are in the order that they were found in,
    // so the best is first.
    std::vector<std::pair<std::string, std::vector<int>>> toolheads;
    for (int i = 0; i < static_cast<int>(combinations.size()); ++i)
    {
        const std::string name = m_ctx.assembly()->sourceName(combinations[i].mates.back().file);
        auto known = std::find_if(toolheads.begin(), toolheads.end(), [&](const auto& toolhead) { return toolhead.first == name; });
        if (known == toolheads.end()) known = toolheads.insert(known, { name, {} });
        known->second.push_back(i);
    }
    for (const auto& [name, indices] : toolheads)
    {
        ImGui::Spacing();
        ImGui::TextUnformatted(name.c_str());
        ImGui::Indent(10.0f);
        for (const int index : indices) renderCombination(assembly, index);
        ImGui::Unindent(10.0f);
    }
    if (combinations.empty() && !assembly.isOnlySaved) wrapped("There is no toolhead in the ticked repositories that fits on this printer.");
    renderMods(assembly);
    ImGui::Spacing();

    if (assembly.work == Assembly::Work::None || !assembly.isOnlySaved)
    {
        if (ImGui::SmallButton(assembly.isOnlySaved ? "Find what else fits" : "Look again")) m_ctx.assembly()->findToolheads();
        tip(assembly.isOnlySaved ? "Looks for other toolheads and mods in the ticked repositories" : "After you have added a repository or a folder");
        ImGui::SameLine();
    }
    if (ImGui::SmallButton("Repositories...")) m_openRepositories();
    tip("Add more toolheads and mods");

    if (assembly.shown != Assembly::k_asInFile) renderReplaced(assembly);
    renderOthers(assembly);
}

void AssemblyPanel::renderCombination(const Assembly& assembly, int index)
{
    const ComponentCombination& combination = assembly.found.combinations[index];
    std::string label = "on the X rail";
    if (combination.mates.size() > 1)
    {
        const auto& holder = combination.mates[combination.mates.size() - 2];
        label = "on " + m_ctx.assembly()->sourceName(holder.file);
        if (label != "on " + stemOf(holder.file)) label += ", " + stemOf(holder.file);
    }

    ImGui::PushID(index);
    const bool isShown = assembly.shown == index;
    if (ImGui::RadioButton("##show", isShown)) m_ctx.assembly()->show(index);
    ImGui::SameLine();
    const auto [level, color] = confidenceText(combination.confidence);
    ImGui::BeginGroup();
    wrapped(label);
    ImGui::TextColored(color, "%s", level);
    ImGui::EndGroup();
    if (ImGui::IsItemClicked()) m_ctx.assembly()->show(index);
    if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    if (isShown) renderDetails(assembly);
    ImGui::PopID();
}

// What else can be changed on the printer and on the toolhead that is shown, by its kind.
// Any number of them can be ticked.
void AssemblyPanel::renderMods(const Assembly& assembly)
{
    const auto& mods = assembly.found.mods;
    for (const bool isOnPrinter : { true, false })
    {
        // They are in the order of their kinds already.
        std::vector<std::pair<std::string, std::vector<int>>> kinds;
        for (int i = 0; i < static_cast<int>(mods.size()); ++i)
        {
            if ((mods[i].toolhead.empty() && !mods[i].isOnToolheadNow) != isOnPrinter || !m_ctx.assembly()->isModAvailable(i)) continue;
            if (kinds.empty() || kinds.back().first != mods[i].kind) kinds.push_back({ mods[i].kind, {} });
            kinds.back().second.push_back(i);
        }
        if (kinds.empty()) continue;

        ImGui::Spacing();
        section(isOnPrinter ? "Mods for the printer" : "Mods for this toolhead");
        ImGui::PushID(isOnPrinter ? "printer" : "toolhead");
        for (const auto& [kind, indices] : kinds)
        {
            const auto shown = std::count_if(indices.begin(), indices.end(), [&](int i) { return assembly.shownMods.count(i) != 0; });
            const std::string count = shown > 0 ? std::to_string(shown) + " of " + std::to_string(indices.size()) : std::to_string(indices.size());
            ImGui::SetNextItemOpen(isOnPrinter, ImGuiCond_Once);
            if (!ImGui::TreeNode(kind.c_str(), "%s (%s)", kind.c_str(), count.c_str())) continue;
            for (const int index : indices) renderMod(assembly, index);
            ImGui::TreePop();
        }
        ImGui::PopID();
    }
}

void AssemblyPanel::renderMod(const Assembly& assembly, int index)
{
    const ComponentMod& mod = assembly.found.mods[index];
    std::string label = stemOf(mod.file);
    // Downloads often have a folder for each size, with the same names in them.
    const auto& mods = assembly.found.mods;
    if (std::any_of(mods.begin(), mods.end(), [&](const ComponentMod& other) { return other.file != mod.file && stemOf(other.file) == label; }))
        label = std::filesystem::u8path(mod.file).parent_path().filename().u8string() + " / " + label;
    // A file can have several in it.
    if (!mod.leftOut.empty() && label.find(mod.part) == std::string::npos) label += ", " + mod.part;

    ImGui::PushID(index);
    bool isShown = assembly.shownMods.count(index) != 0;
    bool isClicked = ImGui::Checkbox("##show", &isShown);
    ImGui::SameLine();
    const auto [level, color] = confidenceText(mod.confidence);
    ImGui::BeginGroup();
    wrapped(label);
    ImGui::TextColored(color, "%s", level);
    ImGui::EndGroup();
    if (ImGui::IsItemClicked())
    {
        isShown = !isShown;
        isClicked = true;
    }
    if (ImGui::IsItemHovered())
    {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        ImGui::SetTooltip("%s\nfrom %s", mod.file.c_str(), m_ctx.assembly()->sourceName(mod.file).c_str());
    }
    if (assembly.shownMods.count(index))
    {
        ImGui::Indent(24.0f);
        const auto file = std::find_if(assembly.files.begin(), assembly.files.end(), [&](const auto& f) { return f.mod == index; });
        if (!*m_views.assemblyScene()->cadColors() && file != assembly.files.end()) colorSquare(AssemblyGLRender::fileColor(file->color));
        if (mod.seat) renderPlacing(assembly, index);
        else wrapped((mod.replaced.empty() ? "On " : "In place of ") + mod.partBefore);
        for (const std::string& reason : mod.reasons) wrappedDisabled(reason);
        for (const std::string& doubt : mod.doubts) colored(k_doubtColor, doubt);
        ImGui::Unindent(24.0f);
    }
    ImGui::PopID();
    if (isClicked) m_ctx.assembly()->setModShown(index, isShown);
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

// Of the combination that is shown.
void AssemblyPanel::renderDetails(const Assembly& assembly)
{
    const ComponentCombination& combination = assembly.found.combinations[assembly.shown];
    ImGui::Indent(18.0f);
    for (size_t i = 0; i < combination.mates.size(); ++i)
    {
        const auto& mate = combination.mates[i];
        if (!*m_views.assemblyScene()->cadColors()) colorSquare(AssemblyGLRender::fileColor(assembly.files[i + 1].color));
        wrapped(stemOf(mate.file));
        tip(mate.file.c_str());
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        for (const std::string& reason : mate.reasons) wrapped(reason);
        ImGui::PopStyleColor();
        for (const std::string& doubt : mate.doubts) colored(k_doubtColor, doubt);
        if (!mate.leftOut.empty())
        {
            wrappedDisabled(std::to_string(mate.leftOut.size()) + (mate.leftOut.size() == 1 ? " part of this file is" : " parts of this file are") + " not needed here");
            if (ImGui::IsItemHovered())
            {
                std::string names = "Such as its own rail, carriage and belts:";
                for (size_t part = 0; part < std::min<size_t>(mate.leftOut.size(), 20); ++part) names += "\n" + mate.leftOut[part].name;
                if (mate.leftOut.size() > 20) names += "\n...";
                tip(names.c_str());
            }
        }
    }

    const double lower = assembly.found.lowestNow - combination.nozzle.z;
    char text[128];
    const char* what = combination.hasNozzle ? "Nozzle" : "Hot end";
    if (std::fabs(lower) < 0.05) std::snprintf(text, sizeof(text), "%s as low as the toolhead now", what);
    else std::snprintf(text, sizeof(text), "%s %.1f mm %s than the toolhead now", what, std::fabs(lower), lower > 0.0 ? "lower" : "higher");
    wrapped(text);

    if (!combination.overlaps.empty() && ImGui::TreeNode("##overlaps", "%d parts may touch the rail or frame", (int)combination.overlaps.size()))
    {
        for (const std::string& part : combination.overlaps) wrapped(part);
        ImGui::TreePop();
    }
    ImGui::Unindent(18.0f);
}

void AssemblyPanel::renderReplaced(const Assembly& assembly)
{
    ImGui::Spacing();
    section("Comes off the printer");
    if (assembly.replacedParts.empty())
    {
        wrapped("Nothing, or Pistachio could not tell which parts.");
        return;
    }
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

    ImGui::Separator();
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
