#include "adapters/plugins/ComponentResolverPlugin/Mating.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cctype>
#include <set>
#include <utility>

using domain::v1::ComponentFile;
using domain::v1::PartShape;

namespace {

    using namespace resolver;

    constexpr double k_holeTolerance = 0.15;    // mm
    constexpr double k_shortestPair = 10.0;     // mm, holes closer together say little about the turn
    constexpr size_t k_leastCopied = 5;         // holes of a part that is replaced. All mounts of a rail block share four.
    constexpr size_t k_mostWays = 3;            // to join the same two files by screws

    // Two patterns of points in a plane, one turned and moved onto the other.
    struct Fit
    {
        std::vector<std::pair<int, int>> pairs;
        double angle = 0.0;
        glm::dvec2 shift{ 0.0 };
        double gap = 0.0;
    };

    glm::dvec2 turned(const glm::dvec2& p, double angle)
    {
        return { p.x * std::cos(angle) - p.y * std::sin(angle), p.x * std::sin(angle) + p.y * std::cos(angle) };
    }

    std::vector<std::pair<int, int>> pairsOf(const std::vector<glm::dvec2>& a, const std::vector<glm::dvec2>& b, double angle,
        const glm::dvec2& shift)
    {
        std::vector<std::pair<int, int>> pairs;
        for (size_t i = 0; i < a.size(); ++i)
        {
            const glm::dvec2 point = turned(a[i], angle) + shift;
            for (size_t j = 0; j < b.size(); ++j)
            {
                if (glm::length(point - b[j]) >= k_holeTolerance) continue;
                pairs.push_back({ static_cast<int>(i), static_cast<int>(j) });
                break;
            }
        }
        return pairs;
    }

    // The best turn and shift for these pairs.
    Fit refine(const std::vector<glm::dvec2>& a, const std::vector<glm::dvec2>& b, std::vector<std::pair<int, int>> pairs)
    {
        glm::dvec2 middleA(0.0), middleB(0.0);
        for (const auto& [i, j] : pairs) { middleA += a[i]; middleB += b[j]; }
        middleA /= static_cast<double>(pairs.size());
        middleB /= static_cast<double>(pairs.size());

        double along = 0.0, across = 0.0;
        for (const auto& [i, j] : pairs)
        {
            const glm::dvec2 p = a[i] - middleA, q = b[j] - middleB;
            along += glm::dot(p, q);
            across += p.x * q.y - p.y * q.x;
        }
        Fit fit;
        fit.angle = std::atan2(across, along);
        fit.shift = middleB - turned(middleA, fit.angle);
        for (const auto& [i, j] : pairs) fit.gap = std::max(fit.gap, glm::length(turned(a[i], fit.angle) + fit.shift - b[j]));
        fit.pairs = std::move(pairs);
        return fit;
    }

    bool isOnOneLine(const std::vector<glm::dvec2>& points, const std::vector<std::pair<int, int>>& pairs, double least)
    {
        double widest = 0.0;
        for (const auto& first : pairs)
        {
            for (const auto& second : pairs)
            {
                const glm::dvec2 u = points[second.first] - points[pairs[0].first];
                const glm::dvec2 v = points[first.first] - points[pairs[0].first];
                widest = std::max(widest, std::abs(u.x * v.y - u.y * v.x));
            }
        }
        return widest < least;
    }

    // mm2, twice the area between three points. Less is almost one line.
    constexpr double k_screwArea = 50.0;
    constexpr double k_pinArea = 10.0;    // the pins of a StealthChanger are 1.4 mm out of line

