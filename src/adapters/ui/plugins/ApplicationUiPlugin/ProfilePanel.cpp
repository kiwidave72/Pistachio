#include "adapters/ui/plugins/ApplicationUiPlugin/ProfilePanel.h"

#include "adapters/ui/ColourUtils.h"
#include "adapters/ui/IconsFontAwesome5.h"
#include "ports/ProjectProfiles.h"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>

namespace {

    const ImVec4 k_overriddenColour(1.0f, 0.78f, 0.35f, 1.0f);

    // A rectangle in the colour of a filament, in front of its name. The name
    // starts with colourSpace(), to leave room for it.
    ImVec2 colourSize()
    {
        const float height = ImGui::GetFontSize() * 0.8f;
        return ImVec2(height * 1.6f, height);
    }

    std::string colourSpace()
    {
        const float width = colourSize().x + ImGui::GetStyle().ItemInnerSpacing.x;
        return std::string(static_cast<size_t>(std::ceil(width / ImGui::CalcTextSize(" ").x)), ' ');
    }

    // textStart is the top left of the text line.
    void drawColour(ImDrawList& drawList, ImVec2 textStart, const ImVec4& colour)
    {
        const ImVec2 size = colourSize();
        const ImVec2 min(textStart.x, textStart.y + (ImGui::GetFontSize() - size.y) * 0.5f);
        const ImVec2 max(min.x + size.x, min.y + size.y);
        drawList.AddRectFilled(min, max, ImGui::GetColorU32(colour), 2.0f);
        // So that a dark colour shows too.
        drawList.AddRect(min, max, ImGui::GetColorU32(ImVec4(1.0f, 1.0f, 1.0f, 0.4f)), 2.0f);
    }

    // Picked in the lists at the top, or what decides which lists there are.
    bool isPickedAbove(const ports::SettingInfo& setting)
    {
        return (setting.ns == ports::k_printerSettings && setting.key == ports::k_toolheadCount)
            || (setting.ns == ports::k_toolheadSettings && setting.key == "filament");
    }

    std::string valueText(const nlohmann::json& value)
    {
        if (value.is_string()) return value.get<std::string>();
        if (value.is_boolean()) return value.get<bool>() ? "on" : "off";
        if (!value.is_number_float()) return value.dump();
        char text[32];
        snprintf(text, sizeof(text), "%g", value.get<double>());
        return text;
    }

    // Without the digits that a float adds, such as 0.30000001192092896.
    double rounded(float value)
    {
        return std::round(static_cast<double>(value) * 10000.0) / 10000.0;
    }

    // Returns true if the value was changed in this frame.
    bool editValue(const ports::SettingInfo& setting, nlohmann::json& value)
    {
        using ports::SettingType;
        switch (setting.type)
        {
        case SettingType::Bool:
        {
            bool on = value.is_boolean() && value.get<bool>();
            if (!ImGui::Checkbox("##value", &on)) return false;
            value = on;
            return true;
        }
        case SettingType::Int:
        {
            int number = value.is_number() ? value.get<int>() : 0;
            if (!ImGui::DragInt("##value", &number, 0.2f)) return false;
            value = number;
            return true;
        }
        case SettingType::Float:
        {
            float number = value.is_number() ? value.get<float>() : 0.0f;
            if (!ImGui::DragFloat("##value", &number, 0.01f)) return false;
            value = rounded(number);
            return true;
        }
        case SettingType::Colour:
        {
            ImVec4 colour = utils::hexToImVec4(value.is_string() ? value.get<std::string>() : std::string());
            if (!ImGui::ColorEdit4("##value", &colour.x, ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaBar))
                return false;
            value = utils::imVec4ToHex(colour);
            return true;
        }
        case SettingType::String:
        {
            char text[256];
            snprintf(text, sizeof(text), "%s", value.is_string() ? value.get<std::string>().c_str() : "");
            if (!ImGui::InputText("##value", text, sizeof(text))) return false;
            value = std::string(text);
            return true;
        }
        default:
            ImGui::TextDisabled("%s", valueText(value).c_str());
            return false;
        }
    }

} // namespace

