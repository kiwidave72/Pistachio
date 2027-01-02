#include "adapters/plugins/ApplicationPlugin/AssemblyFile.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace fs = std::filesystem;

using json = nlohmann::ordered_json;   // what is most useful to read comes first
using ports::BeamPlacing;
using ports::BeamReach;
using ports::BeamSeat;
using ports::ComponentCombination;
using ports::ComponentMate;
using ports::ComponentMod;
using ports::ComponentVersion;
using ports::FrameBeam;
using ports::MateConfidence;
using ports::PartInFile;

namespace {

    using namespace assembly_file;

    constexpr const char* k_type = "pistachio.assembly";
    constexpr int k_version = 1;
    constexpr const char* k_confidences[] = { "possible", "likely", "certain" };   // as in MateConfidence

    // Numbers that belong together on one line, or a matrix takes 16 of them.
    void print(const json& value, const std::string& indent, std::string& text)
    {
        const bool isShort = !value.is_structured() || value.empty()
            || (value.is_array() && std::all_of(value.begin(), value.end(), [](const json& item) { return item.is_number(); }));
        if (isShort)
        {
            text += value.dump(-1, ' ', false, json::error_handler_t::replace);
            return;
        }
        const std::string inner = indent + "  ";
        text += value.is_array() ? "[" : "{";
        bool isFirst = true;
        for (const auto& [key, item] : value.items())
        {
            text += (isFirst ? "\n" : ",\n") + inner;
            isFirst = false;
            if (value.is_object()) text += json(key).dump() + ": ";
            print(item, inner, text);
        }
        text += "\n" + indent + (value.is_array() ? "]" : "}");
    }

    json write(const glm::dvec3& v) { return { v.x, v.y, v.z }; }

    glm::dvec3 readVector(const json& j)
    {
        const glm::dvec3 v(j.at(0).get<double>(), j.at(1).get<double>(), j.at(2).get<double>());
        if (!std::isfinite(v.x) || !std::isfinite(v.y) || !std::isfinite(v.z)) throw std::runtime_error("a number is too large");
        return v;
    }

    // Without axes if it is not turned.
    json write(const glm::dmat4& m)
    {
        json j{ { "position", write(glm::dvec3(m[3])) } };
        if (glm::dmat3(m) != glm::dmat3(1.0))
            j["axes"] = { m[0].x, m[0].y, m[0].z, m[1].x, m[1].y, m[1].z, m[2].x, m[2].y, m[2].z };
        return j;
    }

    glm::dmat4 readPlacement(const json& j)
    {
        glm::dmat4 m(1.0);
        m[3] = glm::dvec4(readVector(j.at("position")), 1.0);
        if (j.contains("axes"))
            for (int column = 0; column < 3; ++column)
                for (int row = 0; row < 3; ++row) m[column][row] = j.at("axes").at(column * 3 + row).get<double>();
        return m;
    }

    json write(const PartInFile& part)
    {
        return { { "name", part.name }, { "parent", part.parent }, { "placement", write(part.placement) } };
    }

    PartInFile readPart(const json& j)
    {
        return { j.at("name").get<std::string>(), j.at("parent").get<std::string>(), readPlacement(j.at("placement")) };
    }

    template<typename Item>
    json writeAll(const std::vector<Item>& items)
    {
        json j = json::array();
        for (const Item& item : items) j.push_back(write(item));
        return j;
    }

    std::vector<PartInFile> readParts(const json& j)
    {
        std::vector<PartInFile> parts;
        for (const json& part : j) parts.push_back(readPart(part));
        return parts;
    }

    MateConfidence readConfidence(const json& j)
    {
        const std::string name = j.get<std::string>();
        for (int i = 0; i < 3; ++i)
            if (name == k_confidences[i]) return static_cast<MateConfidence>(i);
        return MateConfidence::Possible;
    }

    json write(const BeamReach& reach) { return { { "from", reach.from }, { "to", reach.to } }; }
    BeamReach readReach(const json& j) { return { j.at("from").get<double>(), j.at("to").get<double>() }; }

    json write(const BeamPlacing& p)
    {
        return { { "beam", p.beam }, { "side", p.side }, { "isTurned", p.isTurned }, { "count", p.count }, { "shift", p.shift } };
    }

    BeamPlacing readPlacing(const json& j)
    {
        BeamPlacing p;
        p.beam = j.at("beam").get<int>();
        p.side = j.at("side").get<int>();
        p.isTurned = j.at("isTurned").get<bool>();
        p.count = j.at("count").get<int>();
        p.shift = j.at("shift").get<double>();
        return p;
    }

    // The files are in a list of their own, and everything else has a place in it.
    class Writer
    {
    public:
        explicit Writer(const SavedAssembly& assembly) : m_assembly(assembly) {}

