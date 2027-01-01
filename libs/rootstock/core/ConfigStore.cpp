#include "rootstock/core/ConfigStore.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <utility>

namespace {

    using Values = std::unordered_map<std::string, nlohmann::json>;

    // The section of a settings file that says what kind of file it is. Not a
    // namespace, although it is stored like one.
    constexpr const char* k_header = "header";
    constexpr const char* k_profiles = "profiles";

    // A file with profiles has version 2. In version 1 it had one value for each
    // setting, or one for each number behind the namespace.
    constexpr int k_plainVersion = 1;
    constexpr int k_profilesVersion = 2;

    std::string namespaceOf(const std::string& id)
    {
        return id.substr(0, id.find(':'));
    }

    std::string headerProblem(const nlohmann::json& content, const std::string& type, bool required)
    {
        const auto header = content.find(k_header);
        if (header == content.end()) return required ? "it has no header" : "";
        if (!header->is_object()) return "its header is not readable";

        const auto found = header->find("type");
        if (found == header->end() || !found->is_string()) return "its header has no type";
        if (*found != type) return "it is a file of type \"" + found->get<std::string>() + "\", not \"" + type + "\"";

        const auto version = header->find("version");
        if (version == header->end() || !version->is_number_integer()) return "its header has no version";
        if (version->get<int>() > k_profilesVersion) return "it was made by a newer version of the program";
        return "";
    }

    void readSections(const nlohmann::json& sections, Values& values)
    {
        for (const auto& [ns, settings] : sections.items())
        {
            if (ns == k_header || !settings.is_object()) continue;
            for (const auto& [key, value] : settings.items()) values[ns + ":" + key] = value;
        }
    }

    // The place in "toolheads.1.speed", for the namespace "toolheads", and the
    // namespace without it. 0 if there is none.
    std::size_t takePlace(const std::string& owned, std::string& ns)
    {
        const std::size_t start = owned.size() + 1;
        if (ns.size() <= start) return 0;
        const std::size_t end = (std::min)(ns.find('.', start), ns.size());
        const std::string number = ns.substr(start, end - start);
        if (number.empty() || number.size() > 4
            || !std::all_of(number.begin(), number.end(), [](unsigned char c) { return std::isdigit(c) != 0; })) return 0;
        ns.erase(owned.size(), end - owned.size());
        return std::stoul(number);
    }

    // "Voron 350" -> "voron-350"
    std::string idFromName(const std::string& name)
    {
        std::string id;
        for (const unsigned char c : name)
        {
            if (c < 128 && std::isalnum(c)) id += static_cast<char>(std::tolower(c));
            else if (!id.empty() && id.back() != '-') id += '-';
        }
        while (!id.empty() && id.back() == '-') id.pop_back();
        return id.empty() ? "profile" : id;
    }

    // Reads the file and sets file.problem. Returns false if there is no file.
    //
    // {
    //   "header": { "type": "toolhead", "name": "Toolheads", "version": 2 },
    //   "profiles": [ { "id": "revo-0-4", "name": "Revo 0.4", "settings": { "ns": { "key": value } } } ]
    // }
    //
    // The main file has no profiles, and its namespaces come right after the
    // header.
    bool readFile(ports::ConfigFileInfo& file, bool headerRequired, nlohmann::json& content)
    {
        file.problem.clear();
        std::error_code error;
        if (!std::filesystem::exists(file.path, error)) return false;

        std::ifstream in(file.path, std::ios::binary);
        content = nlohmann::json::parse(in, nullptr, /*allow_exceptions*/ false);
        if (!in.is_open()) file.problem = "it could not be opened";
        else if (!content.is_object()) file.problem = "it is not valid JSON";
        else file.problem = headerProblem(content, file.type, headerRequired);

        if (file.problem.empty() && content.contains(k_header)
            && content[k_header]["version"] == k_profilesVersion)
        {
            const auto profiles = content.find(k_profiles);
            const bool usable = profiles != content.end() && profiles->is_array() && !profiles->empty()
                && std::all_of(profiles->begin(), profiles->end(), [](const nlohmann::json& profile)
                    {
                        return profile.is_object() && profile.contains("id") && profile["id"].is_string()
                            && profile.contains("name") && profile["name"].is_string();
                    });
            if (!usable) file.problem = "its profiles are not readable";
        }

        if (!file.problem.empty())
            std::cout << "[Config] " << file.path << " is not used: " << file.problem << std::endl;
        return true;
    }

}

