#pragma once

#include <algorithm>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace domain::v1 {

    // What a project is printed with, by the ids of the profiles. The profiles
    // themselves are in the settings, so that projects can share them.
    struct ProjectProfile
    {
        std::string printer;
        std::vector<std::string> toolheads;   // T0, T1 and so on
        // For each toolhead, the filament to use in place of the toolhead's own.
        // Empty, or not there, for its own.
        std::vector<std::string> filaments;
        std::string print;
    };

    inline bool operator==(const ProjectProfile& a, const ProjectProfile& b)
    {
        return a.printer == b.printer && a.toolheads == b.toolheads && a.filaments == b.filaments && a.print == b.print;
    }
    inline bool operator!=(const ProjectProfile& a, const ProjectProfile& b) { return !(a == b); }

    inline void to_json(nlohmann::json& j, const ProjectProfile& p)
    {
        j = { { "printer", p.printer }, { "toolheads", p.toolheads }, { "print", p.print } };
        if (std::any_of(p.filaments.begin(), p.filaments.end(), [](const std::string& id) { return !id.empty(); }))
            j["filaments"] = p.filaments;
    }

    inline void from_json(const nlohmann::json& j, ProjectProfile& p)
    {
        const auto text = [](const nlohmann::json& value) { return value.is_string() ? value.get<std::string>() : std::string{}; };

        p = {};
        if (!j.is_object()) return;
        if (j.contains("printer")) p.printer = text(j["printer"]);
        if (j.contains("print")) p.print = text(j["print"]);
        const auto texts = [&](const char* key, std::vector<std::string>& values)
            {
                if (!j.contains(key) || !j[key].is_array()) return;
                for (const auto& value : j[key]) values.push_back(text(value));
            };
        texts("toolheads", p.toolheads);
        texts("filaments", p.filaments);
    }

}
