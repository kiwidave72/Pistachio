#include "rootstock/core/ConfigStore.h"

#include <fstream>
#include <algorithm>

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

bool ConfigStore::loadFromFile(const std::string& path)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    m_path = path;

    std::ifstream in(path, std::ios::in | std::ios::binary);
    if (!in.is_open())
        return false;

    nlohmann::json j;
    try
    {
        in >> j;
    }
    catch (...)
    {
        return false;
    }

    // Expected structure:
    // {
    //   "ns": { "key": value, ... },
    //   ...
    // }
    if (!j.is_object())
        return false;

    m_values.clear();
    for (auto itNs = j.begin(); itNs != j.end(); ++itNs)
    {
        if (!itNs.value().is_object())
            continue;

        const std::string ns = itNs.key();
        for (auto itKey = itNs.value().begin(); itKey != itNs.value().end(); ++itKey)
        {
            const std::string key = itKey.key();
            const auto id = makeId(ns, key);
            m_values[id] = itKey.value();
        }
    }

    return true;
}

bool ConfigStore::save() const
{
    std::string path;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        path = m_path;
    }
    return !path.empty() && saveToFile(path);
}

bool ConfigStore::saveToFile(const std::string& path) const
{
    std::lock_guard<std::mutex> lock(m_mutex);

    // Save merged view (defaults + overrides) for registered settings,
    // plus any unknown (unregistered) keys that were loaded/added.
    nlohmann::json out = nlohmann::json::object();

    // Registered settings: use override if exists else default
    for (const auto& kv : m_registry)
    {
        const auto& info = kv.second;
        const auto id = makeId(info.ns, info.key);

        nlohmann::json value = info.defaultValue;
        auto itVal = m_values.find(id);
        if (itVal != m_values.end())
            value = itVal->second;

        out[info.ns][info.key] = value;
    }

    // Unknown values: keep them too
    for (const auto& kv : m_values)
    {
        if (m_registry.find(kv.first) != m_registry.end())
            continue;

        const auto pos = kv.first.find(':');
        if (pos == std::string::npos)
            continue;

        const std::string ns = kv.first.substr(0, pos);
        const std::string key = kv.first.substr(pos + 1);
        out[ns][key] = kv.second;
    }

    std::ofstream f(path, std::ios::out | std::ios::binary | std::ios::trunc);
    if (!f.is_open())
        return false;

    f << out.dump(2);
    return true;
}


 
} // namespace core