namespace core {

std::string ConfigStore::makeId(const std::string& ns, const std::string& key)
{
    return ns + ":" + key;
}

void ConfigStore::registerSetting(const ports::SettingInfo& info)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    const auto id = locate(info.ns, info.key).id;

    // If already registered, keep existing registered metadata but allow updating display/description/category/default.
    m_registry[id] = info;
    m_registry[id].ns = namespaceOf(id);

    // Ensure a default exists
    if (m_registry[id].defaultValue.is_null())
    {
        switch (m_registry[id].type)
        {
            case ports::SettingType::Bool:   m_registry[id].defaultValue = false; break;
            case ports::SettingType::Int:    m_registry[id].defaultValue = 0; break;
            case ports::SettingType::Float:  m_registry[id].defaultValue = 0.0; break;
            case ports::SettingType::String: m_registry[id].defaultValue = ""; break;
        }
    }
}
 

void ConfigStore::registerNamespace(const ports::NamespaceInfo& info)
{
    std::lock_guard<std::mutex> lock(m_mutex);

    // Upsert — if already registered, update metadata in place.
    // This lets a plugin re-register during hot-reload without losing
    // any child namespaces or settings that were registered independently.
    m_namespaces[info.ns] = info;

    // Auto-register all ancestor namespaces so the tree is always
    // navigable from the root even if callers only register leaf nodes.
    // e.g. registering "toolhead.0.nozzle" also ensures "toolhead.0"
    // and "toolhead" exist as navigable nodes.
    std::string cursor = info.ns;
    for (;;)
    {
        const auto dot = cursor.rfind('.');
        if (dot == std::string::npos)
            break;

        const std::string parent = cursor.substr(0, dot);

        // Only insert if not already registered — never overwrite
        // a namespace that was explicitly registered with display metadata.
        if (m_namespaces.find(parent) == m_namespaces.end())
        {
            ports::NamespaceInfo ancestor;
            ancestor.ns = parent;
            ancestor.parentNs = (parent.rfind('.') != std::string::npos)
                ? parent.substr(0, parent.rfind('.'))
                : "";
            ancestor.displayName = parent; // placeholder — caller can override
            ancestor.sortOrder = 0;
            m_namespaces[parent] = ancestor;
        }

        cursor = parent;
    }
}

void ConfigStore::removeNamespace(const std::string& ns)
{
    std::lock_guard<std::mutex> lock(m_mutex);

    // Remove the namespace itself
    m_namespaces.erase(ns);

    // Remove all descendant namespaces (prefix match: "toolhead.0." ...)
    const std::string prefix = ns + ".";
    for (auto it = m_namespaces.begin(); it != m_namespaces.end(); )
    {
        if (it->first.rfind(prefix, 0) == 0)
            it = m_namespaces.erase(it);
        else
            ++it;
    }

    // Remove all settings registered under this namespace or any descendant.
    // A setting id is "ns:key" so we match on "ns:" prefix or exact "ns" prefix.
    const std::string settingPrefix = ns + ":";
    const std::string settingChildPrefix = ns + ".";

    for (auto it = m_registry.begin(); it != m_registry.end(); )
    {
        const auto& id = it->first;
        if (id.rfind(settingPrefix, 0) == 0 ||
            it->second.ns.rfind(settingChildPrefix, 0) == 0 ||
            it->second.ns == ns)
        {
            // Also remove any stored values
            m_values.erase(id);
            it = m_registry.erase(it);
        }
        else
            ++it;
    }
}

bool ConfigStore::hasNamespace(const std::string& ns) const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_namespaces.find(ns) != m_namespaces.end();
}