void ProfilePanel::render(ImVec2 topLeft, float maxWidth, float height)
{
    if (m_edit) m_edit->isShown = false;

    const domain::v1::Project* project = m_ctx.navigation().currentProject();
    const std::string title = !project || project->name.empty() ? "Profile" : "Profile of " + project->name;
    if (m_panel.begin(topLeft, maxWidth, height, title))
    {
        const float buttonHeight = ImGui::GetFrameHeight() * 1.4f;
        ImGui::BeginChild("##profile", ImVec2(0, -(buttonHeight + ImGui::GetStyle().ItemSpacing.y)), true);
        if (project)
        {
            const domain::v1::ProjectProfile used = ports::completeProfile(*m_ctx.config, project->profile);
            renderChoices(*project, used);
            ImGui::Spacing();

            // The groups together, and the ones without a group first.
            std::vector<ports::SettingInfo> settings = m_ctx.config->listSettings();
            std::stable_sort(settings.begin(), settings.end(),
                [](const ports::SettingInfo& a, const ports::SettingInfo& b) { return a.group < b.group; });

            renderSection(*project, { "Print", ports::k_printProfile, used.print }, settings);
            for (size_t place = 0; place < used.toolheads.size(); ++place)
            {
                const std::string number = used.toolheads.size() == 1 ? "" : " T" + std::to_string(place);
                const std::string filament = used.filaments[place].empty()
                    ? ports::filamentOf(*m_ctx.config, used.toolheads[place]) : used.filaments[place];
                renderSection(*project, { "Toolhead" + number, ports::k_toolheadProfile, used.toolheads[place], place }, settings);
                renderSection(*project, { "Filament" + number, ports::k_filamentProfile, filament, place }, settings);
            }
            renderSection(*project, { "Printer", ports::k_printerProfile, used.printer }, settings);
        }
        else ImGui::TextDisabled("No project loaded.");
        ImGui::EndChild();

        renderSliceButton();
        m_panel.end();
    }

    // Its project, section or panel is gone before the edit was done.
    if (m_edit && !m_edit->isShown) finishEdit();
    if (m_pendingChange) std::exchange(m_pendingChange, nullptr)();
}

void ProfilePanel::change(const domain::v1::Project& project, const domain::v1::ProjectProfile& profile)
{
    m_pendingChange = [this, id = project.Id, profile]() { m_actions.setProjectProfile(id, profile); };
}

