#pragma once

#include <string>
#include <vector>

// We already depend on nlohmann::json across the codebase (SketchDocumentJson, etc.)
#include <nlohmann/json.hpp>


namespace ports {

// A small, plugin-friendly settings registry.
//
// Goals:
// - Host owns the store (persists across UI hot-reloads)
// - Plugins can register typed settings (metadata + defaults)
// - Values are stored as JSON so we can extend types without rewriting persistence
// - UI can list/edit settings without knowing about each plugin




enum class SettingType {
    Bool,
    Int,
    Float,
    String,
    Json,
    NamespaceSetting,
    Enum,
    Colour
};

struct NamespaceInfo {
    std::string ns;           // "toolhead.0"
    std::string parentNs;     // "toolhead"
    std::string displayName;  // "Toolhead 0"
    std::string icon;         // optional icon key
    int         sortOrder{ 0 }; // for ordering siblings

    NamespaceInfo() = default;

    NamespaceInfo(std::string ns_, std::string parentNs_, std::string displayName_, std::string icon_ = std::string{}, int sortOrder_ = 0)
        : ns(std::move(ns_))
        , parentNs(std::move(parentNs_))
        , displayName(std::move(displayName_))
        , icon(std::move(icon_))
		, sortOrder(sortOrder_) {
	}
};

// A settings file. The main file holds every setting that no other file holds.
// A program can register more files, one for each type of settings, for example
// to share them or to show them on their own.
struct ConfigFileInfo {
    std::string type;         // "toolhead". Also stands in the header of the file
    std::string displayName;  // "Toolheads"
    std::string path;
    // The namespaces that are saved in this file, with everything below them.
    std::vector<std::string> namespaces;
    // Why the file could not be used, in words for the user. Empty if it is
    // fine. A file with a problem is never written, so nothing in it is lost.
    std::string problem;
};

struct SettingInfo {
    std::string ns;           // e.g. "myapp.editor"
    std::string key;          // e.g. "grid.spacing"
    std::string displayName;  // e.g. "Grid Spacing"
    std::string description;  // user-facing help
    std::string group;        // grouping in UI (optional)
    SettingType type = SettingType::Json;
    nlohmann::json defaultValue;
    std::string enumOptionsNamespace;
    bool advanced = false;

    SettingInfo() = default;

    // Preferred ctor (matches existing call-sites in Application.cpp / UI plugin)
    SettingInfo(std::string ns_,std::string key_) : SettingInfo(std::move(ns_), std::move(key_), std::string{}, std::string{},
        std::string{}, SettingType::NamespaceSetting, std::string{}, std::string{},false) {
    }

    SettingInfo(std::string ns_,
                std::string key_,
                std::string displayName_,
                std::string description_,
                std::string group_,
                SettingType type_,
                nlohmann::json defaultValue_,
        std::string enumOptionsNamespace_,
        bool advanced_ = false)
        : ns(std::move(ns_))
        , key(std::move(key_))
        , displayName(std::move(displayName_))
        , description(std::move(description_))
        , group(std::move(group_))
        , type(type_)
        , defaultValue(std::move(defaultValue_))
        , enumOptionsNamespace(std::move(enumOptionsNamespace_))
        , advanced(advanced_) 
        {}

    // Convenience ctor (no group supplied)
    SettingInfo(std::string ns_,
                std::string key_,
                std::string displayName_,
                std::string description_,
                SettingType type_,
                nlohmann::json defaultValue_,
                std::string enumOptionsNamespace_,
                bool advanced_ = false
                )
        : SettingInfo(std::move(ns_), std::move(key_), std::move(displayName_), std::move(description_),
                      std::string{}, type_, std::move(defaultValue_), std::move(enumOptionsNamespace_),advanced_) {}
};

class IConfigPort {
public:
    virtual ~IConfigPort() = default;

    // Registration is idempotent; repeated registrations overwrite metadata but preserve stored value if any.
    virtual void registerSetting(const SettingInfo& info) = 0;

    virtual bool has(const std::string& ns, const std::string& key) const = 0;

    // Returns either stored value OR default value if missing.
    virtual nlohmann::json get(const std::string& ns, const std::string& key) const = 0;
    virtual std::optional<ports::SettingInfo> get(const std::string& setting) const = 0;
    // Sets a value (must be JSON compatible with the setting type; UI enforces type on edit).
    virtual void set(const std::string& ns, const std::string& key, const nlohmann::json& value) = 0;

    // Reset a value back to the registered default.
    virtual void resetToDefault(const std::string& ns, const std::string& key) = 0;

    // Enumerate registered settings (metadata).
    virtual std::vector<SettingInfo> listSettings() const = 0;
    virtual std::vector<SettingInfo> listSettings(const std::string& ns) const = 0;
    virtual std::vector<ports::SettingInfo> listSettingsInNamespace(const std::string& parentNs) const=0;

    // Persistence for values only (metadata is re-registered on startup / plugin load).
    //
    // Loads the main file, which replaces all values. Call it before
    // registerFile(). Returns false if the file is missing or has a problem.
    virtual bool loadFromFile(const std::string& path) = 0;

    // Adds a file and loads it, if it exists. Its values then replace the ones
    // that the main file has in the same namespaces. If it does not exist, it
    // starts with the values from the main file. Registering a type again does
    // not load the file again.
    virtual void registerFile(const ConfigFileInfo& info) = 0;

    // Writes the registered files that do not exist yet. Call it when the
    // settings are registered, so that the files are complete.
    virtual bool createMissingFiles() const = 0;

    // The main file, with type "application", and then the registered files.
    virtual std::vector<ConfigFileInfo> listFiles() const = 0;

    // The type of the file that this namespace is saved in.
    virtual std::string fileTypeOf(const std::string& ns) const = 0;

    // Saves all files that changed. Returns false if loadFromFile() was never
    // called or a file could not be written. Skips files with a problem.
    virtual bool save() const = 0;

    // New methods on IConfigPort
    virtual void                           registerNamespace(const NamespaceInfo& info) = 0;
    virtual void                           removeNamespace(const std::string& ns) = 0;
    virtual bool                           hasNamespace(const std::string& ns) const = 0;
    virtual std::vector<NamespaceInfo>     listNamespaces() const = 0;
    virtual std::vector<NamespaceInfo>     listChildNamespaces(const std::string& parentNs) const = 0;
    // Returns an empty NamespaceInfo if it is not registered.
    virtual ports::NamespaceInfo  getNamespace(const std::string& ns) const = 0;
};

template<typename T>
T getConfig(const IConfigPort& config, const std::string& ns, const std::string& key)
{
    return config.get(ns, key).get<T>();
}

} // namespace ports
