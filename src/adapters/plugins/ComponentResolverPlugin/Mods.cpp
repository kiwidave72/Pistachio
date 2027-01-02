#include "adapters/plugins/ComponentResolverPlugin/Mods.h"

#include "adapters/plugins/ComponentResolverPlugin/BeamMount.h"
#include "adapters/plugins/ComponentResolverPlugin/FrameMount.h"
#include "adapters/plugins/ComponentResolverPlugin/PartPlaces.h"
#include "adapters/plugins/ComponentResolverPlugin/Solid.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <map>
#include <memory>
#include <regex>
#include <thread>
#include <unordered_map>

using domain::v1::ComponentFile;
using domain::v1::ComponentPart;
using ports::ComponentMod;
using ports::MateConfidence;

namespace {

    using namespace resolver;

    constexpr double k_leastVolume = 800.0;    // mm3, smaller parts are alike too easily
    constexpr int k_mostParts = 60;            // with more in it, a file is not one mod but has several things in it
    constexpr size_t k_leastOfSet = 2;         // parts that fit in the same way, for one of those things
    constexpr size_t k_surelySet = 4;
    constexpr double k_supportSpace = 0.4;     // for a part in a place that another part suggests
    constexpr double k_supportFlats = 0.2;
    constexpr double k_coveredPart = 0.6;      // of the box of a part that is in the boxes of new ones
    constexpr double k_coveredScrew = 0.9;
    constexpr double k_filled = 0.1;           // of its box, or else the box says nothing about a part
    constexpr double k_certainScore = 1.05;
    constexpr double k_likelyScore = 0.9;
    constexpr double k_samePlace = 0.5;        // mm
    constexpr double k_overlap = 0.1;          // of the volume of the box

    constexpr const char* k_topHats = "Top hats";
    constexpr const char* k_doors = "Doors and panels";
    constexpr const char* k_docks = "Tool docks";
    constexpr const char* k_onBeam = "Screwed to a beam";

    // Every printer and toolhead has these, and they are the same for all.
    bool isCommonPart(const std::string& name)
    {
        static const std::regex words("mgn\\s*-?\\d|\\brail\\b|20[ _-]?20|hfsb|extrusion|\\bbearing|pulley|\\bbelt\\b|heat[ _-]?(er|block|break)|nozzle|\\bsock\\b|silicone|carrier|knob|impeller",
            std::regex::icase);
        return isFastener(name) || isBoughtPart(name) || std::regex_search(name, words);
    }

    // The names of a part and of what it is in, for the kind of mod.
    std::string namesOf(const ComponentFile& file, int part)
    {
        std::string names;
        for (; part >= 0; part = file.parts[part].parent) names += file.parts[part].name + "\n";
        return names;
    }

    // CAD programs give many parts a name that says nothing.
    std::string tellingName(const ComponentFile& file, int part)
    {
        static const std::regex empty("(solid|compound|body|part|component|document|product_name|\\d|[ _().])*", std::regex::icase);
        for (; part >= 0; part = file.parts[part].parent)
            if (!std::regex_match(file.parts[part].name, empty)) return file.parts[part].name;
        return std::filesystem::u8path(file.path).stem().u8string();
    }

