#include "adapters/ui/plugins/ApplicationUiPlugin/PartSearch.h"

#include "adapters/ui/IconsFontAwesome5.h"

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cstdio>
#include <iterator>

namespace {

    constexpr int k_minCharacters = 2;

    char toLower(char c)
    {
        return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
    }

}

bool PartSearch::renderBox(std::optional<bool> anyVisible)
{
    char buf[128] = {};
    std::snprintf(buf, sizeof(buf), "%s", m_text.c_str());

    bool isChanged = false;
    bool isToggled = false;
    const ImVec2 buttonSize(ImGui::GetFrameHeight(), 0.0f);
    const float eyeWidth = buttonSize.x * 1.4f;   // the icon is wider than a letter
    const float spacing = ImGui::GetStyle().ItemInnerSpacing.x;
    ImGui::SetNextItemWidth(m_text.empty() ? -1.0f : -(eyeWidth + buttonSize.x + spacing * 2.0f));
    if (ImGui::InputTextWithHint("##search", "Search parts", buf, sizeof(buf)))
    {
        m_text = buf;
        isChanged = true;
    }
    else if (!m_text.empty())
    {
        ImGui::SameLine(0.0f, spacing);
        const bool isHiding = anyVisible.value_or(true);
        ImGui::BeginDisabled(!anyVisible);
        isToggled = ImGui::Button(isHiding ? ICON_FA_EYE "###toggle_found" : ICON_FA_EYE_SLASH "###toggle_found",
            ImVec2(eyeWidth, 0.0f));
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip(isHiding ? "Hide all found parts on the plates, and don't slice them"
                : "Show all found parts on the plates");

        ImGui::SameLine(0.0f, spacing);
        if (ImGui::Button("X##clear_search", buttonSize))
        {
            m_text.clear();
            isChanged = true;
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Clear the search and show all parts");
    }
    if (!isChanged) return isToggled;

    m_nested.clear();
    m_wanted.clear();
    if (ImTextCountCharsFromUtf8(m_text.c_str(), nullptr) < k_minCharacters) return false;
    std::transform(m_text.begin(), m_text.end(), std::back_inserter(m_wanted), toLower);
    return false;
}

bool PartSearch::matches(const std::string& name) const
{
    return std::search(name.begin(), name.end(), m_wanted.begin(), m_wanted.end(),
        [](char a, char b) { return toLower(a) == b; }) != name.end();
}

bool PartSearch::finds(const domain::v1::Project& project, const domain::v1::ModelCache& models)
{
    return std::any_of(project.buildPlates.begin(), project.buildPlates.end(),
        [&](const domain::v1::BuildPlate* plate) { return plate && finds(*plate, models); });
}

bool PartSearch::finds(const domain::v1::BuildPlate& plate, const domain::v1::ModelCache& models)
{
    return std::any_of(plate.modelInstances.begin(), plate.modelInstances.end(),
        [&](const auto& instance) { return instance && finds(*instance, models); });
}

bool PartSearch::finds(const domain::v1::ModelInstance& instance, const domain::v1::ModelCache& models)
{
    if (matches(instance.name)) return true;
    const auto model = models.getModel(instance.modelHash);
    return model && nestedFinds(model->mesh);
}

bool PartSearch::finds(const domain::v1::ProjectFolder& folder) const
{
    return std::any_of(folder.importedAssets.begin(), folder.importedAssets.end(),
            [&](const auto& asset) { return matches(asset->name); })
        || std::any_of(folder.folders.begin(), folder.folders.end(),
            [&](const domain::v1::ProjectFolder& sub) { return finds(sub); });
}

const PartSearch::NestedFinds* PartSearch::nestedFinds(const std::shared_ptr<domain::v1::Mesh>& mesh)
{
    if (!mesh || mesh->parts.empty()) return nullptr;

    NestedFinds& finds = m_nested[mesh.get()];
    if (finds.mesh.lock() != mesh)
    {
        const auto& parts = mesh->parts;
        finds = { mesh, {}, std::vector<bool>(parts.size()) };
        // From the end, because a part comes before the parts in it.
        for (size_t i = parts.size(); i-- > 0;)
        {
            if (matches(parts[i].name))
            {
                finds.found.push_back(static_cast<int>(i));
                finds.shown[i] = true;
            }
            if (finds.shown[i] && parts[i].parent >= 0) finds.shown[parts[i].parent] = true;
        }
    }
    return finds.found.empty() ? nullptr : &finds;
}
