#include "adapters/plugins/ComponentResolverPlugin/Solid.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

using domain::v1::FlatFace;
using domain::v1::PartShape;

namespace {

    using namespace resolver;

    constexpr size_t k_mostFlats = 60;         // the small ones say little
    constexpr double k_likeSize = 0.9;         // smaller / larger
    constexpr double k_sameOffset = 0.06;      // mm, between two faces that should be one
    constexpr double k_sameRadius = 0.3;       // mm
    constexpr double k_parallel = 0.9999;      // cosine
    constexpr int k_mostHoles = 8;             // that count
    constexpr double k_perHole = 0.08;
    constexpr double k_leastScore = 0.75;      // parts that have nothing in common get 0.67 at most
    constexpr double k_leastFlats = 0.45;
    constexpr double k_asGood = 0.02;
    // For a part with another design in the same place.
    constexpr double k_leastSpace = 0.6;
    constexpr int k_leastHoles = 2;
    constexpr double k_leastFlatsInSpace = 0.28;
    constexpr double k_holeWeight = 150.0;     // mm2, as if a hole was a flat face
    constexpr size_t k_triedOffsets = 4;       // on each axis

    const std::vector<glm::dmat3>& turns()
    {
        static const std::vector<glm::dmat3> all = []
            {
                std::vector<glm::dmat3> found;
                std::array<int, 3> axes{ 0, 1, 2 };
                do
                {
                    for (int signs = 0; signs < 8; ++signs)
                    {
                        glm::dmat3 turn(0.0);
                        for (int i = 0; i < 3; ++i) turn[i][axes[i]] = signs >> i & 1 ? -1.0 : 1.0;
                        if (glm::determinant(turn) > 0.0) found.push_back(turn);
                    }
                } while (std::next_permutation(axes.begin(), axes.end()));
                return found;
            }();
        return all;
    }

    bool isLike(double a, double b)
    {
        a = std::max(a, 1.0);
        b = std::max(b, 1.0);
        return std::min(a, b) > k_likeSize * std::max(a, b);
    }

    int likeSizes(const glm::dvec3& a, const glm::dvec3& b)
    {
        return int(isLike(a.x, b.x)) + int(isLike(a.y, b.y)) + int(isLike(a.z, b.z));
    }

    struct Vote
    {
        double offset = 0.0;
        double weight = 0.0;
    };

    // The offset that the largest area agrees on.
    double mostVoted(std::vector<Vote>& votes)
    {
        std::sort(votes.begin(), votes.end(), [](const Vote& a, const Vote& b) { return a.offset < b.offset; });
        double best = 0.0, sum = 0.0;
        size_t bestFirst = 0, bestEnd = 0, end = 0;
        for (size_t first = 0; first < votes.size(); ++first)
        {
            while (end < votes.size() && votes[end].offset <= votes[first].offset + k_sameOffset) sum += votes[end++].weight;
            if (sum > best)
            {
                best = sum;
                bestFirst = first;
                bestEnd = end;
            }
            sum -= votes[first].weight;
        }
        return votes[bestFirst + (bestEnd - bestFirst) / 2].offset;
    }

    // The offsets that the largest areas agree on, the best first.
    std::vector<double> mostVoted(std::vector<Vote> votes, size_t most)
    {
        std::vector<double> offsets;
        while (offsets.size() < most && !votes.empty())
        {
            const double offset = mostVoted(votes);
            offsets.push_back(offset);
            votes.erase(std::remove_if(votes.begin(), votes.end(), [&](const Vote& vote) { return std::abs(vote.offset - offset) <= k_sameOffset; }), votes.end());
        }
        return offsets;
    }

}

Solid::Solid(const PartShape& shape) : flats(shape.flats), volume(shape.volume), min(shape.min), max(shape.max)
{
    for (const FlatFace& face : flats) flatArea += face.area;
    std::stable_sort(flats.begin(), flats.end(), [](const FlatFace& a, const FlatFace& b) { return a.area > b.area; });
    if (flats.size() > k_mostFlats) flats.resize(k_mostFlats);
    for (const auto& round : shape.rounds)
    {
        const double length = glm::length(round.to - round.from);
        if (round.isHole && length > 1e-6) holes.push_back({ round.from, (round.to - round.from) / length, round.radius });
    }
    const glm::dvec3 size = shape.size();
    std::array<double, 3> sizes{ size.x, size.y, size.z };
    std::sort(sizes.begin(), sizes.end());
    sorted = { sizes[0], sizes[1], sizes[2] };
}