    std::string kindOf(const std::string& names, bool isOnPrinter)
    {
        struct Kind
        {
            const char* name;
            std::regex words;
            bool isOnPrinter, isOnToolhead;
        };
        const auto flags = std::regex::icase;
        static const std::vector<Kind> kinds = {
            { "Skirts", std::regex("skirt", flags), true, false },
            { k_topHats, std::regex("top[ _-]?hat", flags), true, false },
            { k_doors, std::regex("door|panel|hinge|handle|latch", flags), true, false },
            { "Probes", std::regex("probe|klicky|euclid|beacon|carto|eddy", flags), true, true },
            { "Toolhead boards", std::regex("ebb|nh36|sht|pug|board|pcb", flags), false, true },
            { "Hot end mounts", std::regex("hot[ _-]?end|_he_|revo|dragon|rapido|volcano|\\bcfa\\b|chc|tz-?v6", flags), true, true },
            { "Extruders", std::regex("extruder|sherpa[ _-]?mini|orbiter|wwg2|\\bg2\\b|wwbmg|galileo|clockwork|\\bcw2", flags), true, true },
            { "Cooling and covers", std::regex("duct|cowl|body|faceplate|grill|fan|stealthburner", flags), true, true },
            { "Bed", std::regex("\\bbed\\b|\\bplate\\b", flags), true, false },
            { "Gantry and drives", std::regex("gantry|drive|idler|tension|\\bz\\b|joint|motor", flags), true, false },
            { "Carriages", std::regex("carriage|clamp", flags), true, true } };
        for (const Kind& kind : kinds)
            if ((isOnPrinter ? kind.isOnPrinter : kind.isOnToolhead) && std::regex_search(names, kind.words)) return kind.name;
        return "Other parts";
    }

    // The shapes of a file that can be compared, by their place in ComponentFile::shapes.
    struct Solids
    {
        const Component* component = nullptr;
        std::vector<int> parts;    // those with a shape that is in here
        std::unordered_map<int, Solid> shapes;
        int solidParts = 0;        // without screws and the like
    };

    Solids solidsOf(const Component& component)
    {
        const ComponentFile& file = component.file;
        Solids solids;
        solids.component = &component;
        for (int i = 0; i < static_cast<int>(file.parts.size()); ++i)
        {
            const ComponentPart& part = file.parts[i];
            if (part.shape < 0 || isFastener(part.name)) continue;
            ++solids.solidParts;
            const auto& shape = file.shapes[part.shape];
            if (shape.volume < k_leastVolume || shape.flats.empty() || isCommonPart(part.name)) continue;
            if (part.parent >= 0 && isCommonPart(file.parts[part.parent].name)) continue;
            solids.parts.push_back(i);
            if (!solids.shapes.count(part.shape)) solids.shapes.emplace(part.shape, Solid(shape));
        }
        return solids;
    }

    // A part of the added file on a part of the target.
    struct Match
    {
        int part = -1;
        int target = -1;
        LookAlike like;
        bool isSame = false;
    };

    // Matches that put the file in the same place.
    struct Place
    {
        glm::dmat4 placement{ 1.0 };
        std::vector<Match> matches;

        double score() const
        {
            double sum = 0.0;
            for (const Match& match : matches) sum += match.like.score();
            return sum;
        }
        // How little it is turned, because most files of a project have the same axes.
        double upright() const { return placement[0][0] + placement[1][1] + placement[2][2]; }
    };

    std::vector<Place> placesOn(const Solids& added, const Solids& target)
    {
        std::vector<Place> places;
        std::unordered_map<long long, std::vector<LookAlike>> known;
        const ComponentFile& file = added.component->file;
        const ComponentFile& other = target.component->file;
        for (const int i : added.parts)
        {
            const ComponentPart& part = file.parts[i];
            const Solid& solid = added.shapes.at(part.shape);
            const glm::dvec4 middle((solid.min + solid.max) * 0.5, 1.0);
            // Only what it is most like, or else a skirt also goes on every other skirt.
            double best = 0.0, bestInSpace = 0.0;
            std::vector<Match> matches;
            for (const int j : target.parts)
            {
                const ComponentPart& before = other.parts[j];
                const Solid& solidBefore = target.shapes.at(before.shape);
                if (!hasLikeSize(solid, solidBefore)) continue;
                const long long key = static_cast<long long>(part.shape) << 32 | before.shape;
                auto likes = known.find(key);
                if (likes == known.end()) likes = known.emplace(key, lookAlikes(solid, solidBefore)).first;
                for (const LookAlike& like : likes->second)
                {
                    if (like.isOtherDesign) bestInSpace = std::max(bestInSpace, like.score() + like.space);
                    else best = std::max(best, like.score());
                    matches.push_back({ i, j, like, like.isSame(solid, solidBefore) });
                }
            }
            for (const Match& match : matches)
            {
                if (match.like.score() < best - 0.1) continue;
                if (match.like.isOtherDesign && match.like.score() + match.like.space < bestInSpace - 0.05) continue;
                const glm::dmat4 placement = other.parts[match.target].placement * match.like.placement * glm::inverse(part.placement);
                const auto same = std::find_if(places.begin(), places.end(), [&](const Place& place)
                    {
                        const glm::dvec4 apart = (place.placement - placement) * part.placement * middle;
                        for (int axis = 0; axis < 3; ++axis)
                            if (glm::length(place.placement[axis] - placement[axis]) > 1e-3) return false;
                        return glm::length(apart) < k_samePlace;
                    });
                if (same == places.end()) places.push_back({ placement, { match } });
                else if (std::none_of(same->matches.begin(), same->matches.end(), [&](const Match& m) { return m.part == match.part || m.target == match.target; }))
                    same->matches.push_back(match);
            }
        }
        std::stable_sort(places.begin(), places.end(), [](const Place& a, const Place& b)
            {
                const double difference = a.score() - b.score();
                return std::abs(difference) > 0.02 ? difference > 0.0 : a.upright() > b.upright() + 1e-6;
            });
        return places;
    }

