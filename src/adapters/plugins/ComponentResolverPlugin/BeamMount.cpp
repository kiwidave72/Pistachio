#include "adapters/plugins/ComponentResolverPlugin/BeamMount.h"

#include "adapters/plugins/ComponentResolverPlugin/Connectors.h"
#include "adapters/plugins/ComponentResolverPlugin/PartPlaces.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <map>
#include <regex>
#include <set>

using domain::v1::ComponentFile;
using domain::v1::ComponentPart;
using domain::v1::FlatFace;
using domain::v1::PartShape;
using ports::BeamPlacing;
using ports::BeamReach;
using ports::BeamSeat;
using ports::ComponentMod;
using ports::FrameBeam;
using ports::MateConfidence;

namespace {

    using namespace resolver;

    constexpr double k_sameSize = 0.5;       // mm, between beams
    constexpr double k_shortestBeam = 150.0;
    constexpr double k_onSeat = 0.15;        // mm, between the end of a hole and the seat
    constexpr double k_onLine = 0.1;         // mm, between the screws
    constexpr double k_closestScrews = 8.0;
    constexpr double k_deepestHole = 25.0;
    constexpr double k_leastSeat = 150.0;    // mm2
    constexpr double k_flush = 1.0;          // mm, between an edge of the seat and the beam
    constexpr double k_leastVolume = 800.0;  // mm3, smaller parts are no bracket
    constexpr double k_touching = 1.5;       // mm
    constexpr int k_mostSolids = 400;

    bool isSmallPart(const ComponentFile& file, int part)
    {
        static const std::regex words("magnet|threaded insert|heat ?set|\\bspring\\b", std::regex::icase);
        const std::string& name = file.parts[part].name;
        return isFastener(name) || std::regex_search(name, words);
    }

    // Also if only what it is in has a name.
    bool isBought(const ComponentFile& file, int part)
    {
        static const std::regex words("^(20 ?x? ?20|15 ?x? ?15)( ?\\d* ?mm)?( v\\d+)?( ?\\(\\d+\\))*$|extrusion|nema|stepper|mgn|\\brail\\b|pulley|bearing", std::regex::icase);
        for (int i = part; i >= 0; i = file.parts[i].parent)
        {
            // Brackets are called after the beam that they go on, and so is what they are in.
            if (isBoughtPart(file.parts[i].name) || (i == part && std::regex_search(file.parts[i].name, words))) return true;
            if (file.parts[i].name.find("SOLID") == std::string::npos) break;
        }
        return false;
    }

    // Along x, y or z, or else -1.
    int axisOf(const glm::dvec3& direction)
    {
        for (int axis = 0; axis < 3; ++axis)
            if (std::abs(direction[axis]) > 0.9999) return axis;
        return -1;
    }

    struct Seat
    {
        int part = -1;
        BeamSeat seat;
        bool isFlush = false;   // an edge is where that of the beam is
        bool hasHeads = false;  // room for those of the screws on the other side
    };

