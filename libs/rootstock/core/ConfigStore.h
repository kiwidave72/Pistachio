#pragma once
#include <map>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <string>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>
#include "rootstock/core/IConfigPort.h"

namespace core {

class ConfigStore final : public ports::IConfigPort
{
public:
    ConfigStore() = default;
    ~ConfigStore() override = default;

    void registerSetting(const ports::SettingInfo& info) override;
     
    void                           registerNamespace(const ports::NamespaceInfo& info) override ;
    void                           removeNamespace(const std::string& ns) override;
    bool                           hasNamespace(const std::string& ns) const;
    std::vector<ports::NamespaceInfo>     listNamespaces() const ;
    std::vector<ports::NamespaceInfo>     listChildNamespaces(const std::string& parentNs) const ;

    ports::NamespaceInfo  getNamespace(const std::string& ns) const override ;

    bool has(const std::string& ns, const std::string& key) const override;
    nlohmann::json get(const std::string& ns, const std::string& key) const override;
    std::optional<ports::SettingInfo> get(const std::string& setting) const override;
    void set(const std::string& ns, const std::string& key, const nlohmann::json& value) override;

    void resetToDefault(const std::string& ns, const std::string& key) override;

    std::vector<ports::SettingInfo> listSettings() const override;
    std::vector<ports::SettingInfo> listSettings(const std::string& ns) const override;
    std::vector<ports::SettingInfo> listSettingsInNamespace(const std::string& parentNs) const override;


    bool loadFromFile(const std::string& path) override;
    void registerFile(const ports::ConfigFileInfo& info) override;
    bool createMissingFiles() const override;
    std::vector<ports::ConfigFileInfo> listFiles() const override;
    std::string fileTypeOf(const std::string& ns) const override;
    bool save() const override;

    std::vector<ports::ProfileInfo> listProfiles(const std::string& type) const override;
    std::vector<std::string> profilesInUse(const std::string& type) const override;
    void useProfiles(const std::string& type, const std::vector<std::string>& profileIds) override;
    std::string addProfile(const std::string& type, const std::string& name, const std::string& copyOfId) override;
    void renameProfile(const std::string& type, const std::string& profileId, const std::string& name) override;
    bool removeProfile(const std::string& type, const std::string& profileId) override;
    nlohmann::json getFrom(const std::string& profileId, const std::string& ns, const std::string& key) const override;
    void setIn(const std::string& profileId, const std::string& ns, const std::string& key, const nlohmann::json& value) override;
    void resetIn(const std::string& profileId, const std::string& ns, const std::string& key) override;
    void useOverrides(const nlohmann::json& values) override;
    void setForThisRun(const std::string& ns, const std::string& key, const nlohmann::json& value) override;
    void registerProfileDefault(const std::string& profileId, const std::string& ns, const std::string& key,
        const nlohmann::json& value) override;
    nlohmann::json defaultIn(const std::string& profileId, const std::string& ns, const std::string& key) const override;
    std::shared_ptr<ports::IConfigPort> snapshot() const override;

private:
    using Values = std::unordered_map<std::string, nlohmann::json>;

    struct Profile
    {
        ports::ProfileInfo info;
        Values values;
    };

    // The profiles of one file.
    struct ProfileSet
    {
        std::vector<Profile> profiles;            // never empty
        std::vector<std::string> inUse;           // the id for each place
        std::map<std::string, Values> defaults;   // profile id -> its own defaults

        const Profile* find(const std::string& id) const;
        Profile* find(const std::string& id);
        const Profile& inPlace(std::size_t place) const;
        Profile& add(const std::string& name);
        std::string freeName(const std::string& name, const std::string& exceptId = {}) const;
    };

    // Where the value of a setting is.
    struct Location
    {
        std::string id;                      // of the setting, without the place
        const ProfileSet* set = nullptr;     // null if its file has no profiles
        std::size_t place = 0;
    };

    static std::string makeId(const std::string& ns, const std::string& key);

    // These need m_mutex to be locked.
    const ports::ConfigFileInfo& fileFor(const std::string& ns) const;
    Location locate(const std::string& ns, const std::string& key) const;
    ProfileSet* profilesOf(const std::string& type);
    nlohmann::json defaultOf(const Location& at, const std::string& profileId) const;
    nlohmann::json valueOf(const Location& at, const Profile* profile) const;
    void change(const Location& at, const std::string& profileId, const nlohmann::json* value);
    void importNumbered(const ports::ConfigFileInfo& file, ProfileSet& set, const Values& values) const;
    bool writeFile(const ports::ConfigFileInfo& file) const;

    mutable std::mutex m_mutex;

    // The first one is the main file. Its path is empty until loadFromFile(),
    // and it has no namespaces: it takes what the others leave.
    std::vector<ports::ConfigFileInfo> m_files{ { "application", "Application", "", {}, {}, "" } };

    std::unordered_map<std::string, ports::NamespaceInfo> m_namespaces;

    // registry: id -> SettingInfo
    std::unordered_map<std::string, ports::SettingInfo> m_registry;

    // values: id -> json value (only for values that differ from default or were loaded)
    // Without the values that are in a profile.
    Values m_values;

    std::map<std::string, ProfileSet> m_profiles;   // by the type of the file

    // By place and setting id.
    using PlacedValues = std::map<std::pair<std::size_t, std::string>, nlohmann::json>;
    nlohmann::json m_overrides = nlohmann::json::object();   // as given to useOverrides()
    PlacedValues m_overrideValues;
    PlacedValues m_valuesForThisRun;
};

} // namespace core
