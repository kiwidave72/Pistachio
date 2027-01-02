#include "adapters/plugins/ComponentResolverPlugin/ComponentResolver.h"

#include "adapters/plugins/ComponentResolverPlugin/BeamMount.h"
#include "adapters/loaders/StepArchive.h"
#include "adapters/plugins/ComponentResolverPlugin/LeftOut.h"
#include "adapters/plugins/ComponentResolverPlugin/Mating.h"
#include "adapters/plugins/ComponentResolverPlugin/Mods.h"
#include "adapters/plugins/ComponentResolverPlugin/PartPlaces.h"
#include "ports/IComponentFeatureReader.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <limits>
#include <map>
#include <regex>
#include <set>
#include <tuple>

using domain::v1::ComponentFile;
using domain::v1::ComponentPart;
using domain::v1::PartShape;
using ports::ComponentCombination;
using ports::ComponentMate;
using ports::ComponentResolveResult;
using ports::MateConfidence;

namespace {

    using namespace resolver;

    constexpr size_t k_longestChain = 4;     // files between the rail and the toolhead, with the toolhead
    constexpr double k_overlap = 1.0;        // mm, less is two parts that touch

    // The nozzle itself, not its mount or its light.
    bool isNozzle(const ComponentFile& file, const ComponentPart& part)
    {
        if (part.shape < 0 || lowerCase(part.name).find("nozzle") == std::string::npos) return false;
        const glm::dvec3 size = file.shapes[part.shape].size();
        const double longest = std::max({ size.x, size.y, size.z }), shortest = std::min({ size.x, size.y, size.z });
        return longest < 30.0 && shortest < 12.0 && longest > 4.0;
    }

    // A hot end, or a part of one. For files that have no nozzle in them.
    bool isHotEnd(const ComponentFile& file, int part)
    {
        static const std::regex words("hot[ _-]?end", std::regex::icase);
        static const std::regex others("mount|duct|cover|cooling|guide|spacer|[ _-]fan", std::regex::icase);
        if (file.parts[part].shape < 0 || isFastener(file.parts[part].name)) return false;
        for (; part >= 0; part = file.parts[part].parent)
            if (std::regex_search(file.parts[part].name, words) && !std::regex_search(file.parts[part].name, others)) return true;
        return false;
    }

    bool isToolheadName(const std::string& name)
    {
        static const std::regex words("nozzle|hot[ _-]?end|toolhead|tool[ _-]head|heat[ _-]?block|extruder|heatbreak", std::regex::icase);
        return std::regex_search(name, words);
    }

    Component describe(ComponentFile file)
    {
        Component component;
        const std::filesystem::path path = std::filesystem::u8path(file.path);
        component.name = path.stem().u8string();
        component.folder = path.parent_path().u8string();
        component.connectors = findConnectors(file);
        component.isToolhead = std::any_of(file.parts.begin(), file.parts.end(),
            [&](const ComponentPart& part) { return isNozzle(file, part); });
        for (int i = 0; i < static_cast<int>(file.parts.size()) && !component.isToolhead; ++i) component.isToolhead = isHotEnd(file, i);
        component.file = std::move(file);
        return component;
    }

    // The rail block that the toolhead is on, and the smallest assembly with both.
    struct Slot
    {
        const RailBlock* block = nullptr;
        int assembly = -1;
    };

    Slot findSlot(const Component& printer)
    {
        const ComponentFile& file = printer.file;
        std::vector<int> depth(file.parts.size(), 0);
        for (size_t i = 0; i < file.parts.size(); ++i)
            if (file.parts[i].parent >= 0) depth[i] = depth[file.parts[i].parent] + 1;

        // Assemblies with something of a toolhead in them.
        std::set<int> withToolhead;
        for (int i = 0; i < static_cast<int>(file.parts.size()); ++i)
        {
            if (!isToolheadName(file.parts[i].name)) continue;
            for (int part = file.parts[i].parent; part >= 0; part = file.parts[part].parent) withToolhead.insert(part);
        }

        Slot best;
        for (const RailBlock& block : printer.connectors.blocks)
        {
            for (int part = file.parts[block.part].parent; part >= 0; part = file.parts[part].parent)
            {
                if (!withToolhead.count(part)) continue;
                if (!best.block || depth[part] > depth[best.assembly]) best = { &block, part };
                break;
            }
        }
        return best;
    }