    // All axes are along those of the other file.
    bool isStraight(const glm::dmat4& placement)
    {
        for (int axis = 0; axis < 3; ++axis)
            for (int row = 0; row < 3; ++row)
                if (const double value = std::abs(placement[axis][row]); value > 0.01 && value < 0.99) return false;
        return true;
    }

    std::set<int> partsOf(const Place& place)
    {
        std::set<int> parts;
        for (const Match& match : place.matches) parts.insert(match.part);
        return parts;
    }

    class ModFinder
    {
    public:
        ModFinder(const ModTarget& target, const Solids& solids) : m_target(target), m_solids(solids)
        {
            const ComponentFile& file = target.component->file;
            for (const int i : solids.parts) m_boxes.push_back(boxOf(file, file.parts[i]));
        }

        std::vector<ComponentMod> modsFrom(const Solids& added) const
        {
            std::vector<ComponentMod> mods;
            if (added.solidParts > k_mostParts) return setsFrom(added);
            const ComponentFile& file = added.component->file;

            // The best place for the file. Then other places for parts that are not in
            // it, in files with several loose parts, and the same place on another side.
            std::set<int> usedParts, usedTargets;
            std::vector<std::pair<std::set<int>, size_t>> made;   // the parts that placed a mod
            std::vector<std::vector<Place>> groups;
            for (const Place& place : placesOn(added, m_solids))
            {
                const std::set<int> parts = partsOf(place);
                // Parts that fit together are an assembly, with no loose parts in it.
                if (!made.empty() && made.front().first.size() > 1 && made.front().first != parts) continue;
                if (std::any_of(place.matches.begin(), place.matches.end(), [&](const Match& m) { return usedTargets.count(m.target) != 0; })) continue;
                const auto same = std::find_if(made.begin(), made.end(), [&](const auto& known) { return known.first == parts; });
                if (same != made.end())
                {
                    if (groups[same->second].front().score() - place.score() > 0.1) continue;
                    groups[same->second].push_back(place);
                }
                else
                {
                    if (std::any_of(parts.begin(), parts.end(), [&](int part) { return usedParts.count(part) != 0; })) continue;
                    made.push_back({ parts, groups.size() });
                    groups.push_back({ place });
                }
                usedParts.insert(parts.begin(), parts.end());
                for (const Match& match : place.matches) usedTargets.insert(match.target);
            }

            for (size_t g = 0; g < groups.size(); ++g)
            {
                // The first one brings all that is in the file, but not what has a place of its own
                // or only lies next to it on the plate.
                std::set<int> shown;
                for (int i = 0; i < static_cast<int>(file.parts.size()); ++i)
                {
                    if (file.parts[i].shape < 0) continue;
                    const bool isHere = made[g].first.count(i) != 0;
                    if (isHere || (g == 0 && !usedParts.count(i) && !file.isForPrinting)) shown.insert(i);
                }
                // The very same parts are no change.
                const auto& matches = groups[g].front().matches;
                const bool isSame = std::all_of(matches.begin(), matches.end(), [](const Match& match) { return match.isSame; });
                const auto others = std::count_if(shown.begin(), shown.end(), [&](int i) { return !isCommonPart(file.parts[i].name); });
                if (isSame && others <= static_cast<std::ptrdiff_t>(matches.size())) continue;
                // One part is not enough to say where others go if it can move: a file with
                // a door in it, that is open. Its other parts are no loose ones either.
                if (m_target.toolhead.empty() && others > 1 && matches.size() < 2 && (isSame || !isStraight(groups[g].front().placement))) break;
                mods.push_back(makeMod(file, groups[g], shown));
            }
            return mods;
        }

