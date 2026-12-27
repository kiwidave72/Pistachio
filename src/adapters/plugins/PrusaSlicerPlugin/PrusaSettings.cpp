#include "adapters/plugins/PrusaSlicerPlugin/PrusaSettings.h"

#include "ports/BedSize.h"

namespace prusa {

    namespace {

        constexpr const char* k_programSettings = "slicer.prusa";
        constexpr const char* k_printSettings = "slicer.Settings";
        constexpr const char* k_presetKey = "prusa.preset";

        std::string filamentSettings(int index)
        {
            return "filament.Settings." + std::to_string(index) + ".generalSettings";
        }

        std::string text(const ports::IConfigPort& config, const std::string& ns, const char* key)
        {
            const nlohmann::json value = config.get(ns, key);
            return value.is_string() ? value.get<std::string>() : std::string{};
        }

        void registerPreset(ports::IConfigPort& config, const std::string& ns, const char* description, const char* name)
        {
            config.registerSetting(ports::SettingInfo(ns, k_presetKey, "PrusaSlicer Preset", description,
                "PrusaSlicer", ports::SettingType::String, name, "", false));
        }

    }

    void registerPrusaSettings(ports::IConfigPort& config)
    {
        config.registerNamespace(ports::NamespaceInfo(k_programSettings, "slicer", "PrusaSlicer"));
        config.registerSetting(ports::SettingInfo(k_programSettings, "executable", "PrusaSlicer Program",
            "PrusaSlicer.exe, version 3.0 or later, with its folder", "", ports::SettingType::String, "", "", false));

        // PrusaSlicer refuses a name that is not exactly right.
        registerPreset(config, ports::k_printerSettings, "Name of the Prusa printer, with its nozzle",
            "Prusa Signature Oak 0.4 HF");
        registerPreset(config, k_printSettings, "Name of the Prusa print profile",
            "0.20mm BALANCED @COREONE 0.4HF");
        registerPreset(config, filamentSettings(0), "Name of the Prusa filament", "Generic ABS@COREONE HF0.4@COREONE 0.4");
        registerPreset(config, filamentSettings(1), "Name of the Prusa filament",
            "Generic PLA@COREONE HF0.4@COREONE 0.4");
    }

    std::string executable(const ports::IConfigPort& config)
    {
        return text(config, k_programSettings, "executable");
    }

    Presets chosenPresets(const ports::IConfigPort& config)
    {
        Presets presets;
        presets.printer = text(config, ports::k_printerSettings, k_presetKey);
        presets.print = text(config, k_printSettings, k_presetKey);

        const std::string filament = text(config, "slicer.toolheads.0.generalSettings", "filament");
        for (int index : { 0, 1 })
        {
            const std::string ns = filamentSettings(index);
            if (text(config, ns, "name") != filament) continue;
            presets.filament = text(config, ns, k_presetKey);
            break;
        }

        if (presets.printer.empty()) presets.problem = "the printer has no PrusaSlicer preset";
        else if (presets.print.empty()) presets.problem = "the print settings have no PrusaSlicer preset";
        else if (presets.filament.empty())
            presets.problem = "the filament of toolhead 0, " + filament + ", has no PrusaSlicer preset";
        return presets;
    }

    std::vector<std::string> Presets::arguments() const
    {
        return { "--printer-profile", printer, "--print-profile", print, "--material-profile", filament };
    }

} // namespace prusa