    // What is next to the block in its assembly rides on it. Its own assembly, with
    // the seals and end caps, is part of the block.
    std::set<int> partsToReplace(const ComponentFile& file, const Slot& slot, ComponentResolveResult& result)
    {
        int block = slot.block->part;
        while (file.parts[block].parent != slot.assembly) block = file.parts[block].parent;

        std::set<int> replaced;
        for (int i = 0; i < static_cast<int>(file.parts.size()); ++i)
        {
            if (!isIn(file, i, slot.assembly) || i == slot.assembly || isIn(file, i, block)) continue;
            replaced.insert(i);
            if (file.parts[i].parent != slot.assembly) continue;
            result.replacedParts.push_back(inFile(file, i));
            if (!isFastener(file.parts[i].name)) result.replaced.push_back(file.parts[i].name);
        }
        return replaced;
    }

    // Long straight parts near the block, such as its rail and the beam behind it.
    // For others, such as a belt, a box around them says nothing.
    std::vector<Box> obstacles(const ComponentFile& file, const Slot& slot, const std::set<int>& replaced)
    {
        const Box block = boxOf(file, file.parts[slot.block->part]);
        std::vector<Box> boxes;
        for (int i = 0; i < static_cast<int>(file.parts.size()); ++i)
        {
            const ComponentPart& part = file.parts[i];
            if (part.shape < 0 || replaced.count(i) || i == slot.block->part || isFastener(part.name)) continue;
            const PartShape& shape = file.shapes[part.shape];
            const glm::dvec3 size = shape.size();
            if (std::max({ size.x, size.y, size.z }) < 100.0 || shape.volume < 0.3 * size.x * size.y * size.z) continue;
            const Box box = boxOf(file, part);
            bool isNear = true;
            for (int axis = 0; axis < 3; ++axis)
                isNear = isNear && box.min[axis] < block.max[axis] + 50.0 && box.max[axis] > block.min[axis] - 50.0;
            if (isNear) boxes.push_back(box);
        }
        return boxes;
    }

    // On the side of the block that things are screwed to, and not behind the rail.
    bool isInFront(const RailBlock& block, const glm::dvec3& point)
    {
        double face = std::numeric_limits<double>::lowest();
        for (const ScrewHole& hole : block.side.holes) face = std::max(face, hole.end);
        return glm::dot(point, block.side.normal) > face;
    }

    struct Step
    {
        int component = -1;
        Mate mate;
        glm::dmat4 placement{ 1.0 };   // onto the printer
    };

    // In bytes of STEP files, more or less.
    constexpr double k_workPerFile = 200'000.0;
    constexpr double k_workToCheck = 0.02;   // to see if a file has to be read, next to reading it

    struct Work
    {
        double done = 0.0, left = 0.0;

        void finish(double amount)
        {
            done += amount;
            left -= amount;
        }
        double fraction() const { return done <= 0.0 ? 0.0 : done / (done + std::max(left, 0.0)); }
    };

    class Search
    {
    public:
        Search(const Component& printer, const std::vector<Component>& components, const Slot& slot, const std::vector<Box>& obstacles,
            bool isToolheadInFront)
            : m_printer(printer), m_components(components), m_slot(slot), m_obstacles(obstacles), m_isToolheadInFront(isToolheadInFront) {}

        // The best way for every chain of files that ends at a toolhead.
        std::map<std::vector<int>, ComponentCombination> found;
        std::set<int> reached;      // files that fit on the printer, directly or not
        std::set<int> toToolhead;   // those that are in a combination

        void run()
        {
            for (int i = 0; i < static_cast<int>(m_components.size()); ++i)
                for (const Mate& mate : matesOnBlock(m_components[i], m_printer, *m_slot.block)) follow({ { i, mate, mate.placement } });
        }

    private:
        const std::vector<Mate>& matesBetween(int added, int before)
        {
            const auto [known, isNew] = m_mates.emplace(std::make_pair(added, before), std::vector<Mate>());
            if (isNew)
            {
                const Component& a = m_components[added];
                const Component& b = m_components[before];
                known->second = matesByPins(a, b);
                // Every printed part has screw holes, so only for what holds a toolhead.
                if (known->second.empty() && a.isToolhead) known->second = matesByScrews(a, b);
            }
            return known->second;
        }