ports::NamespaceInfo ConfigStore::getNamespace(const std::string& ns) const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    for (const auto& kv : m_namespaces) {

        if (kv.second.ns == ns) {
            return kv.second;
        }
    }
    return {};
}

std::vector<ports::NamespaceInfo> ConfigStore::listNamespaces() const
{
    std::lock_guard<std::mutex> lock(m_mutex);

    std::vector<ports::NamespaceInfo> out;
    out.reserve(m_namespaces.size());
    for (const auto& kv : m_namespaces)
        out.push_back(kv.second);

    // Sort by sortOrder first, then lexicographically by ns so the tree
    // renders consistently regardless of registration order.
    std::sort(out.begin(), out.end(),
        [](const ports::NamespaceInfo& a, const ports::NamespaceInfo& b)
        {
            if (a.sortOrder != b.sortOrder)
                return a.sortOrder < b.sortOrder;
            return a.ns < b.ns;
        });

    return out;
}
std::vector<ports::SettingInfo> ConfigStore::listSettingsInNamespace(
    const std::string& parentNs) const
{
    std::lock_guard<std::mutex> lock(m_mutex);

    std::vector<ports::SettingInfo> out;
    for (const auto& kv : m_registry)
    {
        if (kv.second.ns.rfind(parentNs,0) == 0)
            out.push_back(kv.second);
    }

 
    return out;
}

std::vector<ports::NamespaceInfo> ConfigStore::listChildNamespaces(
    const std::string& parentNs) const
{
    std::lock_guard<std::mutex> lock(m_mutex);

    std::vector<ports::NamespaceInfo> out;
    for (const auto& kv : m_namespaces)
    {
        if (kv.second.parentNs == parentNs)
            out.push_back(kv.second);
    }

    std::sort(out.begin(), out.end(),
        [](const ports::NamespaceInfo& a, const ports::NamespaceInfo& b)
        {
            if (a.sortOrder != b.sortOrder)
                return a.sortOrder < b.sortOrder;
            return a.ns < b.ns;
        });

    return out;
}

bool ConfigStore::has(const std::string& ns, const std::string& key) const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_registry.find(locate(ns, key).id) != m_registry.end();
}

std::optional<ports::SettingInfo> ConfigStore::get(const std::string& setting) const
{
    std::lock_guard<std::mutex> lock(m_mutex);
  
    std::optional<ports::SettingInfo> result = std::nullopt;

    for (const auto& kv : m_registry) {

        if (makeId(kv.second.ns, kv.second.key) == setting) {
            result = kv.second;
        }
    }

    return result;
}


nlohmann::json ConfigStore::get(const std::string& ns, const std::string& key) const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    const Location at = locate(ns, key);
    for (const PlacedValues* values : { &m_valuesForThisRun, &m_overrideValues })
    {
        const auto value = values->find({ at.place, at.id });
        if (value != values->end()) return value->second;
    }
    return valueOf(at, at.set ? &at.set->inPlace(at.place) : nullptr);
}

void ConfigStore::useOverrides(const nlohmann::json& values)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (values == m_overrides) return;

    m_overrides = values;
    m_overrideValues.clear();
    if (!values.is_object()) return;
    for (const auto& [ns, settings] : values.items())
    {
        if (!settings.is_object()) continue;
        for (const auto& [key, value] : settings.items())
        {
            const Location at = locate(ns, key);
            m_overrideValues[{ at.place, at.id }] = value;
        }
    }
}

void ConfigStore::setForThisRun(const std::string& ns, const std::string& key, const nlohmann::json& value)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    const Location at = locate(ns, key);
    m_valuesForThisRun[{ at.place, at.id }] = value;
}

void ConfigStore::set(const std::string& ns, const std::string& key, const nlohmann::json& value)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    const Location at = locate(ns, key);
    change(at, at.set ? at.set->inPlace(at.place).info.id : std::string{}, &value);
}

