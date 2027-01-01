#include "adapters/plugins/PrusaSlicerPlugin/PrusaSettings.h"

#include "ports/BedSize.h"
#include "ports/ProjectProfiles.h"

#include <cmath>
#include <iomanip>
#include <locale>
#include <sstream>

namespace prusa {

    namespace {

        constexpr const char* k_programSettings = "slicer.prusa";
        constexpr const char* k_printSettings = "slicer.Settings";
        constexpr const char* k_presetKey = "prusa.preset";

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
        registerPreset(config, ports::k_filamentSettings, "Name of the Prusa filament", "Generic ABS@COREONE HF0.4@COREONE 0.4");
        for (const char* pla : { "pla", "generic-pla" })
            config.registerProfileDefault(pla, ports::k_filamentSettings, k_presetKey,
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
        presets.filament = text(config, ports::k_filamentSettings, k_presetKey);

        if (presets.printer.empty()) presets.problem = "the printer has no PrusaSlicer preset";
        else if (presets.print.empty()) presets.problem = "the print settings have no PrusaSlicer preset";
        else if (presets.filament.empty())
            presets.problem = "the filament of toolhead T0 has no PrusaSlicer preset";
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
        constexpr const char* filament = "filament.Settings.0.generalSettings";
        const float layerHeight = ports::getConfig<float>(config, k_printSettings, "slicer.layerHeight");
        const float firstLayerHeight = ports::getConfig<float>(config, k_printSettings, "slicer.firstLayerHeight");
        const int wallCount = ports::getConfig<int>(config, k_printSettings, "slicer.wallCount");
        const int topLayers = ports::getConfig<int>(config, k_printSettings, "slicer.topLayerCount");
        const int bottomLayers = ports::getConfig<int>(config, k_printSettings, "slicer.bottomLayerCount");
        const float density = ports::getConfig<float>(config, k_infillSettings, "density");
        const float angle = ports::getConfig<float>(config, k_infillSettings, "angle");
        const float lineWidth = ports::getConfig<float>(config, toolhead, "nozzle.size")
            * ports::getConfig<float>(config, toolhead, "extrusionWidth.percent") / 100.0f;

        const float maxSpeed = ports::getConfig<float>(config, k_printSettings, "slicer.maxSpeed");
        const auto speed = [&](const char* key)
            {
                return number(maxSpeed * ports::getConfig<float>(config, toolhead, key) / 100.0f);
            };
        const std::string wallSpeed = speed("speeds.perimeter.percent");
        const std::string infillSpeed = speed("speeds.infill.percent");
        const std::string firstLayerSpeed = number(ports::getConfig<float>(config, k_printSettings, "slicer.firstLayerSpeed"));

        const auto whole = [&](const char* key) { return std::to_string(ports::getConfig<int>(config, filament, key)); };
        const std::string temperature = whole("temp");
        const std::string firstTemperature = whole("first.layer.temp") == "0" ? temperature : whole("first.layer.temp");
        const std::string fan = whole("fan.speed");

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

            // How much filament, and how fast.
            "--filament-diameter=" + number(ports::getConfig<float>(config, filament, "diameter")),
            "--extrusion-multiplier=" + number(ports::getConfig<float>(config, filament, "flow.multiplier")),
            "--filament-max-volumetric-speed=" + number(ports::getConfig<float>(config, toolhead, "toolHead.ExtrusionMaxSpeed")),
            "--perimeter-speed=" + wallSpeed,
            "--external-perimeter-speed=" + wallSpeed,
            "--small-perimeter-speed=" + wallSpeed,
            "--top-solid-infill-speed=" + wallSpeed,
            "--bridge-speed=" + wallSpeed,
            "--over-bridge-speed=" + infillSpeed,
            "--infill-speed=" + infillSpeed,
            "--solid-infill-speed=" + infillSpeed,
            "--first-layer-speed=" + firstLayerSpeed,
            "--first-layer-solid-infill-speed=" + firstLayerSpeed,
            "--enable-dynamic-overhang-speeds=0",
            // PrusaSlicer only takes whole seconds.
            "--slowdown-below-layer-time=" + std::to_string(static_cast<int>(
                std::ceil(ports::getConfig<float>(config, filament, "min.layer.time")))),
            "--cooling-slowdown-logic=uniform_cooling",   // all lines, as we do
            "--min-print-speed=20",

            "--temperature=" + temperature,
            "--first-layer-temperature=" + firstTemperature,
            "--bed-temperature=" + whole("bed.temp"),
            "--first-layer-bed-temperature=" + whole("bed.temp"),
            "--max-fan-speed=" + fan,
            "--min-fan-speed=" + fan,
            "--bridge-fan-speed=" + fan,
            "--enable-dynamic-fan-speeds=0",
            "--disable-fan-first-layers=1",
        };
        // In mm, because PrusaSlicer does not mean a percentage of the nozzle.
        for (const char* key : { "extrusion-width", "first-layer-extrusion-width", "perimeter-extrusion-width",
            "external-perimeter-extrusion-width", "infill-extrusion-width", "solid-infill-extrusion-width",
            "top-infill-extrusion-width" })
            overrides.push_back("--" + std::string(key) + "=" + number(lineWidth));
        return overrides;
    }

} // namespace prusa