double LookAlike::score() const
{
    return (first + second) * 0.5 + k_perHole * std::min(holes, k_mostHoles);
}

bool LookAlike::isSame(const Solid& a, const Solid& b) const
{
    return first > 0.995 && second > 0.995 && std::abs(a.volume - b.volume) < 0.002 * b.volume;
}

bool resolver::hasLikeSize(const Solid& a, const Solid& b)
{
    return a.volume > 0.2 * b.volume && a.volume < 5.0 * b.volume && likeSizes(a.sorted, b.sorted) >= 2;
}

namespace {

    // The most that two faces and two holes in the same place are apart, in mm.
    struct Apart
    {
        double faces, holes;
    };
    constexpr Apart k_exact{ k_sameOffset, 0.15 };
    constexpr Apart k_screwed{ 0.2, 0.3 };  // of another design. A screw has that much room
    constexpr Apart k_nearby{ 0.4, 0.5 };   // the place comes from another part

    struct Pair
    {
        size_t a, b;
        double area;
    };

    // One of the 24 turns of the first solid, with what can be on the second one then.
    class Turned
    {
    public:
        Turned(const Solid& a, const Solid& b, const glm::dmat3& turn) : m_a(a), m_b(b), m_turn(turn)
        {
            for (size_t i = 0; i < a.flats.size(); ++i)
            {
                const glm::dvec3 normal = turn * a.flats[i].normal, center = turn * a.flats[i].center;
                for (size_t j = 0; j < b.flats.size(); ++j)
                {
                    if (glm::dot(normal, b.flats[j].normal) < k_parallel) continue;
                    const double area = std::min(a.flats[i].area, b.flats[j].area);
                    m_pairs.push_back({ i, j, area });
                    for (int axis = 0; axis < 3; ++axis)
                        if (std::abs(normal[axis]) > 0.999) m_votes[axis].push_back({ b.flats[j].center[axis] - center[axis], area });
                }
            }
        }

        bool hasVotes() const { return !m_votes[0].empty() && !m_votes[1].empty() && !m_votes[2].empty(); }

        glm::dvec3 bestMove() { return { mostVoted(m_votes[0]), mostVoted(m_votes[1]), mostVoted(m_votes[2]) }; }

        // All moves that are worth a look, when holes count too.
        std::vector<glm::dvec3> moves() const
        {
            auto votes = m_votes;
            for (const Solid::Hole& hole : m_a.holes)
            {
                const glm::dvec3 axis = m_turn * hole.axis, point = m_turn * hole.point;
                for (const Solid::Hole& other : m_b.holes)
                {
                    if (!isSameKind(hole, axis, other)) continue;
                    for (int i = 0; i < 3; ++i)
                        if (std::abs(axis[i]) < 0.01) votes[i].push_back({ other.point[i] - point[i], k_holeWeight });
                }
            }
            std::array<std::vector<double>, 3> offsets;
            for (int i = 0; i < 3; ++i) offsets[i] = mostVoted(std::move(votes[i]), k_triedOffsets);
            std::vector<glm::dvec3> moves;
            for (const double x : offsets[0])
                for (const double y : offsets[1])
                    for (const double z : offsets[2])
                        if (spaceAt({ x, y, z }) >= k_leastSpace) moves.push_back({ x, y, z });
            return moves;
        }

