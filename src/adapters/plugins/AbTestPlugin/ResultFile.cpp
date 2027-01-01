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
                { "same", gap.same },
            };
        }

        nlohmann::json toJson(const ports::AbWallGaps& gaps)
        {
            return {
                { "outlines", toJson(gaps.outlines) },
                { "holes", toJson(gaps.holes) },
                { "innerWalls", toJson(gaps.innerWalls) },
                { "solid", toJson(gaps.solid) },
            };
        }

        nlohmann::json toJson(const ports::AbLoops& loops)
        {
            return { { "outlines", loops.outlines }, { "holes", loops.holes } };
        }

        void write(const nlohmann::json& json, const std::filesystem::path& file)
        {
            std::ofstream out(file, std::ios::binary);
            out << json.dump(2, ' ', false, nlohmann::json::error_handler_t::replace);
            out.close();
            if (!out) throw std::runtime_error("could not write " + file.u8string());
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
                { "printSeconds", toJson(side.printSeconds) },
                { "pushed", toJson(side.pushed) },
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
                { "loopsA", toJson(layer.loopsA) },
                { "loopsB", toJson(layer.loopsB) },
                { "wallGaps", toJson(layer.gaps) },
            });
        }

        const nlohmann::json json = {
            { "version", 2 },
            { "plate", result.plateName },
            { "a", toJson(result.a) },
            { "b", toJson(result.b) },
            { "layersOnlyInA", result.layersOnlyInA },
            { "layersOnlyInB", result.layersOnlyInB },
            { "layersWithOtherLoops", result.layersWithOtherLoops },
            { "wallGaps", toJson(result.gaps) },
            { "pistachioSettings", settings },
            { "layers", std::move(layers) },
        };

        write(json, file);
    }

    void saveModels(const std::vector<ports::AbModelResult>& models, const std::filesystem::path& file)
    {
        nlohmann::json list = nlohmann::json::array();
        for (const ports::AbModelResult& model : models)
        {
            const ports::AbTestResult& test = model.test;
            list.push_back({
                { "model", model.model },
                { "folder", test.folder },
                { "problem", test.problem },
                { "a", toJson(test.a) },
                { "b", toJson(test.b) },
                { "layersOnlyInA", test.layersOnlyInA },
                { "layersOnlyInB", test.layersOnlyInB },
                { "layersWithOtherLoops", test.layersWithOtherLoops },
                { "wallGaps", toJson(test.gaps) },
            });
        }
        write({ { "version", 1 }, { "models", std::move(list) } }, file);
    }

} // namespace abtest