// The lists to pick the profiles from.
void ProfilePanel::renderChoices(const domain::v1::Project& project, const domain::v1::ProjectProfile& used)
{
    const ports::IConfigPort& config = *m_ctx.config;

    // The first choice of a list, which is no profile of its own.
    struct Default
    {
        std::string name;
        std::string id;   // of the profile that it stands for
        bool isMissing = false;
    };

    size_t place = 0;   // of the toolhead whose lists are drawn
    const float left = ImGui::GetCursorPosX();
    const auto pick = [&](const char* label, const char* type, const std::string& chosen, const std::string& usedId,
        const std::optional<Default>& byDefault, auto choose)
        {
            const auto profiles = config.listProfiles(type);

            const bool usesDefault = byDefault && chosen.empty();
            std::string current = usesDefault ? byDefault->name : std::string();
            for (const auto& profile : profiles)
                if (profile.id == usedId) current = profile.name;
            const bool chosenIsMissing = !chosen.empty() && chosen != usedId;
            if (chosenIsMissing) current = chosen + " is missing";
            const bool isMissing = chosenIsMissing || (usesDefault && byDefault->isMissing);

            // Only filaments have a colour.
            const auto colourOf = [&](const std::string& id) -> std::optional<ImVec4>
                {
                    if (std::string(type) != ports::k_filamentProfile) return std::nullopt;
                    const nlohmann::json colour = config.getFrom(id, ports::k_filamentSettings, "colour");
                    if (!colour.is_string()) return std::nullopt;
                    return utils::hexToImVec4(colour.get<std::string>());
                };
            auto currentColour = isMissing ? std::nullopt : colourOf(usesDefault ? byDefault->id : usedId);
            if (currentColour)
            {
                const nlohmann::json overridden = ports::overrideOf(project.profile,
                    ports::namespaceInPlace(ports::k_filamentSettings, place), "colour");
                if (overridden.is_string()) currentColour = utils::hexToImVec4(overridden.get<std::string>());
            }
            if (currentColour) current = colourSpace() + current;

            ImGui::PushID(label);
            ImGui::AlignTextToFramePadding();
            ImGui::TextDisabled("%s", label);
            ImGui::SameLine(left + ImGui::CalcTextSize("Toolhead T0  ").x);
            ImGui::SetNextItemWidth(-1.0f);
            if (isMissing) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.45f, 0.35f, 1.0f));
            // An open list is a window of its own.
            ImDrawList& panelDrawList = *ImGui::GetWindowDrawList();
            const ImVec2 listStart = ImGui::GetCursorScreenPos();
            const ImVec2 padding = ImGui::GetStyle().FramePadding;
            const bool isOpen = ImGui::BeginCombo("##pick", current.c_str());
            if (isMissing) ImGui::PopStyleColor();
            if (currentColour)
                drawColour(panelDrawList, ImVec2(listStart.x + padding.x, listStart.y + padding.y), *currentColour);
            if (isOpen)
            {
                const auto choice = [&](const std::string& id, const std::string& name, const std::optional<ImVec4>& colour)
                {
                    const bool isChosen = !chosenIsMissing && id == usedId;
                    const ImVec2 start = ImGui::GetCursorScreenPos();
                    const std::string text = (colour ? colourSpace() : std::string()) + name + "###" + id;
                    const bool isClicked = ImGui::Selectable(text.c_str(), isChosen);
                    if (colour) drawColour(*ImGui::GetWindowDrawList(), start, *colour);
                    if (isClicked && !isChosen)
                    {
                        // Only this choice changes, so that another missing
                        // profile is not replaced without being noticed.
                        domain::v1::ProjectProfile next = project.profile;
                        choose(next, id);
                        this->change(project, next);
                    }
                    if (isChosen) ImGui::SetItemDefaultFocus();
                };
                if (byDefault) choice("", byDefault->name, colourOf(byDefault->id));
                for (const auto& profile : profiles) choice(profile.id, profile.name, colourOf(profile.id));
                ImGui::EndCombo();
            }
            else if (isMissing && ImGui::IsItemHovered())
                ImGui::SetTooltip("This profile is not in the settings. Pick another one to slice this project");
            ImGui::PopID();
        };

    // Which filament a toolhead has when the project does not pick another one.
    const auto filamentOfToolhead = [&](const std::string& toolheadId) -> Default
        {
            const std::string id = ports::filamentOf(config, toolheadId);
            for (const auto& filament : config.listProfiles(ports::k_filamentProfile))
                if (filament.id == id) return { filament.name + " (from toolhead)", id };
            return { id + " is missing (from toolhead)", id, true };
        };
    const auto chosenIn = [](const std::vector<std::string>& ids, size_t place)
        {
            return place < ids.size() ? ids[place] : std::string();
        };
    const auto setIn = [](std::vector<std::string>& ids, size_t place, const std::string& id)
        {
            if (ids.size() <= place) ids.resize(place + 1);
            ids[place] = id;
        };

    pick("Printer", ports::k_printerProfile, project.profile.printer, used.printer, std::nullopt,
        [](domain::v1::ProjectProfile& profile, const std::string& id) { profile.printer = id; });
    for (place = 0; place < used.toolheads.size(); ++place)
    {
        const std::string number = used.toolheads.size() == 1 ? "" : " T" + std::to_string(place);
        pick(("Toolhead" + number).c_str(), ports::k_toolheadProfile,
            chosenIn(project.profile.toolheads, place), used.toolheads[place], std::nullopt,
            [&](domain::v1::ProjectProfile& profile, const std::string& id) { setIn(profile.toolheads, place, id); });
        pick(("Filament" + number).c_str(), ports::k_filamentProfile,
            chosenIn(project.profile.filaments, place), used.filaments[place],
            filamentOfToolhead(used.toolheads[place]),
            [&](domain::v1::ProjectProfile& profile, const std::string& id) { setIn(profile.filaments, place, id); });
    }
    pick("Print", ports::k_printProfile, project.profile.print, used.print, std::nullopt,
        [](domain::v1::ProjectProfile& profile, const std::string& id) { profile.print = id; });
}

void ProfilePanel::renderSection(const domain::v1::Project& project, const Section& section,
    const std::vector<ports::SettingInfo>& settings)
{
    std::vector<const ports::SettingInfo*> shown;
    int overridden = 0;
    for (const ports::SettingInfo& setting : settings)
    {
        if (setting.type == ports::SettingType::NamespaceSetting || isPickedAbove(setting)
            || m_ctx.config->fileTypeOf(setting.ns) != section.type) continue;
        shown.push_back(&setting);
        if (!ports::overrideOf(project.profile, ports::namespaceInPlace(setting.ns, section.place), setting.key).is_null())
            ++overridden;
    }

    const std::string title = section.title
        + (overridden > 0 ? "  (" + std::to_string(overridden) + " changed)" : "") + "###" + section.title;
    const bool isPrint = section.type == std::string(ports::k_printProfile);
    if (overridden > 0) ImGui::PushStyleColor(ImGuiCol_Text, k_overriddenColour);
    const bool isOpen = ImGui::CollapsingHeader(title.c_str(), isPrint ? ImGuiTreeNodeFlags_DefaultOpen : 0);
    if (overridden > 0) ImGui::PopStyleColor();
    if (!isOpen) return;

    ImGui::PushID(section.title.c_str());
    std::string group;
    for (const ports::SettingInfo* setting : shown)
    {
        if (setting->group != group) ImGui::TextDisabled("%s", setting->group.c_str());
        group = setting->group;
        renderSetting(project, section, *setting);
    }

    if (overridden > 0 && ImGui::SmallButton("Reset all"))
    {
        domain::v1::ProjectProfile next = project.profile;
        for (const ports::SettingInfo* setting : shown)
            ports::setOverride(next, ports::namespaceInPlace(setting->ns, section.place), setting->key, nullptr);
        change(project, next);
    }
    ImGui::PopID();
    ImGui::Spacing();
}