    // Every way in which at least `least` points fall on each other.
    std::vector<Fit> fitsOf(const std::vector<glm::dvec2>& a, const std::vector<glm::dvec2>& b, size_t least, double leastArea = k_screwArea)
    {
        std::vector<Fit> fits;
        if (a.size() < least || b.size() < least) return fits;

        std::set<std::vector<std::pair<int, int>>> seen;
        for (size_t i = 0; i < a.size(); ++i)
        {
            for (size_t j = i + 1; j < a.size(); ++j)
            {
                const glm::dvec2 edgeA = a[j] - a[i];
                const double length = glm::length(edgeA);
                if (length < k_shortestPair) continue;
                for (size_t k = 0; k < b.size(); ++k)
                {
                    for (size_t l = 0; l < b.size(); ++l)
                    {
                        const glm::dvec2 edgeB = b[l] - b[k];
                        if (k == l || std::abs(glm::length(edgeB) - length) > k_holeTolerance) continue;
                        const double angle = std::atan2(edgeB.y, edgeB.x) - std::atan2(edgeA.y, edgeA.x);
                        auto pairs = pairsOf(a, b, angle, (b[k] + b[l]) * 0.5 - turned((a[i] + a[j]) * 0.5, angle));
                        if (pairs.size() < least || !seen.insert(pairs).second || isOnOneLine(a, pairs, leastArea)) continue;
                        fits.push_back(refine(a, b, std::move(pairs)));
                    }
                }
            }
        }
        return fits;
    }

    std::vector<glm::dvec2> flatten(const std::vector<glm::dvec3>& points, const glm::dmat3& frame)
    {
        std::vector<glm::dvec2> result;
        for (const auto& point : points) result.push_back(glm::dvec2(glm::transpose(frame) * point));
        return result;
    }

    std::vector<glm::dvec3> pointsOf(const ScrewSide& side)
    {
        std::vector<glm::dvec3> points;
        for (const auto& hole : side.holes) points.push_back(hole.axisPoint);
        return points;
    }

    // From a turn and shift in the plane, and the distance along its normal before and after.
    glm::dmat4 placementOf(const Fit& fit, const glm::dmat3& frameA, const glm::dmat3& frameB, double depthA, double depthB)
    {
        const double c = std::cos(fit.angle), s = std::sin(fit.angle);
        const glm::dmat3 turn(glm::dvec3(c, s, 0), glm::dvec3(-s, c, 0), glm::dvec3(0, 0, 1));
        glm::dmat4 placement(frameB * turn * glm::transpose(frameA));
        placement[3] = glm::dvec4(frameB * glm::dvec3(fit.shift, depthB - depthA), 1.0);
        return placement;
    }

    // Side A lies against side B, so that their normals point at each other.
    glm::dmat4 against(const Fit& fit, const ScrewSide& a, const glm::dmat3& frameB, double depthA, double depthB)
    {
        return placementOf(fit, frameAlong(a.normal), frameB, depthA, -depthB);
    }

    std::string distanceText(const RailSize& size)
    {
        char text[32];
        std::snprintf(text, sizeof(text), "%g x %g mm", size.across, size.along);
        return text;
    }

    bool isSameShape(const PartShape& a, const PartShape& b)
    {
        return a.faces == b.faces && std::abs(a.volume - b.volume) < 1e-4 * std::abs(a.volume) + 1e-3
            && glm::length(a.min - b.min) < 0.01 && glm::length(a.max - b.max) < 0.01;
    }

    const std::string& nameOf(const Component& component, int part) { return component.file.parts[part].name; }

    // In the name of the part, or of an assembly that it is in.
    bool isInNames(const ComponentFile& file, int part, const std::string& wanted)
    {
        for (; part >= 0; part = file.parts[part].parent)
            if (lowerCase(file.parts[part].name).find(wanted) != std::string::npos) return true;
        return false;
    }

    std::string familyOf(const RailSize& size)   // mgn12
    {
        const std::string name = lowerCase(size.name);
        return name.substr(0, name.size() - 1);
    }

