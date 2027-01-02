#include "adapters/plugins/ComponentResolverPlugin/FrameMount.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <map>

using domain::v1::ComponentFile;
using domain::v1::ComponentPart;
using domain::v1::FlatFace;
using domain::v1::PartShape;

namespace {

    using namespace resolver;

    constexpr double k_level = 0.5;          // mm, between beams of the same height
    constexpr double k_sameLength = 1.0;     // mm, between the side and the frame
    constexpr double k_overBeam = 1.0;       // mm, between the screws and the middle of the beam
    constexpr int k_leastScrews = 3;
    constexpr double k_mostOfRing = 0.5;     // of its box, or else it is a plate
    constexpr double k_leastHeight = 20.0;   // mm, less is a strip and no side of a top hat

    bool isHorizontalBeam(const PartShape& shape, const Box& box)
    {
        const glm::dvec3 size = box.size();
        const double length = std::max(size.x, size.y), width = std::min(size.x, size.y);
        return length > 150.0 && width > 10.0 && width < 45.0 && std::abs(size.z - width) < k_level
            && shape.volume > 0.25 * size.x * size.y * size.z;
    }

    // Some parts of a file that make one side: along x, with its seat at the bottom.
    struct Side
    {
        std::vector<int> parts;
        double outer = 0.0;    // y of the outer face
        double inward = 1.0;   // along y
        double seat = 0.0;     // z
        double middle = 0.0;   // x
        double length = 0.0;   // at the outer face
        double top = 0.0;      // z
        int screws = 0;
    };

    struct Ends
    {
        bool isFound = false;
        double a = 0.0, b = 0.0;   // for both ends, where x = a + b * y
    };

    std::optional<Side> sideOf(const ComponentFile& file, const std::vector<int>& parts, double beam)
    {
        Box box;
        Ends left, right;
        std::map<long long, double> seats;   // the area at each height, in steps of 0.01 mm
        for (const int i : parts)
        {
            const ComponentPart& part = file.parts[i];
            box.add(boxOf(file, part));
            const glm::dmat3 turn(part.placement);
            for (const FlatFace& face : file.shapes[part.shape].flats)
            {
                const glm::dvec3 normal = turn * face.normal;
                const glm::dvec3 center(part.placement * glm::dvec4(face.center, 1.0));
                if (normal.z < -0.999) seats[std::llround(center.z * 100.0)] += face.area;
                if (std::abs(normal.z) > 0.01 || std::abs(std::abs(normal.x) - std::abs(normal.y)) > 0.01 || face.area < 200.0) continue;
                // Of several such faces, the outermost one.
                const double b = -normal.y / normal.x, a = center.x - b * center.y;
                Ends& end = normal.x < 0.0 ? left : right;
                if (end.isFound && (normal.x < 0.0 ? a >= end.a : a <= end.a)) continue;
                end = { true, a, b };
            }
        }
        if (!left.isFound || !right.isFound || left.b * right.b > 0.0 || seats.empty()) return std::nullopt;

        Side side;
        side.parts = parts;
        side.seat = std::max_element(seats.begin(), seats.end(), [](const auto& a, const auto& b) { return a.second < b.second; })->first / 100.0;
        side.top = box.max.z;
        if (side.top - side.seat < k_leastHeight) return std::nullopt;
        // It gets longer to the outside.
        const bool isOuterAtMax = right.b > left.b;
        side.outer = isOuterAtMax ? box.max.y : box.min.y;
        side.inward = isOuterAtMax ? -1.0 : 1.0;
        const double from = left.a + left.b * side.outer, to = right.a + right.b * side.outer;
        side.middle = (from + to) * 0.5;
        side.length = to - from;

        for (const int i : parts)
        {
            const ComponentPart& part = file.parts[i];
            for (const auto& round : file.shapes[part.shape].rounds)
            {
                if (!round.isHole || round.radius < 1.45 || round.radius > 2.0) continue;
                const glm::dvec3 p(part.placement * glm::dvec4(round.from, 1.0)), q(part.placement * glm::dvec4(round.to, 1.0));
                if (std::hypot(p.x - q.x, p.y - q.y) > 0.01 || std::abs(std::min(p.z, q.z) - side.seat) > 5.0) continue;
                if (std::abs((p.y - side.outer) * side.inward - beam * 0.5) < k_overBeam) ++side.screws;
            }
        }
        return side;
    }

    // With the outer face of the side flush with the frame, turned to one of its sides.
    glm::dmat4 placementOn(const Box& top, const Side& side, int turn)
    {
        static const std::array<glm::dvec3, 4> k_outward{ { { 0, -1, 0 }, { 1, 0, 0 }, { 0, 1, 0 }, { -1, 0, 0 } } };
        const glm::dvec3 outward = k_outward[turn];
        const glm::dvec3 middle((top.min.x + top.max.x) * 0.5, (top.min.y + top.max.y) * 0.5, top.max.z);
        const glm::dvec3 half = (top.max - top.min) * 0.5;
        const glm::dvec3 edge = middle + outward * std::abs(glm::dot(outward, half));

        glm::dmat3 axes(1.0);
        axes[1] = outward * -side.inward;
        axes[2] = glm::dvec3(0, 0, 1);
        axes[0] = glm::cross(axes[1], axes[2]);
        glm::dmat4 placement(axes);
        placement[3] = glm::dvec4(edge - axes * glm::dvec3(side.middle, side.outer, side.seat), 1.0);
        return placement;
    }

