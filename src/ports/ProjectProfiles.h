#pragma once

// -----------------------------------------------------------------------
// ProjectProfiles.h
//
// A project has one profile: a printer, a toolhead for each place that the
// printer has, and a print profile. The filament comes with the toolhead, but
// the project can use another one. It can also override single settings.
// The settings follow it: after useProfile(), IConfigPort gives the values of
// that printer, those toolheads and that print profile.
// -----------------------------------------------------------------------

#include "domain/WorkspaceStore.h"
#include "ports/BedSize.h"
#include "rootstock/core/IConfigPort.h"

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

namespace ports {

    // The types of the profile files.
    inline constexpr const char* k_printerProfile = "printer";
    inline constexpr const char* k_toolheadProfile = "toolhead";
    inline constexpr const char* k_filamentProfile = "filament";
    inline constexpr const char* k_printProfile = "print";

    // Without a place. "slicer.toolheads.1.generalSettings" is the one in T1.
    inline constexpr const char* k_toolheadSettings = "slicer.toolheads.generalSettings";
    inline constexpr const char* k_filamentSettings = "filament.Settings.generalSettings";

    inline constexpr const char* k_toolheadCount = "toolhead.count";
    inline constexpr int k_maxToolheads = 16;

    inline bool profileExists(const IConfigPort& config, const char* type, const std::string& id)
    {
        const auto profiles = config.listProfiles(type);
        return std::any_of(profiles.begin(), profiles.end(), [&](const ProfileInfo& profile) { return profile.id == id; });
    }

    // How many toolheads the printer has places for.
    inline int toolheadCount(const IConfigPort& config, const std::string& printerId)
    {
        const nlohmann::json count = config.getFrom(printerId, k_printerSettings, k_toolheadCount);
        return count.is_number_integer() ? std::clamp(count.get<int>(), 1, k_maxToolheads) : 1;
    }

    // The id of the filament that is assigned to a toolhead.
    inline std::string filamentOf(const IConfigPort& config, const std::string& toolheadId)
    {
        const nlohmann::json filament = config.getFrom(toolheadId, k_toolheadSettings, "filament");
        return filament.is_string() ? filament.get<std::string>() : std::string{};
    }

    // The profile to work with: the project's own, with the first profile of
    // its type for each one that is not chosen or no longer exists, and as many
    // toolheads as the printer has places for. Without a filament that no longer
    // exists, so with the toolhead's own.
    inline domain::v1::ProjectProfile completeProfile(const IConfigPort& config, domain::v1::ProjectProfile profile)
    {
        const auto complete = [&](const char* type, std::string& id)
            {
                const auto profiles = config.listProfiles(type);
                if (!profiles.empty() && std::none_of(profiles.begin(), profiles.end(),
                    [&](const ProfileInfo& known) { return known.id == id; })) id = profiles.front().id;
            };
        complete(k_printerProfile, profile.printer);
        complete(k_printProfile, profile.print);
        profile.toolheads.resize(toolheadCount(config, profile.printer));
        for (std::string& toolhead : profile.toolheads) complete(k_toolheadProfile, toolhead);
        profile.filaments.resize(profile.toolheads.size());
        for (std::string& filament : profile.filaments)
            if (!profileExists(config, k_filamentProfile, filament)) filament.clear();
        return profile;
    }

    // The namespace of a setting for the toolhead in a place, or its filament:
    // "slicer.toolheads.generalSettings" -> "slicer.toolheads.1.generalSettings".
    // The other profiles have no places, and keep their namespace.
    inline std::string namespaceInPlace(const std::string& ns, size_t place)
    {
        for (const std::string owned : { "slicer.toolheads.", "filament.Settings." })
            if (ns.rfind(owned, 0) == 0) return owned + std::to_string(place) + "." + ns.substr(owned.size());
        return ns;
    }

    // Null if the project does not override it.
    inline nlohmann::json overrideOf(const domain::v1::ProjectProfile& profile, const std::string& ns, const std::string& key)
    {
        const auto settings = profile.overrides.find(ns);
        if (settings == profile.overrides.end() || !settings->is_object()) return nullptr;
        const auto value = settings->find(key);
        return value != settings->end() ? *value : nlohmann::json(nullptr);
    }

    // Null removes the override.
    inline void setOverride(domain::v1::ProjectProfile& profile, const std::string& ns, const std::string& key,
        const nlohmann::json& value)
    {
        if (!value.is_null()) { profile.overrides[ns][key] = value; return; }
        if (!profile.overrides.contains(ns)) return;
        profile.overrides[ns].erase(key);
        if (profile.overrides[ns].empty()) profile.overrides.erase(ns);
    }