    private:
        // For a file with many parts: a set for each size of printer, for example, each in
        // an assembly of its own. Several parts of a set have to fit in the same way.
        std::vector<ComponentMod> setsFrom(const Solids& added) const
        {
            std::vector<ComponentMod> mods;
            const ComponentFile& file = added.component->file;
            std::set<int> usedParts, usedTargets;
            for (Place& place : supported(added))
            {
                if (place.matches.size() < k_leastOfSet) continue;
                const int set = setOf(file, place);
                if (set < 0 || place.matches.size() < k_leastOfSet) continue;
                if (std::all_of(place.matches.begin(), place.matches.end(), [](const Match& match) { return match.isSame; })) continue;
                if (std::any_of(place.matches.begin(), place.matches.end(), [&](const Match& match) { return usedTargets.count(match.target) != 0; })) continue;
                std::set<int> shown;
                for (int i = set; i < static_cast<int>(file.parts.size()) && isIn(file, i, set); ++i)
                    if (file.parts[i].shape >= 0) shown.insert(i);
                if (std::any_of(shown.begin(), shown.end(), [&](int part) { return usedParts.count(part) != 0; })) continue;

                std::set<int> replaced;
                ComponentMod mod = makeMod(file, { place }, shown, &replaced);
                mod.part = file.parts[set].name;
                // Not from the name of the file, which has more in it.
                mod.kind = kindOf(namesOf(m_target.component->file, place.matches.front().target) + "\n" + mod.part, m_target.toolhead.empty());
                usedParts.insert(shown.begin(), shown.end());
                // What it replaces is gone, so a smaller set can't go there as well.
                for (const Match& match : place.matches) usedTargets.insert(match.target);
                usedTargets.insert(replaced.begin(), replaced.end());
                mods.push_back(std::move(mod));
            }
            return mods;
        }

        // All places that a part of the file suggests, and those in which the file has the
        // same origin as the printer, with every part that agrees. The one with the most
        // support first.
        std::vector<Place> supported(const Solids& added) const
        {
            std::vector<Place> places = placesOn(added, m_solids);
            for (const glm::dmat3& turn : quarterTurns()) places.push_back({ glm::dmat4(turn), {} });
            const ComponentFile& file = added.component->file;
            const ComponentFile& target = m_target.component->file;
            for (Place& place : places)
            {
                if (!isStraight(place.placement)) continue;
                for (const int i : added.parts)
                {
                    if (std::any_of(place.matches.begin(), place.matches.end(), [&](const Match& match) { return match.part == i; })) continue;
                    const Solid& solid = added.shapes.at(file.parts[i].shape);
                    const Box box = boxOf(file, file.parts[i], place.placement);
                    Match best;
                    for (size_t j = 0; j < m_solids.parts.size(); ++j)
                    {
                        const double common = commonVolume(box, m_boxes[j]);
                        if (common < k_supportSpace * (box.volume() + m_boxes[j].volume() - common)) continue;
                        const ComponentPart& before = target.parts[m_solids.parts[j]];
                        const Solid& solidBefore = m_solids.shapes.at(before.shape);
                        const LookAlike like = compareAt(solid, solidBefore, glm::inverse(before.placement) * place.placement * file.parts[i].placement);
                        if (like.holes < 1 || (like.first + like.second) * 0.5 < k_supportFlats || like.score() <= best.like.score()) continue;
                        best = { i, m_solids.parts[j], like, like.isSame(solid, solidBefore) };
                    }
                    if (best.part >= 0) place.matches.push_back(best);
                }
            }
            std::stable_sort(places.begin(), places.end(), [](const Place& a, const Place& b) { return a.score() > b.score(); });
            return places;
        }