void ConfigStore::resetToDefault(const std::string& ns, const std::string& key)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    const Location at = locate(ns, key);
    change(at, at.set ? at.set->inPlace(at.place).info.id : std::string{}, nullptr);
}

nlohmann::json ConfigStore::getFrom(const std::string& profileId, const std::string& ns, const std::string& key) const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    const Location at = locate(ns, key);
    return valueOf(at, at.set ? at.set->find(profileId) : nullptr);
}

void ConfigStore::setIn(const std::string& profileId, const std::string& ns, const std::string& key, const nlohmann::json& value)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    change(locate(ns, key), profileId, &value);
}

void ConfigStore::resetIn(const std::string& profileId, const std::string& ns, const std::string& key)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    change(locate(ns, key), profileId, nullptr);
}

void ConfigStore::registerProfileDefault(const std::string& profileId, const std::string& ns, const std::string& key,
    const nlohmann::json& value)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (ProfileSet* set = profilesOf(fileFor(ns).type)) set->defaults[profileId][locate(ns, key).id] = value;
}

nlohmann::json ConfigStore::defaultIn(const std::string& profileId, const std::string& ns, const std::string& key) const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return defaultOf(locate(ns, key), profileId);
}

ConfigStore::Location ConfigStore::locate(const std::string& ns, const std::string& key) const
{
    Location at;
    std::string withoutPlace = ns;
    const auto& file = fileFor(ns);
    const auto set = m_profiles.find(file.type);
    if (set != m_profiles.end())
    {
        at.set = &set->second;
        for (const std::string& owned : file.namespaces)
            if (ns.rfind(owned + ".", 0) == 0) { at.place = takePlace(owned, withoutPlace); break; }
    }
    at.id = makeId(withoutPlace, key);
    return at;
}

nlohmann::json ConfigStore::defaultOf(const Location& at, const std::string& profileId) const
{
    if (at.set)
    {
        const auto ofProfile = at.set->defaults.find(profileId);
        if (ofProfile != at.set->defaults.end())
        {
            const auto value = ofProfile->second.find(at.id);
            if (value != ofProfile->second.end()) return value->second;
        }
    }
    const auto info = m_registry.find(at.id);
    // Unknown setting: return null (caller can decide)
    return info != m_registry.end() ? info->second.defaultValue : nlohmann::json(nullptr);
}

nlohmann::json ConfigStore::valueOf(const Location& at, const Profile* profile) const
{
    if (at.set && !profile) return nullptr;
    const Values& values = profile ? profile->values : m_values;
    const auto value = values.find(at.id);
    return value != values.end() ? value->second : defaultOf(at, profile ? profile->info.id : std::string{});
}

// Null, or the default, removes the value.
void ConfigStore::change(const Location& at, const std::string& profileId, const nlohmann::json* value)
{
    Values* values = &m_values;
    if (ProfileSet* set = profilesOf(fileFor(namespaceOf(at.id)).type))
    {
        Profile* profile = set->find(profileId);
        if (!profile) return;
        values = &profile->values;
    }

    const nlohmann::json defaultValue = defaultOf(at, profileId);
    if (!value || (!defaultValue.is_null() && *value == defaultValue)) values->erase(at.id);
    else (*values)[at.id] = *value;
}

ConfigStore::ProfileSet* ConfigStore::profilesOf(const std::string& type)
{
    const auto set = m_profiles.find(type);
    return set != m_profiles.end() ? &set->second : nullptr;
}

const ConfigStore::Profile* ConfigStore::ProfileSet::find(const std::string& id) const
{
    const auto found = std::find_if(profiles.begin(), profiles.end(),
        [&](const Profile& profile) { return profile.info.id == id; });
    return found != profiles.end() ? &*found : nullptr;
}

ConfigStore::Profile* ConfigStore::ProfileSet::find(const std::string& id)
{
    return const_cast<Profile*>(static_cast<const ProfileSet*>(this)->find(id));
}

const ConfigStore::Profile& ConfigStore::ProfileSet::inPlace(std::size_t place) const
{
    const Profile* profile = place < inUse.size() ? find(inUse[place]) : nullptr;
    return profile ? *profile : profiles.front();
}