        json write() const
        {
            const auto& found = m_assembly.found;
            json j{ { "type", k_type }, { "version", k_version }, { "units", "mm" } };
            j["files"] = json::array();
            for (const CadFile& file : m_assembly.files)
                j["files"].push_back({ { "path", file.path }, { "relativePath", file.relativePath }, { "hash", file.hash },
                    { "repository", { { "name", file.repositoryName }, { "url", file.repositoryUrl }, { "path", file.pathInRepository } } } });
            j["printer"] = { { "file", place(m_assembly.printer) }, { "slot", found.slot }, { "lowestNow", found.lowestNow },
                { "replacedParts", writeAll(found.replacedParts) } };
            j["toolhead"] = found.combinations.empty() ? json() : toolhead(found.combinations.front());

            j["mods"] = json::array();
            for (size_t i = 0; i < found.mods.size(); ++i)
            {
                j["mods"].push_back(mod(found.mods[i]));
                if (const auto placing = m_assembly.placings.find(static_cast<int>(i)); placing != m_assembly.placings.end())
                    j["mods"].back()["placing"] = ::write(placing->second);
            }
            j["beams"] = json::array();
            for (const FrameBeam& beam : found.beams)
                j["beams"].push_back({ { "name", beam.name }, { "axis", beam.axis }, { "min", ::write(beam.min) }, { "max", ::write(beam.max) } });

            j["visibility"] = json::array();
            for (const PartVisibility& part : m_assembly.visibility)
                j["visibility"].push_back({ { "file", part.file }, { "part", ::write(part.part) }, { "isVisible", part.isVisible } });
            return j;
        }

    private:
        // In the list of files. Null for no file.
        json place(const std::string& path) const
        {
            for (size_t i = 0; i < m_assembly.files.size(); ++i)
                if (!path.empty() && m_assembly.files[i].path == path) return i;
            return nullptr;
        }

        json toolhead(const ComponentCombination& combination) const
        {
            json mates = json::array();
            for (const ComponentMate& mate : combination.mates)
                mates.push_back({ { "file", place(mate.file) }, { "partOnFile", mate.partOnFile }, { "partBefore", mate.partBefore },
                    { "connector", mate.connector }, { "gap", mate.gap }, { "placement", ::write(mate.placement) },
                    { "reasons", mate.reasons }, { "doubts", mate.doubts }, { "leftOut", writeAll(mate.leftOut) } });
            return { { "mates", mates }, { "confidence", k_confidences[static_cast<int>(combination.confidence)] },
                { "hasNozzle", combination.hasNozzle }, { "nozzle", ::write(combination.nozzle) }, { "overlaps", combination.overlaps } };
        }

        json mod(const ComponentMod& mod) const
        {
            json j{ { "file", place(mod.file) }, { "kind", mod.kind }, { "part", mod.part }, { "partBefore", mod.partBefore },
                { "place", mod.place }, { "toolhead", place(mod.toolhead) }, { "isOnToolheadNow", mod.isOnToolheadNow },
                { "placements", writeAll(mod.placements) }, { "confidence", k_confidences[static_cast<int>(mod.confidence)] },
                { "reasons", mod.reasons }, { "doubts", mod.doubts }, { "leftOut", writeAll(mod.leftOut) },
                { "replaced", writeAll(mod.replaced) }, { "moved", writeAll(mod.moved) }, { "movedBy", ::write(mod.movedBy) } };
            if (!mod.seat) return j;
            j["seat"] = { { "point", ::write(mod.seat->point) }, { "normal", ::write(mod.seat->normal) },
                { "along", ::write(mod.seat->along) }, { "screws", mod.seat->screws } };
            j["versions"] = json::array();
            for (const ComponentVersion& version : mod.versions)
                j["versions"].push_back({ { "toolhead", place(version.toolhead) }, { "name", version.name },
                    { "leftOut", writeAll(version.leftOut) }, { "reach", ::write(version.reach) } });
            return j;
        }

        const SavedAssembly& m_assembly;
    };

    class Reader
    {
    public:
        Reader(const json& j, const std::function<std::string(const CadFile&)>& locate) : m_json(j), m_locate(locate) {}

        SavedAssembly read()
        {
            for (const json& j : m_json.at("files"))
            {
                CadFile file;
                j.at("path").get_to(file.path);
                j.at("relativePath").get_to(file.relativePath);
                j.at("hash").get_to(file.hash);
                const json& repository = j.at("repository");
                repository.at("name").get_to(file.repositoryName);
                repository.at("url").get_to(file.repositoryUrl);
                repository.at("path").get_to(file.pathInRepository);
                file.path = m_locate(file);
                m_assembly.files.push_back(std::move(file));
            }

            auto& found = m_assembly.found;
            const json& printer = m_json.at("printer");
            m_assembly.printer = path(printer.at("file"));
            if (m_assembly.printer.empty()) throw std::runtime_error("there is no printer in it");
            printer.at("slot").get_to(found.slot);
            printer.at("lowestNow").get_to(found.lowestNow);
            found.replacedParts = readParts(printer.at("replacedParts"));
            if (!m_json.at("toolhead").is_null()) found.combinations.push_back(toolhead(m_json.at("toolhead")));

            for (const json& j : m_json.at("beams"))
            {
                FrameBeam beam{ j.at("name").get<std::string>(), j.at("axis").get<int>(), readVector(j.at("min")), readVector(j.at("max")) };
                if (beam.axis < 0 || beam.axis > 2) throw std::runtime_error("a beam has no direction");
                found.beams.push_back(std::move(beam));
            }
            for (const json& j : m_json.at("mods"))
            {
                found.mods.push_back(mod(j));
                if (found.mods.back().seat) m_assembly.placings[static_cast<int>(found.mods.size()) - 1] = placing(j.at("placing"), found.mods.back());
            }
            for (const json& j : m_json.at("visibility"))
                m_assembly.visibility.push_back({ j.at("file").get<int>(), readPart(j.at("part")), j.at("isVisible").get<bool>() });
            return std::move(m_assembly);
        }