        // The smallest assembly with all of these parts in it. Not the whole file: then it
        // is the one in there with the most of them, and the others are taken out.
        static int setOf(const ComponentFile& file, Place& place)
        {
            int set = file.parts[place.matches.front().part].parent;
            const auto hasAll = [&](int assembly)
                {
                    return std::all_of(place.matches.begin(), place.matches.end(), [&](const Match& match) { return isIn(file, match.part, assembly); });
                };
            while (set >= 0 && !hasAll(set)) set = file.parts[set].parent;
            if (set >= 0 && file.parts[set].parent >= 0) return set;

            std::map<int, size_t> counts;
            for (const Match& match : place.matches)
            {
                int top = match.part;
                while (file.parts[top].parent >= 0 && file.parts[top].parent != set) top = file.parts[top].parent;
                ++counts[top];
            }
            const int most = std::max_element(counts.begin(), counts.end(), [](const auto& a, const auto& b) { return a.second < b.second; })->first;
            auto& matches = place.matches;
            matches.erase(std::remove_if(matches.begin(), matches.end(), [&](const Match& match) { return !isIn(file, match.part, most); }), matches.end());
            return file.parts[most].shape >= 0 ? -1 : matches.size() < k_leastOfSet ? most : setOf(file, place);
        }

        ComponentMod makeMod(const ComponentFile& file, const std::vector<Place>& places, const std::set<int>& shown, std::set<int>* gone = nullptr) const
        {
            const ComponentFile& target = m_target.component->file;
            const Match& best = *std::max_element(places.front().matches.begin(), places.front().matches.end(),
                [](const Match& a, const Match& b) { return a.like.score() < b.like.score(); });

            ComponentMod mod;
            mod.file = file.path;
            mod.toolhead = m_target.toolhead;
            mod.part = tellingName(file, best.part);
            mod.partBefore = tellingName(target, best.target);
            mod.kind = kindOf(namesOf(target, best.target) + "\n" + std::filesystem::u8path(file.path).filename().u8string() + "\n" + mod.part,
                m_target.toolhead.empty());
            for (int i = 0; i < static_cast<int>(file.parts.size()); ++i)
                if (file.parts[i].shape >= 0 && !shown.count(i)) mod.leftOut.push_back(inFile(file, i));

            std::set<int> replaced, alike;
            for (const Place& place : places)
            {
                mod.placements.push_back(place.placement);
                for (const Match& match : place.matches) addReplaced(match.target, replaced, alike);
            }
            const size_t together = places.front().matches.size();
            if (together > 1 && m_target.toolhead.empty()) addCovered(file, places, shown, replaced);
            for (const int part : replaced) mod.replaced.push_back(inFile(target, part));
            if (gone) *gone = replaced;
            mod.isOnToolheadNow = m_target.toolheadNow.count(best.target) != 0;

            const auto percent = static_cast<int>(std::lround((best.like.first + best.like.second) * 50.0));
            mod.reasons.push_back(best.isSame ? "it has the same part" : std::to_string(percent) + "% of its flat sides are the same");
            if (best.like.holes > 0 && !best.isSame)
                mod.reasons.push_back(std::to_string(best.like.holes) + (best.like.holes == 1 ? " hole is" : " holes are") + " in the same place");
            if (together > 1)
                mod.reasons.push_back(std::to_string(together) + " of its parts fit in the same way");

            // The files of toolheads have the parts for every hot end in one place.
            if (m_target.toolhead.empty()) findOverlap(file, places.front(), replaced, alike, mod);
            const double score = best.like.score();
            mod.confidence = (score > k_certainScore || together >= k_surelySet) && mod.doubts.empty() ? MateConfidence::Certain
                : (score > k_likelyScore || together > k_leastOfSet) && mod.doubts.empty() ? MateConfidence::Likely : MateConfidence::Possible;
            return mod;
        }

