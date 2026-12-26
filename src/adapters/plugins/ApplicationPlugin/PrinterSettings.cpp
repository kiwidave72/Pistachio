#include "adapters/plugins/ApplicationPlugin/PrinterSettings.h"

#include <string>
#include <utility>

namespace {

    using ports::NamespaceInfo;
    using ports::SettingInfo;
    using ports::SettingType;

    void registerBed(ports::IConfigPort& config)
    {
        // Slicing plugins add their own settings to this namespace.
        const std::string ns = "slicer.Settings";
        config.registerNamespace(NamespaceInfo(ns, "slicer", "Slicer Settings", "", 0));

        config.registerSetting(SettingInfo(ns, "bed.size.X", "Bed Size X", "Printable Bed Size in X",
            "Printable Bed Size", SettingType::Int, 250, "", false));
        config.registerSetting(SettingInfo(ns, "bed.size.Y", "Bed Size Y", "Printable Bed Size in Y",
            "Printable Bed Size", SettingType::Int, 250, "", false));
        config.registerSetting(SettingInfo(ns, "bed.size.Z", "Bed Size Z", "Printable height above the bed",
            "Printable Bed Size", SettingType::Int, 300, "", false));
        config.registerSetting(SettingInfo(ns, "bed.temp", "Bed Temp C", "Bed Temp in C",
            "", SettingType::Int, 250, "", false));
    }

    void registerFilament(ports::IConfigPort& config, int index, const std::string& name)
    {
        const std::string parent = "filament.Settings." + std::to_string(index);
        const std::string ns = parent + ".generalSettings";
        config.registerNamespace(NamespaceInfo(parent, "filament.Settings", "Filament " + std::to_string(index), "", 0));
        config.registerNamespace(NamespaceInfo(ns, parent, "General Settings"));

        config.registerSetting(SettingInfo(ns, "name", "Filament Name", "Generic ABS,PLA,ect",
            "", SettingType::String, name, "", false));
        config.registerSetting(SettingInfo(ns, "colour", "Filament Colour", "",
            "", SettingType::Colour, "#FF6600FF", "", false));
        config.registerSetting(SettingInfo(ns, "temp", "Filament Temp", "",
            "", SettingType::Int, 230, "", false));
    }

    void registerToolhead(ports::IConfigPort& config, int index)
    {
        const std::string parent = "slicer.toolheads." + std::to_string(index);
        const std::string ns = parent + ".generalSettings";
        config.registerNamespace(NamespaceInfo(parent, "slicer.toolheads", "Toolhead " + std::to_string(index), "toolicon", 0));
        config.registerNamespace(NamespaceInfo(ns, parent, "General Settings"));

        const std::string head = "Tool Head " + std::to_string(index);
        auto add = [&](const char* key, const char* name, const char* description, const std::string& group,
            SettingType type, nlohmann::json defaultValue, bool advanced)
            {
                config.registerSetting(SettingInfo(ns, key, name, description, group, type,
                    std::move(defaultValue), "", advanced));
            };

        add("nozzle.size", "Nozzle Size", "Nozzle Size (0.2 mm, 0.4 mm, 0.5 mm) - Description",
            head + " Nozzle", SettingType::Float, 0.2, false);

        add("hotEndMaxTemp", "HotEnd Max Temp C", "HotEnd Max Temp C - Description",
            head + " HotEnd", SettingType::Int, 250, false);
        add("hotEndFanSpeed", "HotEnd Fan Speed", "HotEnd Fan Speed - Description",
            head + " HotEnd", SettingType::Int, 250, false);
        add("hotEndFanSpeedLayers", "HotEnd Fan Speed Override Layers", "HotEnd Fan Speed for layers - Description",
            head + " HotEnd Fan Speed Overrides", SettingType::String, "0,1,2,3", true);
        add("hotEndFanSpeedLayersSpeed", "HotEnd Fan Speed Override", "HotEnd Fan Speed for layers - Description",
            head + " HotEnd Fan Speed Overrides", SettingType::Int, 80, true);

        add("toolHead.ExtrusionMaxSpeed", "Extrusion Max Speed", "Extrusion Max Speed in mm3 sec - Description",
            head + " Flow", SettingType::Int, 250, true);
        add("extrusionWidth.percent", "Extrusion Width", "% of nozzle diameter (100% = nozzle.size) - Description",
            head + " Extrusion", SettingType::Float, 112.0, false);

        add("speeds.perimeter.percent", "Perimeter Speed", "% of slicer.maxSpeed - Description",
            head + " Speed", SettingType::Float, 60.0, true);
        add("speeds.infill.percent", "Infill Speed", "% of slicer.maxSpeed - Description",
            head + " Speed", SettingType::Float, 100.0, true);
        add("speeds.travel.percent", "Travel Speed", "% of slicer.maxSpeed - Description",
            head + " Speed", SettingType::Float, 100.0, true);

        config.registerSetting(SettingInfo(ns, "filament", "Filament", "Printing Filament",
            "", SettingType::Enum, "ABS", "filament.Settings", false));
    }

}

void registerPrinterSettings(ports::IConfigPort& config)
{
    registerBed(config);
    registerFilament(config, 0, "ABS");
    registerFilament(config, 1, "PLA");
    registerToolhead(config, 0);
    registerToolhead(config, 1);
}