        LookAlike at(const glm::dvec3& move, const Apart& most) const
        {
            std::vector<double> usedA(m_a.flats.size(), 0.0), usedB(m_b.flats.size(), 0.0);
            for (const Pair& pair : m_pairs)
            {
                const FlatFace& f = m_a.flats[pair.a];
                const FlatFace& g = m_b.flats[pair.b];
                const glm::dvec3 apart = m_turn * f.center + move - g.center;
                if (std::abs(glm::dot(apart, g.normal)) > most.faces) continue;
                if (glm::length(apart) > 0.5 * std::sqrt(std::max(f.area, g.area))) continue;
                usedA[pair.a] = std::max(usedA[pair.a], pair.area);
                usedB[pair.b] = std::max(usedB[pair.b], pair.area);
            }
            double areaA = 0.0, areaB = 0.0;
            for (const double area : usedA) areaA += area;
            for (const double area : usedB) areaB += area;
            const double area = std::min(areaA, areaB);

            LookAlike like;
            like.first = area / m_a.flatArea;
            like.second = area / m_b.flatArea;
            like.space = spaceAt(move);
            like.placement = glm::dmat4(m_turn);
            like.placement[3] = glm::dvec4(move, 1.0);

            std::vector<bool> holeA(m_a.holes.size()), holeB(m_b.holes.size());
            for (size_t i = 0; i < m_a.holes.size(); ++i)
            {
                const glm::dvec3 axis = m_turn * m_a.holes[i].axis, point = m_turn * m_a.holes[i].point + move;
                for (size_t j = 0; j < m_b.holes.size(); ++j)
                {
                    if (!isSameKind(m_a.holes[i], axis, m_b.holes[j])) continue;
                    const glm::dvec3 apart = point - m_b.holes[j].point;
                    if (glm::length(apart - m_b.holes[j].axis * glm::dot(apart, m_b.holes[j].axis)) > most.holes) continue;
                    holeA[i] = holeB[j] = true;
                }
            }
            like.holes = static_cast<int>(std::min(std::count(holeA.begin(), holeA.end(), true), std::count(holeB.begin(), holeB.end(), true)));
            return like;
        }

    private:
        static bool isSameKind(const Solid::Hole& hole, const glm::dvec3& axis, const Solid::Hole& other)
        {
            return std::abs(hole.radius - other.radius) <= k_sameRadius && std::abs(glm::dot(axis, other.axis)) >= 0.999;
        }

        double spaceAt(const glm::dvec3& move) const
        {
            const glm::dvec3 p = m_turn * m_a.min + move, q = m_turn * m_a.max + move;
            const glm::dvec3 min = glm::min(p, q), max = glm::max(p, q);
            const glm::dvec3 size = max - min, other = m_b.max - m_b.min;
            const glm::dvec3 common = glm::max(glm::min(max, m_b.max) - glm::max(min, m_b.min), glm::dvec3(0.0));
            const double both = common.x * common.y * common.z;
            return both / (size.x * size.y * size.z + other.x * other.y * other.z - both);
        }

        const Solid& m_a;
        const Solid& m_b;
        const glm::dmat3 m_turn;
        std::vector<Pair> m_pairs;
        std::array<std::vector<Vote>, 3> m_votes;
    };

}

std::vector<LookAlike> resolver::lookAlikes(const Solid& a, const Solid& b)
{
    std::vector<LookAlike> found;
    if (a.flats.empty() || b.flats.empty()) return found;

    std::vector<Turned> others;
    for (const glm::dmat3& turn : turns())
    {
        if (likeSizes(glm::abs(turn * (a.max - a.min)), b.max - b.min) < 2) continue;
        Turned turned(a, b, turn);
        if (!turned.hasVotes()) continue;
        const LookAlike like = turned.at(turned.bestMove(), k_exact);
        if ((like.first + like.second) * 0.5 >= k_leastFlats && like.score() >= k_leastScore) found.push_back(like);
        else others.push_back(std::move(turned));
    }
    if (found.empty() && a.holes.size() >= k_leastHoles && b.holes.size() >= k_leastHoles)
        for (const Turned& turned : others)
        {
            LookAlike best;
            for (const glm::dvec3& move : turned.moves())
            {
                const LookAlike like = turned.at(move, k_screwed);
                if (like.holes >= k_leastHoles && (like.first + like.second) * 0.5 >= k_leastFlatsInSpace && like.score() > best.score()) best = like;
            }
            best.isOtherDesign = true;
            if (best.holes > 0) found.push_back(best);
        }

    double best = 0.0;
    for (const LookAlike& like : found) best = std::max(best, like.score());
    found.erase(std::remove_if(found.begin(), found.end(), [&](const LookAlike& like) { return like.score() < best - k_asGood; }), found.end());
    return found;
}

LookAlike resolver::compareAt(const Solid& a, const Solid& b, const glm::dmat4& placement)
{
    if (a.flats.empty() || b.flats.empty()) return {};
    return Turned(a, b, glm::dmat3(placement)).at(glm::dvec3(placement[3]), k_nearby);
}

const std::vector<glm::dmat3>& resolver::quarterTurns()
{
    return turns();
}