    // The best side of a part to go on a beam with.
    std::optional<Seat> seatOf(const ComponentFile& file, int index, double beam)
    {
        const ComponentPart& part = file.parts[index];
        const PartShape& shape = file.shapes[part.shape];
        // M5 for the slot of a 2020 beam, M3 for that of a 1515 one.
        const double smallest = beam > 17.0 ? 2.45 : 1.45, largest = beam > 17.0 ? 2.9 : 1.9;
        const Box box = boxOf(file, part);

        struct End
        {
            glm::dvec3 point;
            glm::dvec3 normal;
            bool hasHead;   // at the other end
        };
        // By the side and how far it is out.
        std::map<std::pair<int, long long>, std::vector<End>> sides;
        const auto toFile = [&](const glm::dvec3& point) { return glm::dvec3(part.placement * glm::dvec4(point, 1.0)); };
        for (const auto& round : shape.rounds)
        {
            if (!round.isHole || round.radius < smallest || round.radius > largest) continue;
            const glm::dvec3 from = toFile(round.from), to = toFile(round.to);
            const double depth = glm::length(to - from);
            if (depth < 1.0 || depth > k_deepestHole) continue;
            const glm::dvec3 direction = (to - from) / depth;
            const int axis = axisOf(direction);
            if (axis < 0) continue;
            for (const bool isTo : { false, true })
            {
                const glm::dvec3 normal = isTo ? direction : -direction, point = isTo ? to : from;
                // A wider hole on the same line, past the other end.
                const bool hasHead = std::any_of(shape.rounds.begin(), shape.rounds.end(), [&](const auto& other)
                    {
                        if (!other.isHole || other.radius < round.radius + 1.0 || other.radius > round.radius * 2.6) return false;
                        const glm::dvec3 a = toFile(other.from) - point, b = toFile(other.to) - point;
                        return glm::length(glm::cross(a, normal)) < 0.2 && glm::length(glm::cross(b, normal)) < 0.2
                            && std::max(glm::dot(a, normal), glm::dot(b, normal)) < -1.0;
                    });
                const double distance = glm::dot(point, normal);
                sides[{ axis * 2 + (normal[axis] > 0.0 ? 1 : 0), std::llround(distance * 5.0) }].push_back({ point, normal, hasHead });
            }
        }

        std::optional<Seat> best;
        double bestScore = 0.0;
        for (const auto& [side, ends] : sides)
        {
            if (ends.size() < 2) continue;
            const glm::dvec3 normal = ends.front().normal;
            const double distance = glm::dot(ends.front().point, normal);
            double area = 0.0;
            const glm::dmat3 turn(part.placement);
            for (const FlatFace& face : shape.flats)
                if (glm::dot(turn * face.normal, normal) > 0.9999 && std::abs(glm::dot(toFile(face.center), normal) - distance) < k_onSeat) area += face.area;
            if (area < k_leastSeat) continue;

            for (int axis = 0; axis < 3; ++axis)
            {
                if (std::abs(normal[axis]) > 0.5) continue;
                const int across = 3 - axis - side.first / 2;
                for (const End& end : ends)
                {
                    std::vector<double> places;
                    int heads = 0;
                    for (const End& other : ends)
                    {
                        if (std::abs(other.point[across] - end.point[across]) > k_onLine) continue;
                        places.push_back(other.point[axis]);
                        heads += other.hasHead;
                    }
                    const auto [low, high] = std::minmax_element(places.begin(), places.end());
                    if (*high - *low < k_closestScrews) continue;

                    Seat seat;
                    seat.part = index;
                    seat.hasHeads = heads > 0;
                    seat.seat.normal = normal;
                    seat.seat.along[axis] = 1.0;
                    seat.seat.point = end.point;
                    seat.seat.point[axis] = (*low + *high) * 0.5;
                    std::sort(places.begin(), places.end());
                    seat.seat.screws = static_cast<int>(std::unique(places.begin(), places.end(),
                        [](double a, double b) { return std::abs(a - b) < 1.0; }) - places.begin());
                    const double before = end.point[across] - box.min[across], after = box.max[across] - end.point[across];
                    seat.isFlush = std::abs(before - beam * 0.5) < k_flush || std::abs(after - beam * 0.5) < k_flush;
                    const double score = seat.seat.screws + (heads > 0 ? 3.0 : 0.0) + (seat.isFlush ? 1.5 : 0.0) + std::min(area / 2000.0, 1.0);
                    if (best && score <= bestScore + 1e-6) continue;
                    best = seat;
                    bestScore = score;
                }
            }
        }
        return best;
    }

    std::vector<Seat> seatsOf(const ComponentFile& file, double beam)
    {
        std::vector<Seat> seats;
        for (int i = 0; i < static_cast<int>(file.parts.size()); ++i)
        {
            if (file.parts[i].shape < 0 || isSmallPart(file, i) || isBought(file, i) || file.shapes[file.parts[i].shape].volume < k_leastVolume) continue;
            if (const auto seat = seatOf(file, i, beam)) seats.push_back(*seat);
        }
        return seats;
    }

    // Only letters and digits, in lower case.
    std::string plain(const std::string& text)
    {
        std::string result;
        for (const char c : text)
            if (std::isalnum(static_cast<unsigned char>(c))) result += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return result;
    }

    // Whether an assembly is called after this toolhead.
    bool isNamedAfter(const std::string& name, const std::string& plainToolhead)
    {
        static const std::regex common("\\b(frame|hardware|front|back|top|bottom|left|right|container|hot ?end|toolhead|carriage|ptfe|wiper|cable|magnet|probe)\\b", std::regex::icase);
        if (std::regex_search(name, common)) return false;
        static const std::regex extra("\\(.*?\\)|\\b(short|medium|long|dock|base|v\\d+)\\b", std::regex::icase);
        // How projects shorten the best known ones.
        static const std::map<std::string, std::string> shortNames = {
            { "sb", "stealthburner" }, { "bb", "blackbird" }, { "db", "dragonburner" }, { "minisb", "ministealthburner" }, { "rb", "rapidburner" } };
        std::string word = plain(std::regex_replace(name, extra, ""));
        if (const auto known = shortNames.find(word); known != shortNames.end()) word = known->second;
        const auto letters = std::count_if(word.begin(), word.end(), [](unsigned char c) { return std::isalpha(c) != 0; });
        return word.size() >= 3 && letters >= 2 && plainToolhead.find(word) != std::string::npos;
    }