        void follow(const std::vector<Step>& steps)
        {
            const int last = steps.back().component;
            if (m_components[last].isToolhead)
            {
                finish(steps);
                return;
            }
            reached.insert(last);
            if (steps.size() >= k_longestChain) return;
            for (int next = 0; next < static_cast<int>(m_components.size()); ++next)
            {
                if (std::any_of(steps.begin(), steps.end(), [&](const Step& step) { return step.component == next; })) continue;
                for (const Mate& mate : matesBetween(next, last))
                {
                    std::vector<Step> longer = steps;
                    longer.push_back({ next, mate, steps.back().placement * mate.placement });
                    follow(longer);
                }
            }
        }

        void finish(const std::vector<Step>& steps)
        {
            ComponentCombination combination;
            const Step& toolhead = steps.back();
            if (!findNozzle(m_components[toolhead.component].file, toolhead.placement, combination)) return;
            if (m_isToolheadInFront && !isInFront(*m_slot.block, combination.nozzle)) return;

            std::set<std::string> overlaps;
            int inside = 0, parts = 0;
            std::vector<std::set<int>> leftOut;
            for (size_t i = 0; i < steps.size(); ++i)
            {
                // The same for many chains.
                const Joint joint{ steps[i].mate.partOnAdded, steps[i].mate.replacedPart, i + 1 < steps.size() ? steps[i + 1].mate.partOnOther : -1, i > 0 };
                const auto [known, isNew] = m_leftOut.emplace(std::make_tuple(steps[i].component, joint.part, joint.replaced, joint.used, joint.isOnHolder), std::set<int>());
                if (isNew) known->second = partsToLeaveOut(m_components[steps[i].component], joint);
                leftOut.push_back(known->second);
                findOverlaps(m_components[steps[i].component].file, steps[i].placement, leftOut.back(), overlaps, inside, parts);
            }
            combination.overlaps.assign(overlaps.begin(), overlaps.end());

            size_t fewestReasons = std::numeric_limits<size_t>::max(), doubts = 0;
            int score = 0;
            std::vector<int> files;
            for (size_t i = 0; i < steps.size(); ++i)
            {
                const Mate& mate = steps[i].mate;
                const Component& component = m_components[steps[i].component];
                const Component& before = i > 0 ? m_components[steps[i - 1].component] : m_printer;
                combination.mates.push_back({ component.file.path, component.file.parts[mate.partOnAdded].name,
                    before.file.parts[mate.partOnOther].name, mate.connector, mate.gap, steps[i].placement, mate.reasons, mate.doubts,
                    {} });
                for (const int part : leftOut[i]) combination.mates.back().leftOut.push_back(inFile(component.file, part));
                fewestReasons = std::min(fewestReasons, mate.reasons.size());
                doubts += mate.doubts.size();
                score += mate.score;
                files.push_back(steps[i].component);
                toToolhead.insert(steps[i].component);
            }
            if (inside * 4 > parts)
            {
                combination.mates.back().doubts.push_back("a large part of it is inside the rail or the frame of the printer");
                ++doubts;
            }
            combination.confidence = fewestReasons >= 2 && doubts == 0 ? MateConfidence::Certain
                : fewestReasons >= 2 || doubts == 0 ? MateConfidence::Likely : MateConfidence::Possible;

            const auto known = m_scores.find(files);
            if (known == m_scores.end() || score > known->second)
            {
                m_scores[files] = score;
                found[files] = std::move(combination);
            }
            else if (score == known->second && !isSamePlace(found[files], combination))
            {
                // Two places that are as good as each other. The one with fewer overlaps is shown.
                if (combination.overlaps.size() < found[files].overlaps.size()) std::swap(found[files], combination);
                found[files].confidence = MateConfidence::Possible;
                found[files].mates.back().doubts = { "it fits in another way too, which looks as good" };
            }
        }

        static bool isSamePlace(const ComponentCombination& a, const ComponentCombination& b)
        {
            return glm::length(a.nozzle - b.nozzle) < 1.0;
        }

