#include "adapters/plugins/ApplicationPlugin/PrinterSettings.h"

#include "ports/BedSize.h"
#include "ports/ProjectProfiles.h"

#include <algorithm>
#include <string>
#include <utility>

namespace {

    using ports::NamespaceInfo;
    using ports::SettingInfo;
    using ports::SettingType;

    void registerBed(ports::IConfigPort& config)
    {
        const std::string ns = ports::k_printerSettings;
        config.registerNamespace(NamespaceInfo(ns, "printer", "Printer Settings", "", 0));

        config.registerSetting(SettingInfo(ns, "bed.size.X", "Bed Size X", "Printable Bed Size in X",
            "Printable Bed Size", SettingType::Int, 250, "", false));
        config.registerSetting(SettingInfo(ns, "bed.size.Y", "Bed Size Y", "Printable Bed Size in Y",
            "Printable Bed Size", SettingType::Int, 250, "", false));
        config.registerSetting(SettingInfo(ns, "bed.size.Z", "Bed Size Z", "Printable height above the bed",
            "Printable Bed Size", SettingType::Int, 300, "", false));
        config.registerSetting(SettingInfo(ns, ports::k_toolheadCount, "Toolheads",
            "How many toolheads this printer has. A project picks one toolhead profile for each. Only the first one, T0, is used for slicing yet",
            "Toolheads", SettingType::Int, 1, "", false));
    }

    void registerFilament(ports::IConfigPort& config)
    {
        const std::string ns = ports::k_filamentSettings;
        config.registerNamespace(NamespaceInfo(ns, "filament.Settings", "Filament"));

        config.registerSetting(SettingInfo(ns, "colour", "Filament Colour", "",
            "", SettingType::Colour, "#FF6600FF", "", false));
        config.registerSetting(SettingInfo(ns, "diameter", "Filament Diameter", "Of the filament itself, in mm",
            "", SettingType::Float, 1.75, "", false));
        config.registerSetting(SettingInfo(ns, "flow.multiplier", "Flow Multiplier",
            "How much filament to push, next to the amount that the lines need. 1 is exactly that amount",
            "", SettingType::Float, 1.0, "", false));
        config.registerSetting(SettingInfo(ns, "temp", "Filament Temp", "Nozzle temperature for this filament in C",
            "", SettingType::Int, 230, "", false));
        config.registerSetting(SettingInfo(ns, "first.layer.temp", "First Layer Temp",
            "Nozzle temperature for the first layer in C. 0 is the same as Filament Temp",
            "", SettingType::Int, 0, "", false));
        config.registerSetting(SettingInfo(ns, "bed.temp", "Bed Temp C", "Bed temperature for this filament in C",
            "", SettingType::Int, 90, "", false));
        config.registerProfileDefault("pla", ns, "bed.temp", 60);
        config.registerSetting(SettingInfo(ns, "fan.speed", "Fan Speed",
            "Speed of the fan that cools the print, in %. It is off for the first layer",
            "Cooling", SettingType::Int, 100, "", false));
        // ABS cracks if it cools quickly.
        config.registerProfileDefault("abs", ns, "fan.speed", 15);
        config.registerSetting(SettingInfo(ns, "min.layer.time", "Minimum Layer Time",
            "In seconds. Layers that would take less are printed slower, so that they can cool",
            "Cooling", SettingType::Float, 8.0, "", false));
    }

    void registerToolhead(ports::IConfigPort& config)
    {
        const std::string ns = ports::k_toolheadSettings;
        config.registerNamespace(NamespaceInfo(ns, "slicer.toolheads", "Toolhead"));

        auto add = [&](const char* key, const char* name, const char* description, const std::string& group,
            SettingType type, nlohmann::json defaultValue, bool advanced)
            {
                config.registerSetting(SettingInfo(ns, key, name, description, group, type,
                    std::move(defaultValue), "", advanced));
            };

        add("nozzle.size", "Nozzle Size", "Nozzle Size (0.2 mm, 0.4 mm, 0.5 mm) - Description",
            "Nozzle", SettingType::Float, 0.2, false);

        add("hotEndMaxTemp", "HotEnd Max Temp C", "HotEnd Max Temp C - Description",
            "HotEnd", SettingType::Int, 250, false);
        add("hotEndFanSpeed", "HotEnd Fan Speed", "Not used. The fan that cools the print is set in the filament",
            "HotEnd", SettingType::Int, 250, false);
        add("hotEndFanSpeedLayers", "HotEnd Fan Speed Override Layers", "HotEnd Fan Speed for layers - Description",
            "HotEnd Fan Speed Overrides", SettingType::String, "0,1,2,3", true);
        add("hotEndFanSpeedLayersSpeed", "HotEnd Fan Speed Override", "HotEnd Fan Speed for layers - Description",
            "HotEnd Fan Speed Overrides", SettingType::Int, 80, true);

        add("toolHead.ExtrusionMaxSpeed", "Extrusion Max Speed", "The most plastic that the hot end can melt, in mm3/s. Faster lines are slowed down",
            "Flow", SettingType::Int, 11, true);
        add("extrusionWidth.percent", "Extrusion Width", "% of nozzle diameter (100% = nozzle.size) - Description",
            "Extrusion", SettingType::Float, 112.0, false);

        add("speeds.perimeter.percent", "Perimeter Speed", "% of slicer.maxSpeed - Description",
            "Speed", SettingType::Float, 60.0, true);
        add("speeds.infill.percent", "Infill Speed", "% of slicer.maxSpeed - Description",
            "Speed", SettingType::Float, 100.0, true);
        add("speeds.travel.percent", "Travel Speed", "% of slicer.maxSpeed - Description",
            "Speed", SettingType::Float, 100.0, true);

        config.registerSetting(SettingInfo(ns, "filament", "Filament", "Printing Filament",
            "", SettingType::Enum, "abs", "filament.Settings", false));
    }

