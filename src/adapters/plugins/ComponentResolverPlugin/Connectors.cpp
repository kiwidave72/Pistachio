#include "adapters/plugins/ComponentResolverPlugin/Connectors.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <regex>

using domain::v1::ComponentFile;
using domain::v1::PartShape;
using domain::v1::RoundFeature;

namespace {

    using namespace resolver;

    constexpr RailSize k_rails[] = {
        { "MGN7C", 17, 12, 8, true }, { "MGN7H", 17, 12, 13, true },
        { "MGN9C", 20, 15, 10, false }, { "MGN9H", 20, 15, 16, false },
        { "MGN12C", 27, 20, 15, false }, { "MGN12H", 27, 20, 20, false },
        { "MGN15C", 32, 25, 20, false }, { "MGN15H", 32, 25, 25, false },
    };

    constexpr double k_sameHole = 0.1;       // mm, between two holes on one line
    constexpr double k_sameDistance = 0.2;   // mm, for the screws of a rail block
    constexpr size_t k_mostHoles = 60;       // a part with more on one side is a grid or a circuit board

    struct Round
    {
        double radius;
        bool isHole;
        glm::dvec3 from, to;
    };

    std::vector<Round> roundsOf(const ComponentFile& file, const domain::v1::ComponentPart& part)
    {
        std::vector<Round> rounds;
        for (const RoundFeature& round : file.shapes[part.shape].rounds)
            rounds.push_back({ round.radius, round.isHole, glm::dvec3(part.placement * glm::dvec4(round.from, 1.0)),
                glm::dvec3(part.placement * glm::dvec4(round.to, 1.0)) });
        return rounds;
    }

    glm::dvec3 directionOf(const Round& round)
    {
        glm::dvec3 direction = glm::normalize(round.to - round.from);
        for (int i = 0; i < 3; ++i)
        {
            if (std::abs(direction[i]) < 1e-6) continue;
            return direction[i] < 0.0 ? -direction : direction;
        }
        return direction;
    }

    double distanceToAxis(const glm::dvec3& point, const glm::dvec3& axisPoint, const glm::dvec3& axis)
    {
        const glm::dvec3 offset = point - axisPoint;
        return glm::length(offset - axis * glm::dot(offset, axis));
    }

    bool isScrewSize(double radius) { return radius > 0.75 && radius < 2.6; }
    bool isHeadSize(double radius) { return radius >= 2.6 && radius < 4.0; }

    ScrewSide sideOf(int part, const glm::dvec3& normal, const std::vector<Round>& rounds)
    {
        ScrewSide side{ part, normal, {} };
        for (const Round& round : rounds)
        {
            if (!round.isHole || !isScrewSize(round.radius)) continue;
            const auto known = std::find_if(side.holes.begin(), side.holes.end(), [&](const ScrewHole& hole)
                { return distanceToAxis(round.from, hole.axisPoint, normal) < k_sameHole; });
            const bool isNew = known == side.holes.end();
            ScrewHole& hole = isNew ? side.holes.emplace_back() : *known;
            const double end = std::max(glm::dot(round.from, normal), glm::dot(round.to, normal));
            hole.end = isNew ? end : std::max(hole.end, end);
            hole.axisPoint = round.from;
            if (round.radius < 1.1) hole.isM2 = true;
            else if (round.radius < 1.48) hole.isThread = true;
            else if (round.radius < 1.95) hole.isClearance = true;
            else hole.isInsert = true;
        }
        for (const Round& round : rounds)
        {
            if (!round.isHole || !isHeadSize(round.radius)) continue;
            const double middle = glm::dot(round.from + round.to, normal) * 0.5;
            for (ScrewHole& hole : side.holes)
            {
                if (distanceToAxis(round.from, hole.axisPoint, normal) >= k_sameHole) continue;
                (middle < hole.end ? hole.isHeadFar : hole.isHeadNear) = true;
            }
        }
        return side;
    }