        // False if the nozzle does not point down in this place. Many files have several
        // nozzles in them, for different hot ends. The tip is where most of them have it.
        static bool findNozzle(const ComponentFile& file, const glm::dmat4& placement, ComponentCombination& combination)
        {
            Box all;
            std::vector<glm::dvec3> tips, hotEnds;
            for (int i = 0; i < static_cast<int>(file.parts.size()); ++i)
            {
                const ComponentPart& part = file.parts[i];
                if (part.shape < 0) continue;
                const Box box = boxOf(file, part, placement);
                all.add(box);
                const glm::dvec3 tip((box.min.x + box.max.x) * 0.5, (box.min.y + box.max.y) * 0.5, box.min.z);
                if (isNozzle(file, part)) tips.push_back(tip);
                else if (isHotEnd(file, i)) hotEnds.push_back(tip);
            }
            combination.hasNozzle = !tips.empty();
            if (tips.empty())
            {
                combination.nozzle = *std::min_element(hotEnds.begin(), hotEnds.end(),
                    [](const glm::dvec3& a, const glm::dvec3& b) { return a.z < b.z; });
            }
            size_t most = 0;
            for (const glm::dvec3& tip : tips)
            {
                const size_t count = std::count_if(tips.begin(), tips.end(), [&](const glm::dvec3& other) { return glm::length(other - tip) < 0.5; });
                if (count < most || (count == most && tip.z <= combination.nozzle.z)) continue;
                most = count;
                combination.nozzle = tip;
            }
            return combination.nozzle.z < all.min.z + 0.33 * (all.max.z - all.min.z);
        }

        void findOverlaps(const ComponentFile& file, const glm::dmat4& placement, const std::set<int>& leftOut, std::set<std::string>& names,
            int& inside, int& parts) const
        {
            for (int i = 0; i < static_cast<int>(file.parts.size()); ++i)
            {
                const ComponentPart& part = file.parts[i];
                if (leftOut.count(i)) continue;
                // The rail and block in another file are the ones of the printer.
                if (part.shape < 0 || isFastener(part.name) || isRail(file, part)) continue;
                const Box box = boxOf(file, part, placement);
                bool isInside = false;
                for (const Box& obstacle : m_obstacles)
                {
                    const glm::dvec3 common = glm::min(box.max, obstacle.max) - glm::max(box.min, obstacle.min);
                    if (common.x > k_overlap && common.y > k_overlap && common.z > k_overlap) isInside = true;
                }
                ++parts;
                if (!isInside) continue;
                ++inside;
                names.insert(part.name);
            }
        }

        static bool isRail(const ComponentFile& file, const ComponentPart& part)
        {
            static const std::regex words("mgn|rail|2020|extrusion", std::regex::icase);
            if (std::regex_search(part.name, words) && !std::regex_search(part.name, std::regex("mount|carriage_|adapter", std::regex::icase))) return true;
            return part.parent >= 0 && isRail(file, file.parts[part.parent]);
        }

        const Component& m_printer;
        const std::vector<Component>& m_components;
        const Slot& m_slot;
        const std::vector<Box>& m_obstacles;
        const bool m_isToolheadInFront;   // of the block, in the printer's file
        std::map<std::pair<int, int>, std::vector<Mate>> m_mates;
        std::map<std::vector<int>, int> m_scores;
        std::map<std::tuple<int, int, int, int, bool>, std::set<int>> m_leftOut;   // by the file and its Joint
    };

}