    // Which parts of a file to show with one of its seats.
    class VersionPicker
    {
    public:
        explicit VersionPicker(const ComponentFile& file) : m_file(file)
        {
            m_boxes.resize(file.parts.size());
            for (int i = 0; i < static_cast<int>(file.parts.size()); ++i)
            {
                if (file.parts[i].shape < 0) continue;
                m_boxes[i] = boxOf(file, file.parts[i]);
                if (isSmallPart(file, i)) continue;
                m_groups[file.parts[i].parent].push_back(i);
                ++m_solids;
            }
        }

        int solids() const { return m_solids; }
        const Box& box(int part) const { return m_boxes[part]; }

        struct Picked
        {
            std::set<int> parts;
            std::string name;   // of what is for the toolhead
        };

        // Without what would be inside the beam that the anchor goes on.
        Picked pick(const Seat& seat, double beam, const std::string& plainToolhead) const
        {
            const int anchor = seat.part;
            const glm::dvec3 toSide = glm::abs(glm::cross(seat.seat.normal, seat.seat.along)) * (beam * 0.5);
            const glm::dvec3 along = glm::abs(seat.seat.along) * 1e4, far = seat.seat.point + seat.seat.normal * beam;
            const Box inBeam{ glm::min(seat.seat.point, far) - toSide - along, glm::max(seat.seat.point, far) + toSide + along };
            const auto isInBeam = [&](int part) { return commonVolume(m_boxes[part], inBeam) > 0.3 * m_boxes[part].volume(); };

            // What is called after the toolhead goes before others, and the rest is in
            // the order of the file.
            std::vector<std::pair<int, int>> order;
            for (const auto& [group, parts] : m_groups)
            {
                const bool isNamed = group >= 0 && !plainToolhead.empty() && isNamedAfter(m_file.parts[group].name, plainToolhead);
                order.push_back({ group == m_file.parts[anchor].parent ? 0 : isNamed ? 1 : 2, group });
            }
            std::sort(order.begin(), order.end());

            Picked picked;
            std::vector<int> solids{ anchor };
            for (const auto& [rank, group] : order)
            {
                std::vector<int> added;
                bool isOther = false;   // another version of what is there
                for (const int part : m_groups.at(group))
                {
                    if (part == anchor) continue;
                    if (isInBeam(part)) continue;
                    if (std::any_of(solids.begin(), solids.end(), [&](int known) { return areVersions(part, known); }))
                    {
                        isOther = isOther || rank > 0;
                        continue;
                    }
                    if (std::none_of(added.begin(), added.end(), [&](int known) { return areVersions(part, known); })) added.push_back(part);
                }
                if (isOther) continue;
                if (rank == 1 && picked.name.empty() && !added.empty()) picked.name = m_file.parts[group].name;
                solids.insert(solids.end(), added.begin(), added.end());
            }

            // Only what is joined to it, because a file can have loose parts in it.
            std::vector<int> todo{ anchor };
            picked.parts.insert(anchor);
            while (!todo.empty())
            {
                const Box here = m_boxes[todo.back()];
                todo.pop_back();
                const Box around{ here.min - k_touching, here.max + k_touching };
                for (const int part : solids)
                    if (!picked.parts.count(part) && commonVolume(around, m_boxes[part]) > 0.0)
                    {
                        picked.parts.insert(part);
                        todo.push_back(part);
                    }
            }

            // Screws go with what they are in.
            const std::set<int> shown = picked.parts;
            for (int i = 0; i < static_cast<int>(m_file.parts.size()); ++i)
            {
                if (m_file.parts[i].shape < 0 || !isSmallPart(m_file, i)) continue;
                int group = m_file.parts[i].parent;
                while (group >= 0 && !m_groups.count(group)) group = m_file.parts[group].parent;
                const auto solidsIn = m_groups.find(group);
                if (solidsIn == m_groups.end() || std::any_of(solidsIn->second.begin(), solidsIn->second.end(), [&](int part) { return shown.count(part) != 0; }))
                    picked.parts.insert(i);
            }
            return picked;
        }