    // The bed of a project, which does not have to be the one in use.
    inline glm::vec2 bedSize(const IConfigPort& config, const domain::v1::ProjectProfile& profile)
    {
        const std::string printer = completeProfile(config, profile).printer;
        const auto size = [&](const char* key)
            {
                const nlohmann::json value = overrideOf(profile, k_printerSettings, key);
                return bedSizeSetting(value.is_null() ? config.getFrom(printer, k_printerSettings, key) : value, 350.0f);
            };
        return { size("bed.size.X"), size("bed.size.Y") };
    }

    // The ids of the profiles that the project uses and that do not exist here,
    // with the filaments that are used.
    // A workspace from another computer can have them.
    inline std::vector<std::string> missingProfiles(const IConfigPort& config, const domain::v1::ProjectProfile& profile)
    {
        std::vector<std::string> missing;
        const auto check = [&](const char* type, const std::string& id)
            {
                if (!id.empty() && !profileExists(config, type, id)) missing.push_back(id);
            };
        check(k_printerProfile, profile.printer);
        const std::vector<std::string> used = completeProfile(config, profile).toolheads;
        for (size_t place = 0; place < used.size(); ++place)
        {
            if (place < profile.toolheads.size()) check(k_toolheadProfile, profile.toolheads[place]);
            const bool hasOther = place < profile.filaments.size() && !profile.filaments[place].empty();
            check(k_filamentProfile, hasOther ? profile.filaments[place] : filamentOf(config, used[place]));
        }
        check(k_printProfile, profile.print);
        return missing;
    }

    // Makes the settings those of this profile.
    inline void useProfile(IConfigPort& config, const domain::v1::ProjectProfile& chosen)
    {
        const domain::v1::ProjectProfile profile = completeProfile(config, chosen);
        std::vector<std::string> filaments = profile.filaments;
        for (size_t place = 0; place < filaments.size(); ++place)
            if (filaments[place].empty()) filaments[place] = filamentOf(config, profile.toolheads[place]);
        config.useProfiles(k_printerProfile, { profile.printer });
        config.useProfiles(k_toolheadProfile, profile.toolheads);
        config.useProfiles(k_filamentProfile, filaments);
        config.useProfiles(k_printProfile, { profile.print });
        config.useOverrides(profile.overrides);
    }

    // The profile that the settings follow now, without the overrides.
    inline domain::v1::ProjectProfile usedProfile(const IConfigPort& config)
    {
        const auto first = [&](const char* type)
            {
                const auto used = config.profilesInUse(type);
                return used.empty() ? std::string{} : used.front();
            };
        domain::v1::ProjectProfile profile = completeProfile(config,
            { first(k_printerProfile), config.profilesInUse(k_toolheadProfile), {}, first(k_printProfile), nlohmann::json::object() });

        const std::vector<std::string> filaments = config.profilesInUse(k_filamentProfile);
        for (size_t place = 0; place < profile.toolheads.size() && place < filaments.size(); ++place)
        {
            const std::string own = filamentOf(config, profile.toolheads[place]);
            if (filaments[place] != own && profileExists(config, k_filamentProfile, own))
                profile.filaments[place] = filaments[place];
        }
        return profile;
    }

    // The profile of the project that a build plate is in.
    inline domain::v1::ProjectProfile profileOfPlate(const domain::v1::WorkspaceStore& store, const std::string& buildPlateId)
    {
        domain::v1::ProjectProfile profile;
        store.read([&](const domain::v1::Workspace& ws)
            {
                for (const auto* project : ws.projects)
                {
                    if (!project) continue;
                    for (const auto* plate : project->buildPlates)
                        if (plate && plate->Id == buildPlateId) { profile = project->profile; return; }
                }
            });
        return profile;
    }

    // A copy of the settings for slicing a build plate, with the profile of its
    // project. It stays the same when another project is selected or a setting
    // is changed while slicing.
    inline std::shared_ptr<IConfigPort> settingsForPlate(const IConfigPort& config,
        const domain::v1::WorkspaceStore& store, const std::string& buildPlateId)
    {
        std::shared_ptr<IConfigPort> settings = config.snapshot();
        useProfile(*settings, profileOfPlate(store, buildPlateId));
        return settings;
    }

} // namespace ports
