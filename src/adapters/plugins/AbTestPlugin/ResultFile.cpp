#include "adapters/plugins/AbTestPlugin/ResultFile.h"

#include <fstream>
#include <stdexcept>

namespace abtest {

    namespace {

        nlohmann::json toJson(const ports::AbLengths& lengths)
        {
            return {
                { "outerWall", lengths.outerWall },
                { "innerWall", lengths.innerWall },
                { "overhangWall", lengths.overhangWall },
                { "infill", lengths.infill },
                { "skin", lengths.skin },
                { "support", lengths.support },
                { "skirt", lengths.skirt },
                { "other", lengths.other },
                { "travel", lengths.travel },
            };
        }

        // null if it was not measured, so that it is not taken for no gap.
        nlohmann::json toJson(const ports::AbWallGap& gap)
        {
            if (!gap.measured) return nullptr;
            return {
                { "average", gap.average },
                { "biggest", gap.biggest },
                { "biggestAt", { gap.biggestAt.x, gap.biggestAt.y, gap.biggestAt.z } },
            };
        }

        nlohmann::json toJson(const ports::AbSide& side)
        {
            return {
                { "name", side.name },
                { "seconds", side.seconds },
                { "file", side.file },
                { "settingsFile", side.settingsFile },
                { "layers", side.layers },
                { "height", side.height },
                { "outerWallWidth", side.outerWallWidth },
                { "lengths", toJson(side.lengths) },
                { "printTime", side.printTime },
                { "filament", side.filament },
            };
        }

    }

    nlohmann::json slicingSettings(const ports::IConfigPort& config)
    {
        nlohmann::json settings = nlohmann::json::object();
        for (const ports::SettingInfo& info : config.listSettings())
        {
            const std::string type = config.fileTypeOf(info.ns);
            if (type != "printer" && type != "toolhead" && type != "filament" && type != "print") continue;
            settings[info.ns][info.key] = config.get(info.ns, info.key);
        }
        return settings;
    }

    void saveResult(const ports::AbTestResult& result, const nlohmann::json& settings,
        const std::filesystem::path& file)
    {
        nlohmann::json layers = nlohmann::json::array();
        for (const ports::AbLayer& layer : result.layers)
        {
            layers.push_back({
                { "z", layer.z },
                { "indexA", layer.indexA },
                { "indexB", layer.indexB },
                { "a", toJson(layer.a) },
                { "b", toJson(layer.b) },
                { "wallGap", toJson(layer.wallGap) },
            });
        }

        const nlohmann::json json = {
            { "version", 1 },
            { "plate", result.plateName },
            { "a", toJson(result.a) },
            { "b", toJson(result.b) },
            { "layersOnlyInA", result.layersOnlyInA },
            { "layersOnlyInB", result.layersOnlyInB },
            { "wallGap", toJson(result.wallGap) },
            { "pistachioSettings", settings },
            { "layers", std::move(layers) },
        };

        std::ofstream out(file, std::ios::binary);
        out << json.dump(2, ' ', false, nlohmann::json::error_handler_t::replace);
        out.close();
        if (!out) throw std::runtime_error("could not write " + file.u8string());
    }

} // namespace abtest