    // Names of toolheads and tool changers are words, and these say nothing.
    std::set<std::string> wordsOf(const std::string& text)
    {
        static const std::set<std::string> common = { "step", "assembly", "toolhead", "guide", "mount", "base", "files", "file", "parts",
            "part", "carriage", "adapter", "backplate", "backplates", "stealthchanger", "extras", "full", "spacer", "hardware", "main", "voron" };
        std::set<std::string> words;
        std::string word;
        for (const char c : lowerCase(text) + " ")
        {
            if (std::isalnum(static_cast<unsigned char>(c))) { word += c; continue; }
            const bool hasLetter = std::any_of(word.begin(), word.end(), [](unsigned char d) { return std::isalpha(d) != 0; });
            if (word.size() >= 3 && hasLetter && !common.count(word) && !(word[0] == 'v' && std::isdigit(static_cast<unsigned char>(word[1]))))
                words.insert(word);
            word.clear();
        }
        return words;
    }

    bool isInFolderOf(const std::string& a, const std::string& b)
    {
        return b == a || b.rfind(a + "/", 0) == 0 || b.rfind(a + "\\", 0) == 0;
    }

    bool isSameWay(const Mate& a, const Mate& b)
    {
        // Two places of a cube of 100 mm around the origin of the added part.
        for (const glm::dvec3& corner : { glm::dvec3(0), glm::dvec3(100, 0, 0), glm::dvec3(0, 100, 0) })
            if (glm::length(glm::dvec3((a.placement - b.placement) * glm::dvec4(corner, 1.0))) > 1.0) return false;
        return true;
    }

}

std::vector<Mate> resolver::matesOnBlock(const Component& added, const Component& other, const RailBlock& block)
{
    std::vector<Mate> mates;
    const glm::dmat3 frame = frameAlong(-block.side.normal);      // for what lies against it
    const glm::dmat3 sameFrame = frameAlong(block.side.normal);   // for the same block
    const std::vector<int> all{ 0, 1, 2, 3 };
    const double depth = contactOf(other.file, block.side, all).distance;

    // A file that has the block in it says exactly where the rest goes.
    for (const RailBlock& own : added.connectors.blocks)
    {
        if (own.size != block.size) continue;
        const ComponentFile& a = added.file;
        const ComponentFile& b = other.file;
        Mate mate;
        mate.partOnAdded = own.part;
        mate.partOnOther = block.part;
        mate.connector = std::string(block.size->name) + " rail block, which is in both files";

        const auto confirm = [&](Mate& found)
            {
                for (const RailMount& mount : added.connectors.mounts)
                {
                    if (mount.size != block.size) continue;
                    const bool fits = std::all_of(mount.side.holes.begin(), mount.side.holes.end(), [&](const ScrewHole& hole)
                        {
                            return std::any_of(own.side.holes.begin(), own.side.holes.end(), [&](const ScrewHole& screw)
                                {
                                    const glm::dvec3 offset = hole.axisPoint - screw.axisPoint;
                                    return glm::length(offset - own.side.normal * glm::dot(offset, own.side.normal)) < k_holeTolerance;
                                });
                        });
                    if (!fits) continue;
                    found.reasons.push_back("the screw holes of " + nameOf(added, mount.side.part) + " line up with the block too");
                    return;
                }
            };
        if (isSameShape(a.shapes[a.parts[own.part].shape], b.shapes[b.parts[block.part].shape]))
        {
            mate.placement = b.parts[block.part].placement * glm::inverse(a.parts[own.part].placement);
            mate.reasons.push_back("it is exactly the same shape in both files");
            for (const Fit& fit : fitsOf(flatten(pointsOf(own.side), glm::transpose(glm::dmat3(mate.placement)) * sameFrame),
                flatten(pointsOf(block.side), sameFrame), 4)) mate.gap = std::max(mate.gap, std::min(fit.gap, k_holeTolerance));
            confirm(mate);
            return { mate };
        }
        for (const Fit& fit : fitsOf(flatten(pointsOf(own.side), frameAlong(own.side.normal)), flatten(pointsOf(block.side), sameFrame), 4))
        {
            Mate turnedMate = mate;
            turnedMate.placement = placementOf(fit, frameAlong(own.side.normal), sameFrame, contactOf(a, own.side, all).distance, depth);
            turnedMate.gap = fit.gap;
            turnedMate.reasons.push_back("both blocks are of the same size, with the same screw holes");
            confirm(turnedMate);
            mates.push_back(std::move(turnedMate));
        }
    }
    if (!mates.empty()) return mates;

    for (const RailMount& mount : added.connectors.mounts)
    {
        if (mount.size != block.size) continue;
        const Contact contact = contactOf(added.file, mount.side, all);
        for (const Fit& fit : fitsOf(flatten(pointsOf(mount.side), frameAlong(mount.side.normal)), flatten(pointsOf(block.side), frame), 4))
        {
            Mate mate;
            mate.partOnAdded = mount.side.part;
            mate.partOnOther = block.part;
            mate.connector = std::string("four screw holes of ") + distanceText(*block.size) + ", as on an " + block.size->name + " block";
            mate.placement = against(fit, mount.side, frame, contact.distance, depth);
            mate.gap = fit.gap;
            mate.score = 10;
            mate.reasons.push_back("the four screw holes have the distances of this block");
            if (std::all_of(mount.side.holes.begin(), mount.side.holes.end(), [](const ScrewHole& hole) { return hole.isHeadFar; }))
            {
                mate.reasons.push_back("there is room for the screw heads on the other side");
                mate.score += 2;
            }
            if (isInNames(added.file, mount.side.part, familyOf(*block.size)))
            {
                mate.reasons.push_back("its name has " + familyOf(*block.size) + " in it");
                mate.score += 2;
            }
            if (!contact.isFlatFace) mate.doubts.push_back("no flat face was found around the holes, so the depth is a guess");
            if (std::none_of(mates.begin(), mates.end(), [&](const Mate& known) { return isSameWay(known, mate) && known.score >= mate.score; }))
                mates.push_back(std::move(mate));
        }
    }
    std::stable_sort(mates.begin(), mates.end(), [](const Mate& a, const Mate& b) { return a.score > b.score; });
    return mates;
}

