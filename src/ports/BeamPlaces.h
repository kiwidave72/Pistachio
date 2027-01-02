#pragma once

// -----------------------------------------------------------------------
// BeamPlaces.h
//
// Where a part goes that is screwed into the slot of a beam, such as a tool
// dock. The slot has no fixed places, so the user chooses the beam, the side
// of it, how many and where along it. See docs/Pistachio-Mating.md.
// -----------------------------------------------------------------------

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace ports {

    // A straight beam of the frame of a printer, along x, y or z of its file.
    struct FrameBeam
    {
        std::string name;    // such as "Top front", in words for the user
        int axis = 0;        // that it is along
        glm::dvec3 min{ 0.0 };
        glm::dvec3 max{ 0.0 };

        double length() const { return max[axis] - min[axis]; }
    };

    // The side of a part that goes on a beam, in the coordinates of its file. Both
    // directions are along axes of the file.
    struct BeamSeat
    {
        glm::dvec3 point{ 0.0 };    // on the seat, between two of the screws
        glm::dvec3 normal{ 0.0 };   // out of the part, into the beam
        glm::dvec3 along{ 0.0 };    // the line that the screws are on
        int screws = 0;
    };

    // How far parts reach along the beam, from BeamSeat::point.
    struct BeamReach
    {
        double from = 0.0;
        double to = 0.0;

        double width() const { return to - from; }
    };

    struct BeamPlacing
    {
        static constexpr int k_sides = 4;

        int beam = 0;            // in ComponentResolveResult::beams
        int side = 0;            // sideName() tells which one
        bool isTurned = false;   // half a turn, with the same side on the beam
        int count = 1;
        double shift = 0.0;      // mm, of all of them along the beam
    };

    // Out of the beam.
    inline glm::dvec3 sideNormal(const FrameBeam& beam, int side)
    {
        glm::dvec3 normal(0.0);
        normal[(beam.axis + 1 + side / 2) % 3] = side % 2 == 0 ? -1.0 : 1.0;
        return normal;
    }

    // With z up and the front of the printer at the lowest y.
    inline const char* sideName(const FrameBeam& beam, int side)
    {
        const glm::dvec3 normal = sideNormal(beam, side);
        if (normal.x != 0.0) return normal.x < 0.0 ? "Left" : "Right";
        if (normal.y != 0.0) return normal.y < 0.0 ? "Front" : "Back";
        return normal.z < 0.0 ? "Underneath" : "On top";
    }

    // That fit next to each other. At least one, which can be longer than the beam.
    inline int mostOnBeam(const FrameBeam& beam, const BeamReach& reach)
    {
        return std::max(1, static_cast<int>(std::floor((beam.length() + 1e-6) / std::max(reach.width(), 1.0))));
    }

    // How far they can be moved to both sides without passing the ends or the
    // place of the next one.
    inline double mostShift(const FrameBeam& beam, const BeamReach& reach, int count)
    {
        return std::max(0.0, (beam.length() / count - reach.width()) * 0.5);
    }

    // Of one of them, from the coordinates of the file to those of the printer's file.
    // They are spread evenly.
    inline glm::dmat4 placeOnBeam(const FrameBeam& beam, const BeamSeat& seat, const BeamReach& reach, const BeamPlacing& placing, int index)
    {
        const glm::dvec3 normal = sideNormal(beam, placing.side);
        glm::dvec3 along(0.0);
        along[beam.axis] = placing.isTurned ? -1.0 : 1.0;
        const glm::dmat3 from(seat.along, seat.normal, glm::cross(seat.along, seat.normal));
        const glm::dmat3 to(along, -normal, glm::cross(along, -normal));
        const glm::dmat3 turn = to * glm::transpose(from);

        const double limit = mostShift(beam, reach, placing.count);
        const double at = beam.length() * ((index + 0.5) / placing.count - 0.5) + std::clamp(placing.shift, -limit, limit);
        glm::dvec3 target = (beam.min + beam.max) * 0.5;
        target += normal * (std::abs(glm::dot(normal, beam.max - beam.min)) * 0.5);
        target[beam.axis] += at;
        const glm::dvec3 middle = seat.point + seat.along * ((reach.from + reach.to) * 0.5);
        glm::dmat4 placement(turn);
        placement[3] = glm::dvec4(target - turn * middle, 1.0);
        return placement;
    }

    // The same on another beam: what points up, and into the printer, still does.
    inline BeamPlacing moveToBeam(const std::vector<FrameBeam>& beams, const BeamPlacing& now, int beam)
    {
        glm::dvec3 min = beams.front().min, max = beams.front().max;
        for (const FrameBeam& other : beams)
        {
            min = glm::min(min, other.min);
            max = glm::max(max, other.max);
        }
        const auto directionsOf = [&](const BeamPlacing& placing)
            {
                const FrameBeam& on = beams[placing.beam];
                const glm::dvec3 normal = sideNormal(on, placing.side);
                glm::dvec3 along(0.0);
                along[on.axis] = placing.isTurned ? -1.0 : 1.0;
                const glm::dvec3 across = glm::cross(along, normal), inward = (min + max - on.min - on.max) * 0.5;
                const auto sign = [&](const glm::dvec3& direction)
                    {
                        const double in = direction.x * inward.x + direction.y * inward.y;
                        return in > 1.0 ? 1.0 : in < -1.0 ? -1.0 : 0.0;
                    };
                return glm::dvec4(normal.z, across.z, sign(normal), sign(across));
            };
        const glm::dvec4 before = directionsOf(now);
        BeamPlacing best;
        double leastChange = 1e9;
        for (int side = 0; side < BeamPlacing::k_sides; ++side)
            for (const bool isTurned : { false, true })
            {
                const BeamPlacing placing{ beam, side, isTurned, now.count, 0.0 };
                const glm::dvec4 change = glm::abs(directionsOf(placing) - before);
                const double sum = change.x + change.y + change.z + change.w + (side == now.side ? 0.0 : 0.01) + (isTurned == now.isTurned ? 0.0 : 0.01);
                if (sum >= leastChange) continue;
                leastChange = sum;
                best = placing;
            }
        return best;
    }

} // namespace ports