std::string ConfigStore::ProfileSet::freeName(const std::string& name, const std::string& exceptId) const
{
    const auto taken = [&](const std::string& wanted)
        {
            return std::any_of(profiles.begin(), profiles.end(), [&](const Profile& profile)
                { return profile.info.name == wanted && profile.info.id != exceptId; });
        };
    std::string result = name;
    for (int number = 2; taken(result); ++number) result = name + " (" + std::to_string(number) + ")";
    return result;
}

ConfigStore::Profile& ConfigStore::ProfileSet::add(const std::string& name)
{
    const std::string freeProfileName = freeName(name);
    const std::string wanted = idFromName(freeProfileName);
    std::string id = wanted;
    for (int number = 2; find(id); ++number) id = wanted + "-" + std::to_string(number);
    profiles.push_back({ { id, freeProfileName }, {} });
    return profiles.back();
}

std::vector<ports::ProfileInfo> ConfigStore::listProfiles(const std::string& type) const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    std::vector<ports::ProfileInfo> out;
    const auto set = m_profiles.find(type);
    if (set != m_profiles.end())
        for (const Profile& profile : set->second.profiles) out.push_back(profile.info);
    return out;
}

std::vector<std::string> ConfigStore::profilesInUse(const std::string& type) const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    std::vector<std::string> out;
    const auto set = m_profiles.find(type);
    if (set == m_profiles.end()) return out;
    // Place 0 is always in use.
    for (std::size_t place = 0; place < (std::max)(set->second.inUse.size(), std::size_t(1)); ++place)
        out.push_back(set->second.inPlace(place).info.id);
    return out;
}

void ConfigStore::useProfiles(const std::string& type, const std::vector<std::string>& profileIds)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (ProfileSet* set = profilesOf(type)) set->inUse = profileIds;
}

std::string ConfigStore::addProfile(const std::string& type, const std::string& name, const std::string& copyOfId)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    ProfileSet* set = profilesOf(type);
    if (!set) return {};

    Values values;
    if (const Profile* original = set->find(copyOfId))
    {
        // With the defaults that only the original has.
        const auto defaults = set->defaults.find(copyOfId);
        if (defaults != set->defaults.end()) values = defaults->second;
        for (const auto& [id, value] : original->values) values[id] = value;
    }

    Profile& added = set->add(name.empty() ? "New profile" : name);
    added.values = std::move(values);
    return added.info.id;
}

void ConfigStore::renameProfile(const std::string& type, const std::string& profileId, const std::string& name)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    ProfileSet* set = profilesOf(type);
    Profile* profile = set ? set->find(profileId) : nullptr;
    if (profile && !name.empty()) profile->info.name = set->freeName(name, profileId);
}

bool ConfigStore::removeProfile(const std::string& type, const std::string& profileId)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    ProfileSet* set = profilesOf(type);
    const Profile* profile = set ? set->find(profileId) : nullptr;
    if (!profile || set->profiles.size() < 2) return false;
    set->profiles.erase(set->profiles.begin() + (profile - set->profiles.data()));
    return true;
}

std::shared_ptr<ports::IConfigPort> ConfigStore::snapshot() const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    auto copy = std::make_shared<ConfigStore>();
    copy->m_files = m_files;
    copy->m_namespaces = m_namespaces;
    copy->m_registry = m_registry;
    copy->m_values = m_values;
    copy->m_profiles = m_profiles;
    copy->m_overrides = m_overrides;
    copy->m_overrideValues = m_overrideValues;
    copy->m_valuesForThisRun = m_valuesForThisRun;
    return copy;
}

std::vector<ports::SettingInfo> ConfigStore::listSettings() const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    std::vector<ports::SettingInfo> out;
    out.reserve(m_registry.size());
    for (const auto& kv : m_registry)
        out.push_back(kv.second);

    std::sort(out.begin(), out.end(), [](const ports::SettingInfo& a, const ports::SettingInfo& b) {
        if (a.ns != b.ns) return a.ns < b.ns;
        return a.key < b.key;
    });

    return out;
}