void ProfilePanel::renderSetting(const domain::v1::Project& project, const Section& section,
    const ports::SettingInfo& setting)
{
    const std::string ns = ports::namespaceInPlace(setting.ns, section.place);
    const nlohmann::json profileValue = m_ctx.config->getFrom(section.profileId, setting.ns, setting.key);
    const nlohmann::json overridden = ports::overrideOf(project.profile, ns, setting.key);
    const bool isEdited = m_edit && m_edit->projectId == project.Id && m_edit->ns == ns && m_edit->key == setting.key;
    const bool isOverridden = !overridden.is_null();

    ImGui::PushID((ns + ":" + setting.key).c_str());

    const float width = ImGui::GetContentRegionAvail().x;
    const float left = ImGui::GetCursorPosX();
    const float resetWidth = ImGui::GetFrameHeight();
    const float valueStart = left + width * 0.52f;

    // The name stops where the value starts.
    ImGui::AlignTextToFramePadding();
    const ImVec2 nameStart = ImGui::GetCursorScreenPos();
    ImGui::PushClipRect(nameStart, ImVec2(nameStart.x + valueStart - left - 4.0f, nameStart.y + ImGui::GetFrameHeight()), true);
    if (isOverridden) ImGui::TextColored(k_overriddenColour, "%s", setting.displayName.c_str());
    else ImGui::TextUnformatted(setting.displayName.c_str());
    ImGui::PopClipRect();
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s%s%s\nIn the profile: %s", setting.displayName.c_str(), setting.description.empty() ? "" : "\n",
            setting.description.c_str(), valueText(profileValue).c_str());

    ImGui::SameLine(valueStart);
    ImGui::SetNextItemWidth(left + width - resetWidth - ImGui::GetStyle().ItemInnerSpacing.x - valueStart);
    nlohmann::json value = isEdited ? m_edit->value : isOverridden ? overridden : profileValue;
    if (editValue(setting, value)) m_edit = Edit{ project.Id, ns, setting.key, value, profileValue };
    // The colour picker is a window of its own.
    const bool isBusy = setting.type == ports::SettingType::Colour ? ImGui::IsAnyItemActive() : ImGui::IsItemActive();

    if (m_edit && m_edit->projectId == project.Id && m_edit->ns == ns && m_edit->key == setting.key)
    {
        m_edit->isShown = true;
        if (!isBusy) finishEdit();
    }
    else if (isOverridden)
    {
        ImGui::SameLine(left + width - resetWidth);
        if (ImGui::Button(ICON_FA_UNDO, ImVec2(resetWidth, 0)))
        {
            domain::v1::ProjectProfile next = project.profile;
            ports::setOverride(next, ns, setting.key, nullptr);
            change(project, next);
        }
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Back to the value in the profile: %s", valueText(profileValue).c_str());
    }
    ImGui::PopID();
}

// Makes the new value an override, or removes the override if it is the value
// of the profile.
void ProfilePanel::finishEdit()
{
    m_pendingChange = [this, edit = *std::exchange(m_edit, std::nullopt)]()
        {
            std::optional<domain::v1::ProjectProfile> next;
            m_ctx.workspace->read([&](const domain::v1::Workspace& ws)
                {
                    for (const auto* project : ws.projects)
                        if (project && project->Id == edit.projectId) next = project->profile;
                });
            if (!next) return;

            const domain::v1::ProjectProfile before = *next;
            ports::setOverride(*next, edit.ns, edit.key, edit.value == edit.profileValue ? nlohmann::json(nullptr) : edit.value);
            if (*next != before) m_actions.setProjectProfile(edit.projectId, *next);
        };
}

// The same as Slice in the ribbon.
void ProfilePanel::renderSliceButton()
{
    if (ImGui::Button(ICON_FA_CUBES "  Slice", ImVec2(-1.0f, ImGui::GetFrameHeight() * 1.4f)))
        m_pendingChange = [this, before = std::exchange(m_pendingChange, nullptr)]()
            {
                if (before) before();
                m_actions.slice();
            };
    if (!ImGui::IsItemHovered()) return;
    if (const auto* plate = m_ctx.navigation().currentBuildPlate())
        ImGui::SetTooltip("Slice %s with this profile", plate->name.empty() ? "the build plate" : plate->name.c_str());
}