    private:
        // In the same place, and about as large.
        bool areVersions(int a, int b) const
        {
            const double first = m_boxes[a].volume(), second = m_boxes[b].volume();
            return std::min(first, second) > 0.25 * std::max(first, second) && commonVolume(m_boxes[a], m_boxes[b]) > 0.5 * std::min(first, second);
        }

        const ComponentFile& m_file;
        std::vector<Box> m_boxes;
        std::map<int, std::vector<int>> m_groups;   // the solid parts, by what they are in
        int m_solids = 0;
    };

    BeamReach reachOf(const VersionPicker& picker, const std::set<int>& parts, const BeamSeat& seat)
    {
        Box box;
        for (const int part : parts) box.add(picker.box(part));
        const int axis = axisOf(seat.along);
        return { box.min[axis] - seat.point[axis], box.max[axis] - seat.point[axis] };
    }

    Box moved(const Box& box, const glm::dmat4& placement)
    {
        const glm::dvec3 a(placement * glm::dvec4(box.min, 1.0)), b(placement * glm::dvec4(box.max, 1.0));
        return { glm::min(a, b), glm::max(a, b) };
    }

    // Upright like in its file, inside the frame, and not through other beams. A part
    // for the front is mostly drawn at the front, so as little turned as possible.
    BeamPlacing bestPlacing(const VersionPicker& picker, const std::set<int>& parts, const BeamSeat& seat, const BeamReach& reach,
        const Frame& frame, const std::vector<FrameBeam>& beams)
    {
        const Box whole{ { frame.top.min.x, frame.top.min.y, frame.bottom }, frame.top.max };
        BeamPlacing best;
        double bestScore = std::numeric_limits<double>::lowest();
        for (int beam = 0; beam < static_cast<int>(beams.size()); ++beam)
            for (int side = 0; side < BeamPlacing::k_sides; ++side)
                for (const bool isTurned : { false, true })
                {
                    const BeamPlacing placing{ beam, side, isTurned, 1, 0.0 };
                    const glm::dmat4 placement = ports::placeOnBeam(beams[beam], seat, reach, placing, 0);
                    double volume = 0.0, inside = 0.0, blocked = 0.0;
                    for (const int part : parts)
                    {
                        const Box box = moved(picker.box(part), placement);
                        volume += box.volume();
                        inside += commonVolume(box, whole);
                        for (const FrameBeam& other : beams) blocked += commonVolume(box, { other.min, other.max });
                    }
                    const glm::dvec3 middle = (beams[beam].min + beams[beam].max) * 0.5, center = (whole.min + whole.max) * 0.5;
                    const double score = 3.0 * placement[2][2] + 2.0 * (inside - 2.0 * blocked) / std::max(volume, 1.0)
                        + 0.2 * (placement[0][0] + placement[1][1]) + (middle.z > center.z ? 0.1 : 0.0) + (middle.y < center.y ? 0.05 : 0.0)
                        - (beams[beam].length() < reach.width() ? 2.0 : 0.0) - 0.01 * beam;
                    if (score <= bestScore + 1e-9) continue;
                    bestScore = score;
                    best = placing;
                }
        return best;
    }

}

bool resolver::isMadeForBeam(const ComponentFile& file, double beam)
{
    const std::vector<Seat> seats = seatsOf(file, beam);
    return std::any_of(seats.begin(), seats.end(), [](const Seat& seat) { return seat.isFlush && seat.hasHeads; });
}