std::vector<ports::SettingInfo> ConfigStore::listSettings(const std::string& ns) const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    std::vector<ports::SettingInfo> out;
    for (const auto& kv : m_registry)
    {
        if (kv.second.ns == ns)
            out.push_back(kv.second);
    }

    std::sort(out.begin(), out.end(), [](const ports::SettingInfo& a, const ports::SettingInfo& b) {
        return a.key < b.key;
    });

    return out;
}

const ports::ConfigFileInfo& ConfigStore::fileFor(const std::string& ns) const
{
    for (std::size_t i = 1; i < m_files.size(); ++i)
    {
        for (const std::string& owned : m_files[i].namespaces)
            if (ns == owned || ns.rfind(owned + ".", 0) == 0) return m_files[i];
    }
    return m_files.front();
}

bool ConfigStore::loadFromFile(const std::string& path)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    auto& file = m_files.front();
    file.path = path;

    nlohmann::json content;
    const bool found = readFile(file, /*headerRequired*/ false, content);
    if (!found || !file.problem.empty()) return false;

    m_values.clear();
    readSections(content, m_values);
    return true;
}

void ConfigStore::registerFile(const ports::ConfigFileInfo& info)
{
    std::lock_guard<std::mutex> lock(m_mutex);

    const auto known = std::find_if(m_files.begin(), m_files.end(),
        [&](const ports::ConfigFileInfo& file) { return file.type == info.type; });
    if (known != m_files.end()) return;

    m_files.push_back(info);
    auto& file = m_files.back();

    // What the main file has for this one. If this file can be read, these are
    // leftovers, and must not bring back what was deleted here.
    Values values;
    for (auto it = m_values.begin(); it != m_values.end(); )
    {
        if (&fileFor(namespaceOf(it->first)) != &file) { ++it; continue; }
        values[it->first] = std::move(it->second);
        it = m_values.erase(it);
    }

    nlohmann::json content;
    const bool usable = readFile(file, /*headerRequired*/ true, content) && file.problem.empty();

    if (file.firstProfiles.empty())
    {
        if (usable)
        {
            values.clear();
            readSections(content, values);
        }
        for (auto& [id, value] : values)
            if (&fileFor(namespaceOf(id)) == &file) m_values[id] = std::move(value);
        return;
    }

    ProfileSet& set = m_profiles[file.type];
    if (usable && content[k_header]["version"] == k_profilesVersion)
    {
        for (const nlohmann::json& saved : content[k_profiles])
        {
            // Only if the file was edited by hand.
            const std::string id = saved["id"].get<std::string>();
            if (set.find(id)) continue;

            Profile profile;
            profile.info = { id, set.freeName(saved["name"].get<std::string>()) };
            if (saved.contains("settings")) readSections(saved["settings"], profile.values);
            set.profiles.push_back(std::move(profile));
        }
        return;
    }

    for (const ports::ProfileInfo& first : file.firstProfiles) set.profiles.push_back({ first, {} });
    if (usable)
    {
        values.clear();
        readSections(content, values);
    }
    importNumbered(file, set, values);
}

// Values from before the file had profiles. The number behind the namespace
// becomes the position in the list, and the setting "name" becomes the name of
// the profile.
void ConfigStore::importNumbered(const ports::ConfigFileInfo& file, ProfileSet& set, const Values& values) const
{
    std::map<std::size_t, Values> numbered;
    for (const auto& [id, value] : values)
    {
        if (&fileFor(namespaceOf(id)) != &file) continue;
        const std::string ns = namespaceOf(id);
        const Location at = locate(ns, id.substr(ns.size() + 1));
        numbered[at.place][at.id] = value;
    }

    for (auto& [number, profileValues] : numbered)
    {
        std::string name;
        for (auto it = profileValues.begin(); it != profileValues.end(); )
        {
            if (it->first != makeId(namespaceOf(it->first), "name")) { ++it; continue; }
            if (it->second.is_string()) name = it->second.get<std::string>();
            it = profileValues.erase(it);
        }

        Profile* profile = nullptr;
        if (number < file.firstProfiles.size())
        {
            profile = &set.profiles[number];
            if (!name.empty() && name != profile->info.name)
            {
                profile->info.name = set.freeName(name, profile->info.id);
                const std::string id = idFromName(profile->info.name);
                if (!set.find(id)) profile->info.id = id;
            }
        }
        else profile = &set.add(!name.empty() ? name : file.displayName + " " + std::to_string(number + 1));
        profile->values = std::move(profileValues);
    }
}