    // The parts that lie on a side of the frame, and the screws that hold them. Both
    // functions say how far a box starts and ends in front of that side.
    template <typename Start, typename End>
    void addMoved(ports::ComponentMod& mod, const ComponentFile& printer, const Start& start, const End& end)
    {
        for (int i = 0; i < static_cast<int>(printer.parts.size()); ++i)
        {
            const ComponentPart& part = printer.parts[i];
            if (part.shape < 0) continue;
            const Box box = boxOf(printer, part);
            const bool isScrew = isFastener(part.name) && end(box) > 1.0 && start(box) > -15.0;
            if (start(box) > -k_level || isScrew) mod.moved.push_back(inFile(printer, i));
        }
    }

    std::string millimeters(double length)
    {
        return std::to_string(std::lround(length)) + " mm";
    }

}

std::optional<Frame> resolver::findFrame(const ComponentFile& printer)
{
    std::vector<Box> beams;
    for (const ComponentPart& part : printer.parts)
    {
        if (part.shape < 0) continue;
        const Box box = boxOf(printer, part);
        if (isHorizontalBeam(printer.shapes[part.shape], box)) beams.push_back(box);
    }
    if (beams.empty()) return std::nullopt;

    double level = std::numeric_limits<double>::lowest();
    for (const Box& beam : beams) level = std::max(level, beam.max.z);
    Frame frame;
    frame.bottom = level;
    int alongX = 0, alongY = 0;
    for (const Box& beam : beams)
    {
        if (beam.max.z < level - k_level) continue;
        frame.top.add(beam);
        frame.beam = beam.size().z;
        ++(beam.size().x > beam.size().y ? alongX : alongY);
    }
    if (alongX < 2 || alongY < 2) return std::nullopt;

    // The upright beams can be at the corners, past the ends of the others.
    for (const ComponentPart& part : printer.parts)
    {
        if (part.shape < 0) continue;
        const Box box = boxOf(printer, part);
        const glm::dvec3 size = box.size();
        if (size.z > 150.0 && std::abs(size.x - frame.beam) < k_level && std::abs(size.y - frame.beam) < k_level
            && box.max.z > level - 2.0 * frame.beam && box.max.z < level + k_level
            && box.min.x > frame.top.min.x - 2.0 * frame.beam && box.max.x < frame.top.max.x + 2.0 * frame.beam
            && box.min.y > frame.top.min.y - 2.0 * frame.beam && box.max.y < frame.top.max.y + 2.0 * frame.beam)
        {
            frame.top.add(box);
            frame.bottom = std::min(frame.bottom, box.min.z);
        }
    }
    return frame;
}

std::optional<ports::ComponentMod> resolver::mountOnTop(const Component& added, const Component& printer, const Frame& frame)
{
    const ComponentFile& file = added.file;
    // The parts that are in the same assembly make one side. A file can have one for
    // each size of printer.
    std::map<int, std::vector<int>> groups;
    for (int i = 0; i < static_cast<int>(file.parts.size()); ++i)
        if (file.parts[i].shape >= 0 && !isFastener(file.parts[i].name)) groups[file.parts[i].parent].push_back(i);

    const glm::dvec3 size = frame.top.size();
    std::vector<Side> sides;
    for (const auto& [parent, parts] : groups)
        if (const auto side = sideOf(file, parts, frame.beam); side && side->screws >= k_leastScrews) sides.push_back(*side);

    // The same one for every side of the frame, so only for a square one.
    for (const Side& side : sides)
    {
        if (std::abs(side.length - size.x) > k_sameLength || std::abs(side.length - size.y) > k_sameLength) continue;
        ports::ComponentMod mod;
        mod.file = file.path;
        // What the sides of a size are in, which is often called after it.
        const int group = file.parts[side.parts.front()].parent;
        mod.part = file.parts[group >= 0 ? group : side.parts.front()].name;
        mod.partBefore = "the top of the frame";
        mod.place = "top";
        for (int turn = 0; turn < 4; ++turn) mod.placements.push_back(placementOn(frame.top, side, turn));
        mod.confidence = ports::MateConfidence::Certain;
        mod.reasons = { "its ends are " + millimeters(side.length) + " apart, just as long as the frame",
            std::to_string(side.screws) + " screw holes are over the middle of the beams" };

        for (int i = 0; i < static_cast<int>(file.parts.size()); ++i)
            if (file.parts[i].shape >= 0 && std::find(side.parts.begin(), side.parts.end(), i) == side.parts.end()) mod.leftOut.push_back(inFile(file, i));
        // What lies on the frame goes on top, with its screws.
        const double level = frame.top.max.z;
        mod.movedBy = { 0.0, 0.0, side.top - side.seat };
        addMoved(mod, printer.file, [&](const Box& box) { return box.min.z - level; }, [&](const Box& box) { return box.max.z - level; });
        return mod;
    }
    return std::nullopt;
}