        // The part, and others like it in the same place: the file of a printer can have
        // the skirts of all its sizes, and that of a toolhead one body for every hot end.
        void addReplaced(int part, std::set<int>& replaced, std::set<int>& alike) const
        {
            const ComponentFile& file = m_target.component->file;
            const Box box = boxOf(file, file.parts[part]);
            const Solid& solid = m_solids.shapes.at(file.parts[part].shape);
            replaced.insert(part);
            alike.insert(part);
            for (size_t i = 0; i < m_solids.parts.size(); ++i)
            {
                const int other = m_solids.parts[i];
                const double common = commonVolume(box, m_boxes[i]), smallest = std::min(box.volume(), m_boxes[i].volume());
                if (common <= 0.9 * smallest || !hasLikeSize(solid, m_solids.shapes.at(file.parts[other].shape))) continue;
                alike.insert(other);
                addWithAssembly(part, other, replaced);
            }
        }

        // What is where several new parts come. They don't have to be like it: a new front
        // can have a bigger display in place of a small one with a cover next to it.
        void addCovered(const ComponentFile& file, const std::vector<Place>& places, const std::set<int>& shown, std::set<int>& replaced) const
        {
            const ComponentFile& target = m_target.component->file;
            std::vector<Box> boxes;
            for (const Place& place : places)
                for (const int i : shown)
                {
                    const Box box = boxOf(file, file.parts[i], place.placement);
                    if (!isFastener(file.parts[i].name) && file.shapes[file.parts[i].shape].volume > k_filled * box.volume()) boxes.push_back(box);
                }
            for (int i = 0; i < static_cast<int>(target.parts.size()); ++i)
            {
                const ComponentPart& part = target.parts[i];
                if (part.shape < 0 || replaced.count(i) || m_target.toolheadNow.count(i)) continue;
                const Box box = boxOf(target, part);
                const double least = (isFastener(part.name) ? k_coveredScrew : k_coveredPart) * box.volume();
                // Of a part that is cut in other places, several new ones cover a bit each.
                if (coveredVolume(box, boxes) > least) replaced.insert(i);
            }
        }

        // Another part in the same place, with what it is in: the display that a printer
        // can have in the place of a plain skirt.
        void addWithAssembly(int part, int other, std::set<int>& replaced) const
        {
            const ComponentFile& file = m_target.component->file;
            replaced.insert(other);
            if (!m_target.toolhead.empty()) return;
            const double largest = 4.0 * boxOf(file, file.parts[part]).volume();
            for (int assembly = file.parts[other].parent; assembly >= 0 && !isIn(file, part, assembly); assembly = file.parts[assembly].parent)
            {
                Box box;
                std::set<int> parts;
                for (int i = 0; i < static_cast<int>(file.parts.size()); ++i)
                {
                    if (file.parts[i].shape < 0 || !isIn(file, i, assembly)) continue;
                    parts.insert(i);
                    box.add(boxOf(file, file.parts[i]));
                }
                if (box.volume() > largest) return;
                replaced.insert(parts.begin(), parts.end());
            }
        }