std::vector<Mate> resolver::matesByPins(const Component& added, const Component& other)
{
    std::vector<Mate> mates;
    const bool isSameProject = isInFolderOf(added.folder, other.folder) || isInFolderOf(other.folder, added.folder);

    const auto tryPegs = [&](const std::vector<Peg>& onAdded, const std::vector<Peg>& onOther)
        {
            std::vector<glm::dvec3> axes;
            for (const Peg& peg : onAdded)
                if (std::none_of(axes.begin(), axes.end(), [&](const glm::dvec3& axis) { return glm::length(axis - peg.axis) < 1e-3; }))
                    axes.push_back(peg.axis);

            for (const glm::dvec3& axis : axes)
            {
                std::vector<const Peg*> a, b;
                for (const Peg& peg : onAdded)
                    if (glm::length(peg.axis - axis) < 1e-3) a.push_back(&peg);
                for (const Peg& bushing : onOther)
                {
                    if (b.empty() || glm::length(bushing.axis - b[0]->axis) < 1e-3)
                        if (std::any_of(a.begin(), a.end(), [&](const Peg* peg) { return std::abs(peg->radius - bushing.radius) < 0.1; }))
                            b.push_back(&bushing);
                }
                if (a.size() < 3 || b.size() < 3 || a.size() > 30 || b.size() > 30) continue;

                const auto points = [](const std::vector<const Peg*>& pegs)
                    {
                        std::vector<glm::dvec3> result;
                        for (const Peg* peg : pegs) result.push_back(peg->middle);
                        return result;
                    };
                const auto describe = [&](const Fit& fit)
                    {
                        Mate mate;
                        mate.partOnAdded = a[fit.pairs[0].first]->part;
                        mate.partOnOther = b[fit.pairs[0].second]->part;
                        char text[64];
                        std::snprintf(text, sizeof(text), "%zu pins of %g mm in bushings", fit.pairs.size(), 2.0 * a[fit.pairs[0].first]->radius);
                        mate.connector = text;
                        mate.gap = fit.gap;
                        mate.score = static_cast<int>(fit.pairs.size());
                        mate.reasons.push_back("the pins and bushings have the same size and the same distances");
                        return mate;
                    };

                // Files of one project often keep the coordinates they had in the assembly.
                const glm::dmat3 frameA = frameAlong(axis);
                if (isSameProject && glm::length(axis - b[0]->axis) < 1e-3)
                {
                    const auto flatA = flatten(points(a), frameA), flatB = flatten(points(b), frameA);
                    auto pairs = pairsOf(flatA, flatB, 0.0, glm::dvec2(0.0));
                    if (pairs.size() >= 3 && !isOnOneLine(flatA, pairs, k_pinArea))
                    {
                        Mate mate = describe(refine(flatA, flatB, pairs));
                        mate.gap = 0.0;
                        for (const auto& [i, j] : pairs) mate.gap = std::max(mate.gap, glm::length(flatA[i] - flatB[j]));
                        mate.reasons.push_back("they are already in place, because both files have the same origin");
                        mates.push_back(std::move(mate));
                        continue;
                    }
                }
                for (const double sign : { 1.0, -1.0 })
                {
                    const glm::dmat3 frameB = frameAlong(b[0]->axis * sign);
                    for (const Fit& fit : fitsOf(flatten(points(a), frameA), flatten(points(b), frameB), 3, k_pinArea))
                    {
                        double depthA = 0.0, depthB = 0.0;
                        for (const auto& [i, j] : fit.pairs)
                        {
                            depthA += glm::dot(a[i]->middle, axis) / static_cast<double>(fit.pairs.size());
                            depthB += glm::dot(b[j]->middle, b[0]->axis * sign) / static_cast<double>(fit.pairs.size());
                        }
                        Mate mate = describe(fit);
                        mate.placement = placementOf(fit, frameA, frameB, depthA, depthB);
                        mate.doubts.push_back("how deep the pins go is a guess");
                        mates.push_back(std::move(mate));
                    }
                }
            }
        };
    tryPegs(added.connectors.pins, other.connectors.bushings);
    tryPegs(added.connectors.bushings, other.connectors.pins);

    int best = 0;
    for (const Mate& mate : mates) best = std::max(best, mate.score);
    mates.erase(std::remove_if(mates.begin(), mates.end(), [&](const Mate& mate) { return mate.score < best; }), mates.end());
    return mates;
}