    // Groups of four holes at the corners of this rectangle.
    std::vector<std::vector<int>> rectangles(const ScrewSide& side, const RailSize& size)
    {
        const glm::dmat3 frame = frameAlong(side.normal);
        std::vector<glm::dvec2> points;
        for (const ScrewHole& hole : side.holes) points.push_back(glm::dvec2(glm::transpose(frame) * hole.axisPoint));
        const auto at = [&](const glm::dvec2& point)
            {
                for (size_t i = 0; i < points.size(); ++i)
                    if (glm::length(points[i] - point) < k_sameDistance && side.holes[i].isM2 == size.isM2) return static_cast<int>(i);
                return -1;
            };

        std::vector<std::vector<int>> found;
        for (size_t i = 0; i < points.size(); ++i)
        {
            for (size_t j = 0; j < points.size(); ++j)
            {
                const glm::dvec2 edge = points[j] - points[i];
                if (i == j || side.holes[i].isM2 != size.isM2 || std::abs(glm::length(edge) - size.across) > k_sameDistance) continue;
                const glm::dvec2 up = glm::normalize(glm::dvec2(-edge.y, edge.x)) * size.along;
                std::vector<int> corners{ static_cast<int>(i), static_cast<int>(j), at(points[j] + up), at(points[i] + up) };
                if (corners[2] < 0 || corners[3] < 0) continue;
                std::vector<int> sorted = corners;
                std::sort(sorted.begin(), sorted.end());
                if (std::find(found.begin(), found.end(), sorted) == found.end()) found.push_back(sorted);
            }
        }
        return found;
    }

    ScrewSide only(const ScrewSide& side, const std::vector<int>& holes)
    {
        ScrewSide result{ side.part, side.normal, {} };
        for (int hole : holes) result.holes.push_back(side.holes[hole]);
        return result;
    }

    // A block is as wide as its rail size says, flat, longer than its screws are
    // apart, and its screw holes open on the big flat side.
    bool isBlock(const ComponentFile& file, const ScrewSide& screws, const RailSize& size)
    {
        const auto& part = file.parts[screws.part];
        const PartShape& shape = file.shapes[part.shape];
        const glm::dmat3 turn(part.placement);
        double thickness = 0.0, top = -1e300;
        std::vector<double> others;
        for (int axis = 0; axis < 3; ++axis)
        {
            if (std::abs(glm::dot(turn[axis], screws.normal)) > 0.999) thickness = shape.size()[axis];
            else others.push_back(shape.size()[axis]);
        }
        if (others.size() != 2 || thickness < 5.0 || thickness > 16.0) return false;
        const bool isWide = (std::abs(others[0] - size.width) < 1.0 && others[1] > size.along + 5.0 && others[1] < size.along + 30.0)
            || (std::abs(others[1] - size.width) < 1.0 && others[0] > size.along + 5.0 && others[0] < size.along + 30.0);
        if (!isWide) return false;

        for (int corner = 0; corner < 8; ++corner)
        {
            const glm::dvec4 point(corner & 1 ? shape.max.x : shape.min.x, corner & 2 ? shape.max.y : shape.min.y,
                corner & 4 ? shape.max.z : shape.min.z, 1.0);
            top = std::max(top, glm::dot(glm::dvec3(part.placement * point), screws.normal));
        }
        return std::all_of(screws.holes.begin(), screws.holes.end(), [&](const ScrewHole& hole)
            { return !hole.isClearance && !hole.isInsert && top - hole.end < 1.5; });
    }

    void addPegs(const ComponentFile& file, int index, const std::vector<Round>& rounds, Connectors& connectors)
    {
        const PartShape& shape = file.shapes[file.parts[index].shape];
        if (shape.faces > 12 || rounds.empty() || rounds.size() > 3) return;
        const Round* hole = nullptr;
        const Round* pin = nullptr;
        for (const Round& round : rounds)
        {
            if (round.radius < 1.4 || round.radius > 6.0 || glm::length(round.to - round.from) < round.radius) continue;
            (round.isHole ? hole : pin) = &round;
        }
        if (!hole && !pin) return;
        // With a hole through it, it is a bushing, and its outside is pressed into something.
        const Round& round = hole ? *hole : *pin;
        if (!hole && glm::length(round.to - round.from) < 2.5 * round.radius) return;
        (hole ? connectors.bushings : connectors.pins).push_back(
            { index, round.radius, directionOf(round), (round.from + round.to) * 0.5 });
    }

}