std::vector<ports::ComponentMod> resolver::mountsOnFront(const Component& added, const Component& printer, const Frame& frame)
{
    const ComponentFile& file = added.file;
    std::vector<ports::ComponentMod> mods;
    const double width = frame.top.size().x, height = frame.top.max.z - frame.bottom;
    std::vector<std::pair<Box, double>> known;   // the side that is outward, of the rings so far
    for (int ring = 0; ring < static_cast<int>(file.parts.size()); ++ring)
    {
        const ComponentPart& part = file.parts[ring];
        if (part.shape < 0) continue;
        const Box box = boxOf(file, part);
        const glm::dvec3 size = box.size();
        if (file.shapes[part.shape].volume > k_mostOfRing * box.volume()) continue;
        int thin = 0;
        for (int axis = 1; axis < 3; ++axis)
            if (size[axis] < size[thin]) thin = axis;
        if (size[thin] < 3.0 || size[thin] > 60.0) continue;
        int up = (thin + 1) % 3, across = (thin + 2) % 3;
        if (std::abs(size[up] - height) > k_sameLength) std::swap(up, across);
        if (std::abs(size[up] - height) > k_sameLength || std::abs(size[across] - width) > k_sameLength) continue;

        // Its screws stick out of the side that goes on the frame.
        std::vector<bool> isShown(file.parts.size(), false);
        isShown[ring] = true;
        int below = 0, above = 0;
        for (int i = 0; i < static_cast<int>(file.parts.size()); ++i)
        {
            const ComponentPart& other = file.parts[i];
            if (other.shape < 0 || !isFastener(other.name) || (part.parent >= 0 && !isIn(file, i, part.parent))) continue;
            const Box screw = boxOf(file, other);
            if (commonVolume({ box.min - 12.0, box.max + 12.0 }, screw) < 0.9 * screw.volume()) continue;
            isShown[i] = true;
            if (screw.min[thin] < box.min[thin] - 1.0) ++below;
            if (screw.max[thin] > box.max[thin] + 1.0) ++above;
        }
        double outward = above > below ? -1.0 : 1.0;
        bool isOutwardKnown = above != below;
        // For another kind of door, in the same place in the file.
        for (const auto& [other, side] : known)
        {
            if (isOutwardKnown || glm::length(other.min - box.min) > k_sameLength || glm::length(other.max - box.max) > k_sameLength) continue;
            outward = side;
            isOutwardKnown = true;
        }
        if (isOutwardKnown) known.push_back({ box, outward });

        glm::dmat3 axes(0.0);   // from the file to the printer
        axes[thin] = { 0.0, -outward, 0.0 };
        axes[up] = { 0.0, 0.0, 1.0 };
        axes[across] = { 1.0, 0.0, 0.0 };
        if (glm::determinant(axes) < 0.0) axes[across] = -axes[across];
        glm::dvec3 seat = (box.min + box.max) * 0.5;
        seat[thin] = outward > 0.0 ? box.min[thin] : box.max[thin];

        ports::ComponentMod mod;
        mod.file = file.path;
        mod.part = part.name;
        mod.partBefore = "the front of the frame";
        mod.place = "front";
        glm::dmat4 placement(axes);
        placement[3] = glm::dvec4(glm::dvec3((frame.top.min.x + frame.top.max.x) * 0.5, frame.top.min.y, (frame.top.max.z + frame.bottom) * 0.5)
            - axes * seat, 1.0);
        mod.placements = { placement };
        mod.confidence = ports::MateConfidence::Certain;
        mod.reasons = { "it is " + millimeters(size[across]) + " wide and " + millimeters(size[up]) + " high, just like the front of the frame" };
        if (!isOutwardKnown)
        {
            mod.confidence = ports::MateConfidence::Likely;
            mod.doubts.push_back("it can be the other way around");
        }
        for (int i = 0; i < static_cast<int>(file.parts.size()); ++i)
            if (file.parts[i].shape >= 0 && !isShown[i]) mod.leftOut.push_back(inFile(file, i));
        mod.movedBy = { 0.0, -size[thin], 0.0 };
        // Below the frame is the skirt, which stays.
        const auto isHere = [&](const Box& b) { return b.max.z > frame.bottom + 1.0 && b.min.z < frame.top.max.z + k_level; };
        addMoved(mod, printer.file, [&](const Box& b) { return isHere(b) ? frame.top.min.y - b.max.y : -1e9; },
            [&](const Box& b) { return isHere(b) ? frame.top.min.y - b.min.y : -1e9; });
        mods.push_back(std::move(mod));
    }
    return mods;
}