std::vector<Mate> resolver::matesByScrews(const Component& toolhead, const Component& other)
{
    std::vector<Mate> mates;
    std::set<std::string> shared;
    const std::set<std::string> ours = wordsOf(toolhead.name);
    for (const std::string& word : wordsOf(other.name))
        if (ours.count(word)) shared.insert(word);

    for (const ScrewSide& b : other.connectors.sides)
    {
        const glm::dmat3 frameB = frameAlong(-b.normal);
        const auto pointsB = flatten(pointsOf(b), frameB);
        for (const ScrewSide& a : toolhead.connectors.sides)
        {
            for (const Fit& fit : fitsOf(flatten(pointsOf(a), frameAlong(a.normal)), pointsB, 3))
            {
                // A screw goes through one side and holds in the other one.
                int screws = 0;
                std::vector<int> holesA, holesB;
                for (const auto& [i, j] : fit.pairs)
                {
                    const ScrewHole& p = a.holes[i];
                    const ScrewHole& q = b.holes[j];
                    holesA.push_back(i);
                    holesB.push_back(j);
                    if (p.isM2 != q.isM2) continue;
                    const bool pHolds = (p.isInsert || p.isThread) && q.isClearance && !q.isInsert && !q.isHeadNear;
                    const bool qHolds = (q.isInsert || q.isThread) && p.isClearance && !p.isInsert && !p.isHeadNear;
                    if (pHolds || qHolds) ++screws;
                }
                // With fewer, these are two parts with the same holes, back to front.
                if (screws < 2 || screws * 2 < static_cast<int>(fit.pairs.size())) continue;

                const Contact contactA = contactOf(toolhead.file, a, holesA);
                const Contact contactB = contactOf(other.file, b, holesB);
                Mate mate;
                mate.partOnAdded = a.part;
                mate.partOnOther = b.part;
                mate.connector = std::to_string(fit.pairs.size()) + " screw holes in the same pattern";
                mate.placement = against(fit, a, frameB, contactA.distance, contactB.distance);
                mate.gap = fit.gap;
                mate.score = static_cast<int>(fit.pairs.size()) + screws;
                mate.reasons.push_back(std::to_string(screws) + " screws go through one side and hold in the other");
                if (fit.pairs.size() >= 4) mate.reasons.push_back("four or more holes line up");
                if (!shared.empty()) mate.reasons.push_back("both files are named after \"" + *shared.begin() + "\"");
                if (!contactA.isFlatFace || !contactB.isFlatFace)
                {
                    mate.doubts.push_back("no flat face was found around the holes, so the depth is a guess");
                    --mate.score;
                }
                mates.push_back(std::move(mate));
            }

            // The same holes that look the same way: b is there in place of a.
            const glm::dmat3 sameFrame = frameAlong(b.normal);
            for (const Fit& fit : fitsOf(flatten(pointsOf(a), frameAlong(a.normal)), flatten(pointsOf(b), sameFrame), k_leastCopied))
            {
                std::vector<int> holesA, holesB;
                for (const auto& [i, j] : fit.pairs)
                {
                    const ScrewHole& p = a.holes[i];
                    const ScrewHole& q = b.holes[j];
                    if (p.isM2 != q.isM2 || (p.isInsert || p.isThread) != (q.isInsert || q.isThread)) continue;
                    holesA.push_back(i);
                    holesB.push_back(j);
                }
                if (holesA.size() < k_leastCopied) continue;

                const Contact contactA = contactOf(toolhead.file, a, holesA);
                const Contact contactB = contactOf(other.file, b, holesB);
                Mate mate;
                mate.partOnAdded = mate.replacedPart = a.part;
                mate.partOnOther = b.part;
                mate.connector = std::to_string(holesA.size()) + " screw holes in the same places, so it takes the place of this part";
                mate.placement = placementOf(fit, frameAlong(a.normal), sameFrame, contactA.distance, contactB.distance);
                mate.gap = fit.gap;
                mate.score = static_cast<int>(fit.pairs.size() + holesA.size());
                mate.reasons.push_back("the holes are of the same kind and have the same distances");
                if (holesA.size() >= 6) mate.reasons.push_back("six or more holes line up");
                if (!shared.empty()) mate.reasons.push_back("both files are named after \"" + *shared.begin() + "\"");
                if (!contactA.isFlatFace || !contactB.isFlatFace)
                {
                    mate.doubts.push_back("no flat face was found around the holes, so the depth is a guess");
                    --mate.score;
                }
                mates.push_back(std::move(mate));
            }
        }
    }

    // The same way is found by every variant of a part, such as a mount for each hot end.
    std::stable_sort(mates.begin(), mates.end(), [](const Mate& a, const Mate& b) { return a.score > b.score; });
    std::vector<Mate> ways;
    std::vector<std::set<std::string>> parts;
    for (Mate& mate : mates)
    {
        const auto known = std::find_if(ways.begin(), ways.end(), [&](const Mate& way) { return isSameWay(way, mate); });
        if (known != ways.end()) parts[known - ways.begin()].insert(nameOf(toolhead, mate.partOnAdded));
        else
        {
            parts.push_back({ nameOf(toolhead, mate.partOnAdded) });
            ways.push_back(std::move(mate));
        }
    }
    for (size_t i = 0; i < ways.size(); ++i)
        if (parts[i].size() > 1)
        {
            ways[i].reasons.push_back(std::to_string(parts[i].size()) + " parts of the toolhead fit in the same place");
            ways[i].score += 1;
        }
    std::stable_sort(ways.begin(), ways.end(), [](const Mate& a, const Mate& b) { return a.score > b.score; });
    if (ways.size() > k_mostWays) ways.resize(k_mostWays);
    return ways;
}