        // With something that stays, more than what was there before. That would mean that
        // it is for another size.
        void findOverlap(const ComponentFile& file, const Place& place, const std::set<int>& replaced, const std::set<int>& alike, ComponentMod& mod) const
        {
            const ComponentFile& target = m_target.component->file;
            for (const Match& match : place.matches)
            {
                const Box box = boxOf(file, file.parts[match.part], place.placement);
                for (size_t i = 0; i < m_solids.parts.size(); ++i)
                {
                    const int other = m_solids.parts[i];
                    if (replaced.count(other) || m_boxes[i].volume() > 8.0 * box.volume()) continue;
                    // A printer's file can have several sizes of the part. The one that
                    // it is for touches the least.
                    double before = commonVolume(boxOf(target, target.parts[match.target]), m_boxes[i]);
                    for (const int part : alike)
                    {
                        const Box variant = boxOf(target, target.parts[part]);
                        if (commonVolume(variant, box) > 0.4 * box.volume()) before = std::min(before, commonVolume(variant, m_boxes[i]));
                    }
                    if (commonVolume(box, m_boxes[i]) < before + k_overlap * box.volume()) continue;
                    mod.doubts.push_back("it may touch " + tellingName(target, other) + ", so it can be for another size");
                    return;
                }
            }
        }

        const ModTarget& m_target;
        const Solids& m_solids;
        std::vector<Box> m_boxes;   // of the parts in m_solids
    };

    // Runs task(0) to task(count - 1) on all processors.
    template <typename Task>
    void runAll(size_t count, const Task& task)
    {
        std::atomic<size_t> next{ 0 };
        const auto work = [&]()
            {
                for (size_t i = next++; i < count; i = next++) task(i);
            };
        std::vector<std::thread> threads(std::min<size_t>(count, std::max(1u, std::thread::hardware_concurrency())));
        for (auto& thread : threads) thread = std::thread(work);
        for (auto& thread : threads) thread.join();
    }

}

FoundMods resolver::findMods(const std::vector<ModTarget>& targets, const std::vector<const Component*>& files)
{
    std::vector<Solids> targetSolids(targets.size()), fileSolids(files.size());
    runAll(targets.size(), [&](size_t i) { targetSolids[i] = solidsOf(*targets[i].component); });
    runAll(files.size(), [&](size_t i) { fileSolids[i] = solidsOf(*files[i]); });
    std::vector<std::unique_ptr<ModFinder>> finders;
    for (size_t i = 0; i < targets.size(); ++i) finders.push_back(std::make_unique<ModFinder>(targets[i], targetSolids[i]));

    const Component& printer = *targets.front().component;
    const auto frame = findFrame(printer.file);
    std::vector<ports::FrameBeam> beams;
    if (frame) beams = findBeams(printer.file, *frame);
    std::vector<ToolheadName> toolheads;
    for (const ModTarget& target : targets)
    {
        ToolheadName name{ target.toolhead, target.toolhead };
        if (target.toolhead.empty())
            for (const int part : target.toolheadNow) name.text += namesOf(printer.file, part);
        toolheads.push_back(std::move(name));
    }
    std::vector<std::vector<ComponentMod>> found(files.size());
    runAll(files.size(), [&](size_t i)
        {
            if (frame)
            {
                found[i] = mountsOnFront(*files[i], printer, *frame);
                for (ComponentMod& mod : found[i]) mod.kind = k_doors;
                if (auto mod = mountOnTop(*files[i], printer, *frame))
                {
                    mod->kind = k_topHats;
                    found[i].push_back(std::move(*mod));
                }
                if (!found[i].empty()) return;
            }
            for (const auto& finder : finders)
                for (ComponentMod& mod : finder->modsFrom(fileSolids[i])) found[i].push_back(std::move(mod));
            if (!frame || !found[i].empty()) return;
            found[i] = mountsOnBeam(*files[i], *frame, beams, toolheads);
            for (ComponentMod& mod : found[i])
                mod.kind = lowerCase(std::filesystem::u8path(mod.file).filename().u8string()).find("dock") != std::string::npos ? k_docks : k_onBeam;
        });

    std::vector<ComponentMod> mods;
    for (auto& some : found)
        for (ComponentMod& mod : some) mods.push_back(std::move(mod));
    std::stable_sort(mods.begin(), mods.end(), [](const ComponentMod& a, const ComponentMod& b)
        {
            if (a.toolhead != b.toolhead) return a.toolhead < b.toolhead;
            if (a.kind != b.kind) return a.kind < b.kind;
            return a.confidence > b.confidence;
        });
    return { std::move(mods), std::move(beams) };
}
