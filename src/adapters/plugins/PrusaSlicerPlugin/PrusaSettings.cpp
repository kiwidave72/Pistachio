#include "adapters/plugins/PrusaSlicerPlugin/PrusaSettings.h"

#include "ports/BedSize.h"

#include <iomanip>
#include <locale>
#include <sstream>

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

        // With a point and without an exponent, whatever the language of the PC.
        std::string number(float value)
        {
            std::ostringstream text;
            text.imbue(std::locale::classic());
            text << std::fixed << std::setprecision(4) << value;
            return text.str();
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

    std::vector<std::string> matchedSettings(const ports::IConfigPort& config)
    {
        constexpr const char* k_infillSettings = "slicer.infill.rectilinear.settings";
        constexpr const char* toolhead = "slicer.toolheads.0.generalSettings";
        const float layerHeight = ports::getConfig<float>(config, k_printSettings, "slicer.layerHeight");
        const float firstLayerHeight = ports::getConfig<float>(config, k_printSettings, "slicer.firstLayerHeight");
        const int wallCount = ports::getConfig<int>(config, k_printSettings, "slicer.wallCount");
        const int topLayers = ports::getConfig<int>(config, k_printSettings, "slicer.topLayerCount");
        const int bottomLayers = ports::getConfig<int>(config, k_printSettings, "slicer.bottomLayerCount");
        const float density = ports::getConfig<float>(config, k_infillSettings, "density");
        const float angle = ports::getConfig<float>(config, k_infillSettings, "angle");
        const float lineWidth = ports::getConfig<float>(config, toolhead, "nozzle.size")
            * ports::getConfig<float>(config, toolhead, "extrusionWidth.percent") / 100.0f;

        std::vector<std::string> overrides = {
            "--layer-height=" + number(layerHeight),
            "--first-layer-height=" + number(firstLayerHeight),
            "--perimeters=" + std::to_string(wallCount),

            // Our walls all have the same width and follow the outline.
            "--perimeter-generator=classic",
            "--thin-walls=0",
            "--extra-perimeters=0",
            "--extra-perimeters-on-overhangs=0",
            "--overhangs=0",

            // Nothing that makes the part bigger or smaller.
            "--elefant-foot-compensation=0",
            "--xy-size-compensation=0",
            "--filament-shrinkage-compensation-xy=0%",
            "--filament-shrinkage-compensation-z=0%",

            // Straight lines, and solid layers only near a top or bottom.
            "--fill-density=" + number(density) + "%",
            "--fill-angle=" + number(angle),
            "--fill-pattern=rectilinear",
            "--solid-fill-pattern=rectilinear",
            "--top-fill-pattern=rectilinear",
            "--bottom-fill-pattern=rectilinear",
            "--top-solid-layers=" + std::to_string(topLayers),
            "--bottom-solid-layers=" + std::to_string(bottomLayers),
            "--solid-infill-below-area=0",
            "--solid-infill-every-layers=0",

            // Nothing that we don't make.
            "--gap-fill-enabled=0",
            "--top-solid-min-thickness=0",
            "--bottom-solid-min-thickness=0",
            "--support-material=none",
            "--raft-layers=0",
            "--skirts=0",
            "--brim-type=no_brim",
        };
        // In mm, because PrusaSlicer does not mean a percentage of the nozzle.
        for (const char* key : { "extrusion-width", "first-layer-extrusion-width", "perimeter-extrusion-width",
            "external-perimeter-extrusion-width", "infill-extrusion-width", "solid-infill-extrusion-width",
            "top-infill-extrusion-width" })
            overrides.push_back("--" + std::string(key) + "=" + number(lineWidth));
        return overrides;
    }

} // namespace prusa