std::vector<FrameBeam> resolver::findBeams(const ComponentFile& printer, const Frame& frame)
{
    std::vector<FrameBeam> outer, inner;
    for (const ComponentPart& part : printer.parts)
    {
        if (part.shape < 0) continue;
        const Box box = boxOf(printer, part);
        const glm::dvec3 size = box.size();
        FrameBeam beam;
        for (int axis = 1; axis < 3; ++axis)
            if (size[axis] > size[beam.axis]) beam.axis = axis;
        const double a = size[(beam.axis + 1) % 3], b = size[(beam.axis + 2) % 3];
        if (size[beam.axis] < k_shortestBeam || std::abs(a - frame.beam) > k_sameSize || std::abs(b - frame.beam) > k_sameSize
            || printer.shapes[part.shape].volume < 0.25 * box.volume()) continue;
        beam.min = box.min;
        beam.max = box.max;

        const glm::dvec3 middle = (box.min + box.max) * 0.5;
        const auto isAt = [&](int axis, double end) { return std::abs(middle[axis] - end) < frame.beam; };
        const bool isLeft = isAt(0, frame.top.min.x), isRight = isAt(0, frame.top.max.x);
        const bool isFront = isAt(1, frame.top.min.y), isBack = isAt(1, frame.top.max.y);
        const bool isTop = isAt(2, frame.top.max.z), isBottom = isAt(2, frame.bottom);
        const char* level = isTop ? "Top" : isBottom ? "Bottom" : nullptr;
        const char* const side = isLeft ? "left" : isRight ? "right" : nullptr;
        const char* const end = isFront ? "front" : isBack ? "back" : nullptr;
        if (beam.axis == 2 && side && end) beam.name = std::string("Upright, ") + end + " " + side;
        else if (beam.axis == 1 && level && side) beam.name = std::string(level) + " " + side;
        else if (beam.axis == 0 && level && end) beam.name = std::string(level) + " " + end;
        if (!beam.name.empty())
        {
            outer.push_back(std::move(beam));
            continue;
        }
        beam.name = beam.axis == 0 ? "Inside, left to right" : beam.axis == 1 ? "Inside, front to back" : "Inside, upright";
        inner.push_back(std::move(beam));
    }
    const auto byHeight = [](const FrameBeam& a, const FrameBeam& b) { return a.max.z + a.min.z > b.max.z + b.min.z + 1.0; };
    std::stable_sort(outer.begin(), outer.end(), byHeight);
    std::stable_sort(inner.begin(), inner.end(), byHeight);
    outer.insert(outer.end(), inner.begin(), inner.end());
    std::map<std::string, int> count, used;
    for (const FrameBeam& beam : outer) ++count[beam.name];
    for (FrameBeam& beam : outer)
        if (const std::string name = beam.name; count[name] > 1) beam.name += ", " + std::to_string(++used[name]);
    return outer;
}

std::vector<ComponentMod> resolver::mountsOnBeam(const Component& added, const Frame& frame,
    const std::vector<FrameBeam>& beams, const std::vector<ToolheadName>& toolheads)
{
    std::vector<ComponentMod> mods;
    const ComponentFile& file = added.file;
    const VersionPicker picker(file);
    if (beams.empty() || picker.solids() > k_mostSolids) return mods;

    std::set<int> used;
    for (const Seat& seat : seatsOf(file, frame.beam))
    {
        if (used.count(seat.part)) continue;
        ComponentMod mod;
        mod.file = file.path;
        mod.seat = seat.seat;
        const int group = file.parts[seat.part].parent;
        static const std::regex empty("(solid|compound|body|part|component|\\d|[ _().])*", std::regex::icase);
        mod.part = file.parts[seat.part].name;
        if (group >= 0 && std::regex_match(mod.part, empty)) mod.part = file.parts[group].name;

        std::set<int> first;
        for (const ToolheadName& toolhead : toolheads)
        {
            const auto picked = picker.pick(seat, frame.beam, plain(toolhead.text));
            used.insert(picked.parts.begin(), picked.parts.end());
            ports::ComponentVersion version;
            version.toolhead = toolhead.toolhead;
            version.name = picked.name;
            version.reach = reachOf(picker, picked.parts, seat.seat);
            for (int i = 0; i < static_cast<int>(file.parts.size()); ++i)
                if (file.parts[i].shape >= 0 && !picked.parts.count(i)) version.leftOut.push_back(inFile(file, i));
            if (mod.versions.empty()) first = picked.parts;
            mod.versions.push_back(std::move(version));
        }
        const auto& version = mod.versions.front();
        mod.leftOut = version.leftOut;
        mod.placing = bestPlacing(picker, first, seat.seat, version.reach, frame, beams);
        mod.placements = { ports::placeOnBeam(beams[mod.placing.beam], seat.seat, version.reach, mod.placing, 0) };
        mod.partBefore = "a beam";
        mod.reasons.push_back(std::to_string(seat.seat.screws) + " screw holes in a line, of the size for the slot of the beam");
        if (seat.isFlush) mod.reasons.push_back("its edge lines up with that of the beam");
        mod.confidence = seat.isFlush ? MateConfidence::Likely : MateConfidence::Possible;
        mods.push_back(std::move(mod));
    }
    return mods;
}