    private:
        std::string path(const json& place) const
        {
            return place.is_null() ? std::string() : m_assembly.files.at(place.get<size_t>()).path;
        }

        std::string neededPath(const json& place) const
        {
            if (place.is_null()) throw std::runtime_error("a file is missing from its list");
            return path(place);
        }

        ComponentCombination toolhead(const json& j) const
        {
            ComponentCombination combination;
            for (const json& m : j.at("mates"))
            {
                ComponentMate mate;
                mate.file = neededPath(m.at("file"));
                m.at("partOnFile").get_to(mate.partOnFile);
                m.at("partBefore").get_to(mate.partBefore);
                m.at("connector").get_to(mate.connector);
                m.at("gap").get_to(mate.gap);
                mate.placement = readPlacement(m.at("placement"));
                m.at("reasons").get_to(mate.reasons);
                m.at("doubts").get_to(mate.doubts);
                mate.leftOut = readParts(m.at("leftOut"));
                combination.mates.push_back(std::move(mate));
            }
            if (combination.mates.empty()) throw std::runtime_error("the toolhead has no files");
            combination.confidence = readConfidence(j.at("confidence"));
            j.at("hasNozzle").get_to(combination.hasNozzle);
            combination.nozzle = readVector(j.at("nozzle"));
            j.at("overlaps").get_to(combination.overlaps);
            return combination;
        }

        ComponentMod mod(const json& j) const
        {
            ComponentMod mod;
            mod.file = neededPath(j.at("file"));
            j.at("kind").get_to(mod.kind);
            j.at("part").get_to(mod.part);
            j.at("partBefore").get_to(mod.partBefore);
            j.at("place").get_to(mod.place);
            mod.toolhead = path(j.at("toolhead"));
            j.at("isOnToolheadNow").get_to(mod.isOnToolheadNow);
            for (const json& placement : j.at("placements")) mod.placements.push_back(readPlacement(placement));
            mod.confidence = readConfidence(j.at("confidence"));
            j.at("reasons").get_to(mod.reasons);
            j.at("doubts").get_to(mod.doubts);
            mod.leftOut = readParts(j.at("leftOut"));
            mod.replaced = readParts(j.at("replaced"));
            mod.moved = readParts(j.at("moved"));
            mod.movedBy = readVector(j.at("movedBy"));
            if (!j.contains("seat")) return mod;

            const json& seat = j.at("seat");
            mod.seat = BeamSeat{ readVector(seat.at("point")), readVector(seat.at("normal")), readVector(seat.at("along")), seat.at("screws").get<int>() };
            for (const json& version : j.at("versions"))
                mod.versions.push_back({ path(version.at("toolhead")), version.at("name").get<std::string>(),
                    readParts(version.at("leftOut")), readReach(version.at("reach")) });
            if (mod.versions.empty()) throw std::runtime_error("a mod for a beam has no size");
            return mod;
        }

        BeamPlacing placing(const json& j, ComponentMod& mod) const
        {
            mod.placing = readPlacing(j);
            const auto& p = mod.placing;
            if (p.beam < 0 || p.beam >= static_cast<int>(m_assembly.found.beams.size()) || p.side < 0 || p.side >= BeamPlacing::k_sides
                || p.count < 1 || !std::isfinite(p.shift))
                throw std::runtime_error("a mod is on a beam that is not there");
            return p;
        }

        const json& m_json;
        const std::function<std::string(const CadFile&)>& m_locate;
        SavedAssembly m_assembly;
    };

}

std::string assembly_file::toText(SavedAssembly assembly, const fs::path& folder)
{
    for (CadFile& file : assembly.files) file.relativePath = fs::u8path(file.path).lexically_relative(folder).generic_u8string();
    std::string text;
    print(Writer(assembly).write(), "", text);
    return text + "\n";
}

SavedAssembly assembly_file::fromText(const std::string& text, const std::function<std::string(const CadFile&)>& locate)
{
    const json j = json::parse(text, nullptr, false);
    if (!j.is_object() || !j.contains("type") || j["type"] != k_type) throw std::runtime_error("it is not an assembly file");
    try
    {
        if (j.at("version").get<int>() > k_version) throw std::runtime_error("it is from a newer version of Pistachio");
        return Reader(j, locate).read();
    }
    catch (const std::out_of_range&)
    {
        throw std::runtime_error("it is damaged");
    }
    catch (const json::exception&)
    {
        throw std::runtime_error("it is damaged");
    }
}