bool ConfigStore::createMissingFiles() const
{
    std::lock_guard<std::mutex> lock(m_mutex);

    bool ok = true;
    for (std::size_t i = 1; i < m_files.size(); ++i)
    {
        std::error_code error;
        if (!std::filesystem::exists(m_files[i].path, error)) ok = writeFile(m_files[i]) && ok;
    }
    return ok;
}

std::vector<ports::ConfigFileInfo> ConfigStore::listFiles() const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_files;
}

std::string ConfigStore::fileTypeOf(const std::string& ns) const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return fileFor(ns).type;
}

bool ConfigStore::save() const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_files.front().path.empty()) return false;

    bool ok = true;
    for (std::size_t i = 1; i < m_files.size(); ++i)
        if (m_files[i].problem.empty()) ok = writeFile(m_files[i]) && ok;

    // Last, and not if another file failed: it can still have the only copy of
    // values that belong in that file.
    const auto& mainFile = m_files.front();
    return ok && (!mainFile.problem.empty() || writeFile(mainFile));
}

bool ConfigStore::writeFile(const ports::ConfigFileInfo& file) const
{
    // Registered settings use the stored value, or else the default. Values
    // that nobody registered are kept too.
    const auto sectionsOf = [&](const ProfileSet* set, const Profile* profile)
        {
            nlohmann::json sections = nlohmann::json::object();
            for (const auto& [id, info] : m_registry)
                if (&fileFor(info.ns) == &file) sections[info.ns][info.key] = valueOf({ id, set, 0 }, profile);
            for (const auto& [id, value] : profile ? profile->values : m_values)
            {
                const std::string ns = namespaceOf(id);
                if (m_registry.count(id) || &fileFor(ns) != &file) continue;
                sections[ns][id.substr(ns.size() + 1)] = value;
            }
            return sections;
        };

    // Ordered, to keep the header at the top.
    nlohmann::ordered_json out;
    const auto set = m_profiles.find(file.type);
    const bool hasProfiles = set != m_profiles.end();
    out[k_header] = { { "type", file.type }, { "name", file.displayName },
        { "version", hasProfiles ? k_profilesVersion : k_plainVersion } };
    if (hasProfiles)
    {
        out[k_profiles] = nlohmann::ordered_json::array();
        for (const Profile& profile : set->second.profiles)
        {
            nlohmann::ordered_json saved;
            saved["id"] = profile.info.id;
            saved["name"] = profile.info.name;
            saved["settings"] = sectionsOf(&set->second, &profile);
            out[k_profiles].push_back(std::move(saved));
        }
    }
    else
    {
        const nlohmann::json sections = sectionsOf(nullptr, nullptr);
        for (const auto& [ns, settings] : sections.items()) out[ns] = settings;
    }
    const std::string text = out.dump(2);

    {
        std::ifstream in(file.path, std::ios::binary);
        const std::string current{ std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>() };
        if (in && current == text) return true;
    }

    // Through a second file, so that a crash can't leave half a file.
    const std::string temporary = file.path + ".tmp";
    {
        std::ofstream stream(temporary, std::ios::binary | std::ios::trunc);
        stream << text;
        stream.close();
        if (!stream) return false;
    }
    std::error_code error;
    std::filesystem::rename(temporary, file.path, error);
    if (error) std::cout << "[Config] could not write " << file.path << ": " << error.message() << std::endl;
    return !error;
}

} // namespace core