std::string resolver::lowerCase(std::string text)
{
    for (char& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return text;
}

bool resolver::isFastener(const std::string& name)
{
    static const std::regex words(
        "\\bm\\d+(\\.\\d+)?\\s*x|[bsf]hcs|\\bsts\\b|insert|\\bheat-?set|magnet|screw|washer|\\bshim|\\bnuts?\\b|t-nut|bolt\\b|standoff|ptfe|pfte",
        std::regex::icase);
    return std::regex_search(name, words);
}

bool resolver::isBoughtPart(const std::string& name)
{
    static const std::regex words(
        "\\b(axial|blower|\\d{4})[ _-]*(axial|blower)?[ _-]*fan\\b|heat[ _-]?sink|nema|stepper|\\bmotor\\b|\\bpcb\\b|\\bled\\b|hot[ _-]?end(?![a-z]*[ _-]*mount)",
        std::regex::icase);
    return std::regex_search(name, words);
}

glm::dmat3 resolver::frameAlong(const glm::dvec3& normal)
{
    const glm::dvec3 other = std::abs(normal.z) < 0.9 ? glm::dvec3(0, 0, 1) : glm::dvec3(1, 0, 0);
    const glm::dvec3 x = glm::normalize(glm::cross(other, normal));
    return glm::dmat3(x, glm::cross(normal, x), normal);
}

resolver::Connectors resolver::findConnectors(const ComponentFile& file)
{
    Connectors connectors;
    for (int index = 0; index < static_cast<int>(file.parts.size()); ++index)
    {
        const auto& part = file.parts[index];
        if (part.shape < 0 || isFastener(part.name)) continue;
        const std::vector<Round> rounds = roundsOf(file, part);
        addPegs(file, index, rounds, connectors);

        std::vector<glm::dvec3> directions;
        for (const Round& round : rounds)
        {
            if (!round.isHole || !isScrewSize(round.radius)) continue;
            const glm::dvec3 direction = directionOf(round);
            if (std::none_of(directions.begin(), directions.end(), [&](const glm::dvec3& d) { return glm::length(d - direction) < 1e-3; }))
                directions.push_back(direction);
        }
        const size_t sidesBefore = connectors.sides.size();
        bool hasBlock = false;
        for (const glm::dvec3& direction : directions)
        {
            for (const double sign : { 1.0, -1.0 })
            {
                std::vector<Round> parallel;
                for (const Round& round : rounds)
                    if (glm::length(directionOf(round) - direction) < 1e-3) parallel.push_back(round);
                ScrewSide side = sideOf(index, direction * sign, parallel);
                if (side.holes.size() < 3 || side.holes.size() > k_mostHoles) continue;

                bool isRailBlock = false;
                for (const RailSize& size : k_rails)
                {
                    for (const auto& corners : rectangles(side, size))
                    {
                        ScrewSide screws = only(side, corners);
                        if (isBlock(file, screws, size))
                        {
                            connectors.blocks.push_back({ index, &size, std::move(screws) });
                            isRailBlock = true;
                        }
                        // The heads have to be on the other side. In metal there are
                        // threads and no clearance, so that is no mount.
                        else if (std::all_of(screws.holes.begin(), screws.holes.end(),
                            [](const ScrewHole& hole) { return (hole.isClearance || hole.isM2) && !hole.isHeadNear; }))
                            connectors.mounts.push_back({ &size, std::move(screws) });
                    }
                }
                hasBlock = hasBlock || isRailBlock;
                if (!isBoughtPart(part.name)) connectors.sides.push_back(std::move(side));
            }
        }
        if (hasBlock) connectors.sides.resize(sidesBefore);   // matesOnBlock is for these
    }
    return connectors;
}

resolver::Contact resolver::contactOf(const ComponentFile& file, const ScrewSide& side, const std::vector<int>& holes)
{
    double end = -1e300;
    for (int hole : holes) end = std::max(end, side.holes[hole].end);

    // Printed holes often stop a little before the face, for a chamfer or a layer
    // that is drilled out.
    const auto& part = file.parts[side.part];
    const glm::dmat3 turn(part.placement);
    std::vector<std::pair<double, double>> faces;   // distance, area
    for (const auto& flat : file.shapes[part.shape].flats)
    {
        if (glm::dot(turn * flat.normal, side.normal) < 0.9999) continue;
        const double distance = glm::dot(glm::dvec3(part.placement * glm::dvec4(flat.center, 1.0)), side.normal);
        if (distance < end - 0.05 || distance > end + 0.7) continue;
        const auto same = std::find_if(faces.begin(), faces.end(), [&](const auto& face) { return std::abs(face.first - distance) < 0.01; });
        if (same != faces.end()) same->second += flat.area;
        else faces.push_back({ distance, flat.area });
    }
    if (faces.empty()) return { end, false };
    // The outermost one touches, unless it is only a small rim.
    const double largest = std::max_element(faces.begin(), faces.end(), [](const auto& a, const auto& b) { return a.second < b.second; })->second;
    double outermost = -1e300;
    for (const auto& [distance, area] : faces)
        if (area > 0.2 * largest) outermost = std::max(outermost, distance);
    return { outermost, true };
}