    // Profiles that fit a real printer, next to the first ones of each file,
    // which don't. Added once, so they don't come back after they are deleted.
    // The values are from PrusaSlicer 3.0.0-beta1, for a CORE One with the
    // 0.4 mm high-flow nozzle and generic PLA.
    void addCoreOneProfiles(ports::IConfigPort& config)
    {
        const char* ns = "profiles";
        const char* key = "coreOne.added";
        if (config.get(ns, key) == true) return;
        config.set(ns, key, true);

        const auto add = [&](const char* type, const char* settings, const std::string& name, const nlohmann::json& values)
            {
                const auto known = config.listProfiles(type);
                if (std::any_of(known.begin(), known.end(), [&](const auto& profile) { return profile.name == name; }))
                    return std::string{};
                const std::string id = config.addProfile(type, name);
                for (const auto& [setting, value] : values.items()) config.setIn(id, settings, setting, value);
                return id;
            };

        add(ports::k_printerProfile, ports::k_printerSettings, "Prusa CORE One",
            { { "bed.size.X", 250 }, { "bed.size.Y", 220 }, { "bed.size.Z", 270 } });
        const std::string pla = add(ports::k_filamentProfile, ports::k_filamentSettings, "Generic PLA",
            { { "temp", 225 }, { "first.layer.temp", 230 }, { "bed.temp", 60 }, { "fan.speed", 100 }, { "min.layer.time", 8.0 } });
        add(ports::k_toolheadProfile, ports::k_toolheadSettings, "CORE One 0.4 HF",
            { { "nozzle.size", 0.4 }, { "hotEndMaxTemp", 290 }, { "toolHead.ExtrusionMaxSpeed", 21 },
                { "filament", pla.empty() ? "pla" : pla } });
    }

    // A toolhead used to have the name of its filament, and now has its id.
    void useFilamentIds(ports::IConfigPort& config)
    {
        for (const auto& toolhead : config.listProfiles(ports::k_toolheadProfile))
        {
            const nlohmann::json filament = config.getFrom(toolhead.id, ports::k_toolheadSettings, "filament");
            if (!filament.is_string() || ports::profileExists(config, ports::k_filamentProfile, filament.get<std::string>())) continue;
            for (const auto& known : config.listProfiles(ports::k_filamentProfile))
                if (known.name == filament) config.setIn(toolhead.id, ports::k_toolheadSettings, "filament", known.id);
        }
    }

    // The bed used to be in slicer.Settings, which now holds the print
    // settings. Keeps the size the user had. The old bed temperature is
    // dropped: nothing used it, and its default of 250 C was wrong.
    void moveOldBedSettings(ports::IConfigPort& config)
    {
        const char* old = "slicer.Settings";
        for (const char* key : { "bed.size.X", "bed.size.Y", "bed.size.Z" })
        {
            const nlohmann::json value = config.get(old, key);
            if (!value.is_null()) config.set(ports::k_printerSettings, key, value);
            config.resetToDefault(old, key);
        }
        config.resetToDefault(old, "bed.temp");
    }

    // One file for each type of profile, which holds all profiles of that type.
    // The paths are relative to the working directory, like
    // pistachio.config.json.
    void registerProfileFiles(ports::IConfigPort& config)
    {
        config.registerFile({ ports::k_printerProfile, "Printers", "pistachio.printer.json",
            { ports::k_printerSettings }, { { "printer-1", "Printer 1" } }, "" });
        config.registerFile({ ports::k_toolheadProfile, "Toolheads", "pistachio.toolhead.json",
            { "slicer.toolheads" }, { { "toolhead-1", "Toolhead 1" }, { "toolhead-2", "Toolhead 2" } }, "" });
        config.registerFile({ ports::k_filamentProfile, "Filaments", "pistachio.filament.json",
            { "filament.Settings" }, { { "abs", "ABS" }, { "pla", "PLA" } }, "" });

        // Slicing plugins add their own settings to these namespaces.
        config.registerFile({ ports::k_printProfile, "Print", "pistachio.print.json",
            { "slicer.Settings", "slicer.infill" }, { { "print-1", "Print 1" } }, "" });
        config.registerNamespace(NamespaceInfo("slicer.Settings", "slicer", "Print Settings", "", 0));
    }

}

void registerPrinterSettings(ports::IConfigPort& config)
{
    // In this order: a printer file that exists wins over the old settings.
    moveOldBedSettings(config);
    registerProfileFiles(config);

    registerBed(config);
    registerFilament(config);
    registerToolhead(config);
    addCoreOneProfiles(config);
    useFilamentIds(config);
}