ComponentResolveResult ComponentResolver::resolve(const std::string& printerPath, const std::vector<std::string>& files,
    const std::function<bool(const std::string&, double)>& progress)
{
    ComponentResolveResult result;
    ports::IComponentFeatureReader* reader = m_reader();
    if (!reader)
    {
        result.problem = "STEP files can't be read, because this Pistachio was built without OpenCASCADE";
        return result;
    }

    // First what is known already, so that the progress is that of what has to be read.
    struct Source
    {
        std::string path;
        double work = 0.0;   // of reading it
        FeatureStore::Known known = FeatureStore::Known::Nothing;
        ComponentFile file;
        std::string problem;
    };
    std::vector<Source> sources;
    Work work;
    for (size_t i = 0; i <= files.size(); ++i)
    {
        const std::string& path = i == 0 ? printerPath : files[i - 1];
        Source& source = sources.emplace_back();
        source.path = path;
        source.work = k_workPerFile + static_cast<double>(adapters::stepSize(path));
        work.left += source.work * (1.0 + k_workToCheck);
    }
    const auto goOn = [&](const std::string& path)
        {
            result.isStopped = progress && !progress(path, work.fraction());
            return !result.isStopped;
        };
    for (Source& source : sources)
    {
        if (!goOn(source.path)) return result;
        source.known = m_store.find(source.path, *reader, source.file);
        work.finish(source.work * k_workToCheck);
        // The printer that toolheads go on is read, also if it is a whole one.
        const bool hasFile = !source.file.parts.empty();
        if (&source == &sources.front() ? hasFile : source.known != FeatureStore::Known::Nothing) work.left -= source.work;
    }
    const auto read = [&](Source& source)
        {
            source.problem = m_store.read(source.path, *reader, source.file);
            work.finish(source.work);
        };

    Source& first = sources.front();
    if (first.file.parts.empty())
    {
        if (!goOn(first.path)) return result;
        read(first);
        if (!first.problem.empty())
        {
            result.problem = "can't read the printer: " + first.problem;
            return result;
        }
    }
    const Component printer = describe(std::move(first.file));
    const Slot slot = findSlot(printer);
    if (!slot.block)
    {
        result.problem = printer.connectors.blocks.empty() ? "no rail block was found in the file of the printer"
            : "no toolhead was found next to a rail block in the file of the printer";
        return result;
    }

    std::vector<Component> components;
    std::vector<Component> loose;   // parts for printing, that can be a mod but no toolhead
    for (size_t i = 1; i < sources.size(); ++i)
    {
        Source& source = sources[i];
        if (source.known == FeatureStore::Known::IsPrinter) continue;
        if (source.known == FeatureStore::Known::Nothing)
        {
            if (!goOn(source.path)) return result;
            read(source);
        }
        if (!source.problem.empty()) continue;
        (source.file.isForPrinting ? loose : components).push_back(describe(std::move(source.file)));
    }
    for (size_t i = 1; i < sources.size(); ++i)
    {
        const std::string name = std::filesystem::path(sources[i].path).u8string();
        if (sources[i].known == FeatureStore::Known::IsPrinter) result.printers.push_back(name);
        else if (!sources[i].problem.empty()) result.problems.push_back(name + ": " + sources[i].problem);
    }

    const ComponentFile& file = printer.file;
    const int parent = file.parts[slot.block->part].parent;
    result.slot = std::string(slot.block->size->name) + " rail block in " + file.parts[parent].name;
    const std::set<int> replaced = partsToReplace(file, slot, result);
    Box now;
    for (const int part : replaced)
        if (file.parts[part].shape >= 0) now.add(boxOf(file, file.parts[part]));
    if (!replaced.empty()) result.lowestNow = now.min.z;

    // What goes on a beam and not on a rail is no toolhead, also if it has one in it:
    // a tool dock.
    if (const auto frame = findFrame(file))
        for (Component& component : components)
            if (component.isToolhead && component.connectors.mounts.empty() && isMadeForBeam(component.file, frame->beam)) component.isToolhead = false;

    const std::vector<Box> boxes = obstacles(file, slot, replaced);
    const bool isToolheadInFront = !replaced.empty() && isInFront(*slot.block, (now.min + now.max) * 0.5);
    Search search(printer, components, slot, boxes, isToolheadInFront);
    search.run();

    if (!goOn(printerPath)) return result;
    std::vector<ModTarget> targets{ { &printer, "", replaced } };
    std::vector<const Component*> others;
    for (int i = 0; i < static_cast<int>(components.size()); ++i)
    {
        // The parts of a toolhead belong together, and it is in the list already.
        if (!search.toToolhead.count(i)) others.push_back(&components[i]);
        else if (components[i].isToolhead) targets.push_back({ &components[i], components[i].file.path, {} });
    }
    for (const Component& component : loose) others.push_back(&component);
    FoundMods mods = findMods(targets, others);
    result.mods = std::move(mods.mods);
    result.beams = std::move(mods.beams);
    std::set<std::string> modFiles;
    for (const auto& mod : result.mods) modFiles.insert(mod.file);

    for (auto& [chain, combination] : search.found) result.combinations.push_back(std::move(combination));
    std::stable_sort(result.combinations.begin(), result.combinations.end(), [](const ComponentCombination& a, const ComponentCombination& b)
        {
            if (a.confidence != b.confidence) return a.confidence > b.confidence;
            return a.mates.size() < b.mates.size();
        });
    for (int i = 0; i < static_cast<int>(components.size()); ++i)
    {
        if (search.toToolhead.count(i) || modFiles.count(components[i].file.path)) continue;
        (search.reached.count(i) ? result.unfinished : result.unused).push_back(components[i].file.path);
    }
    for (const Component& component : loose)
        if (!modFiles.count(component.file.path)) result.unused.push_back(component.file.path);
    return result;
}
