#include "rootstock/core/ConfigStore.h"

#include <algorithm>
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
    constexpr int k_fileVersion = 1;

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
        if (version->get<int>() > k_fileVersion) return "it was made by a newer version of the program";
        return "";
    }

    // Reads the values in the file and sets file.problem. Returns false if
    // there is no file.
    //
    // {
    //   "header": { "type": "toolhead", "name": "Toolheads", "version": 1 },
    //   "ns": { "key": value, ... },
    //   ...
    // }
    bool readFile(ports::ConfigFileInfo& file, bool headerRequired, Values& values)
    {
        file.problem.clear();
        std::error_code error;
        if (!std::filesystem::exists(file.path, error)) return false;

        std::ifstream in(file.path, std::ios::binary);
        const nlohmann::json content = nlohmann::json::parse(in, nullptr, /*allow_exceptions*/ false);
        if (!in.is_open()) file.problem = "it could not be opened";
        else if (!content.is_object()) file.problem = "it is not valid JSON";
        else file.problem = headerProblem(content, file.type, headerRequired);

        if (!file.problem.empty())
        {
            std::cout << "[Config] " << file.path << " is not used: " << file.problem << std::endl;
            return true;
        }

        for (const auto& [ns, settings] : content.items())
        {
            if (ns == k_header || !settings.is_object()) continue;
            for (const auto& [key, value] : settings.items()) values[ns + ":" + key] = value;
        }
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
    const auto id = makeId(info.ns, info.key);

    // If already registered, keep existing registered metadata but allow updating display/description/category/default.
    m_registry[id] = info;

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
    const auto id = makeId(ns, key);
    return m_registry.find(id) != m_registry.end();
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
    const auto id = makeId(ns, key);

    // Prefer explicit value
    auto itVal = m_values.find(id);
    if (itVal != m_values.end())
        return itVal->second;

    // Fallback to default if registered
    auto itReg = m_registry.find(id);
    if (itReg != m_registry.end())
        return itReg->second.defaultValue;

    // Unknown setting: return null (caller can decide)
    return nullptr;
}

void ConfigStore::set(const std::string& ns, const std::string& key, const nlohmann::json& value)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    const auto id = makeId(ns, key);

    // If registered and value equals default, we can drop it from overrides
    auto itReg = m_registry.find(id);
    if (itReg != m_registry.end())
    {
        if (!itReg->second.defaultValue.is_null() && value == itReg->second.defaultValue)
        {
            m_values.erase(id);
            return;
        }
    }

    m_values[id] = value;
}

void ConfigStore::resetToDefault(const std::string& ns, const std::string& key)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    const auto id = makeId(ns, key);
    m_values.erase(id);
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

    Values values;
    const bool found = readFile(file, /*headerRequired*/ false, values);
    if (!found || !file.problem.empty()) return false;

    m_values = std::move(values);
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

    Values values;
    const bool found = readFile(file, /*headerRequired*/ true, values);
    if (!found || !file.problem.empty()) return;

    // Leftovers in the main file must not bring back what was deleted here.
    for (auto it = m_values.begin(); it != m_values.end(); )
    {
        if (&fileFor(namespaceOf(it->first)) == &file) it = m_values.erase(it);
        else ++it;
    }
    for (auto& [id, value] : values)
        if (&fileFor(namespaceOf(id)) == &file) m_values[id] = std::move(value);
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
    nlohmann::json sections = nlohmann::json::object();
    for (const auto& [id, info] : m_registry)
    {
        if (&fileFor(info.ns) != &file) continue;
        const auto value = m_values.find(id);
        sections[info.ns][info.key] = value != m_values.end() ? value->second : info.defaultValue;
    }
    for (const auto& [id, value] : m_values)
    {
        const std::string ns = namespaceOf(id);
        if (m_registry.count(id) || &fileFor(ns) != &file) continue;
        sections[ns][id.substr(ns.size() + 1)] = value;
    }

    // Ordered, to keep the header at the top.
    nlohmann::ordered_json out;
    out[k_header] = { { "type", file.type }, { "name", file.displayName }, { "version", k_fileVersion } };
    for (const auto& [ns, settings] : sections.items()) out[ns] = settings;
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
