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
    constexpr double k_sameAxis = 0.15;        // mm, between two holes
    constexpr double k_sameRadius = 0.3;       // mm
    constexpr double k_parallel = 0.9999;      // cosine
    constexpr int k_mostHoles = 8;             // that count
    constexpr double k_perHole = 0.08;
    constexpr double k_leastScore = 0.75;      // parts that have nothing in common get 0.67 at most
    constexpr double k_leastFlats = 0.45;
    constexpr double k_asGood = 0.02;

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

std::vector<LookAlike> resolver::lookAlikes(const Solid& a, const Solid& b)
{
    std::vector<LookAlike> found;
    if (a.flats.empty() || b.flats.empty()) return found;

    struct Pair
    {
        size_t a, b;
        double area;
    };
    std::vector<Pair> pairs;
    std::array<std::vector<Vote>, 3> votes;
    std::vector<double> usedA, usedB;
    for (const glm::dmat3& turn : turns())
    {
        if (likeSizes(glm::abs(turn * (a.max - a.min)), b.max - b.min) < 2) continue;
        pairs.clear();
        for (auto& axis : votes) axis.clear();
        for (size_t i = 0; i < a.flats.size(); ++i)
        {
            const glm::dvec3 normal = turn * a.flats[i].normal, center = turn * a.flats[i].center;
            for (size_t j = 0; j < b.flats.size(); ++j)
            {
                if (glm::dot(normal, b.flats[j].normal) < k_parallel) continue;
                const double area = std::min(a.flats[i].area, b.flats[j].area);
                pairs.push_back({ i, j, area });
                for (int axis = 0; axis < 3; ++axis)
                    if (std::abs(normal[axis]) > 0.999) votes[axis].push_back({ b.flats[j].center[axis] - center[axis], area });
            }
        }
        if (votes[0].empty() || votes[1].empty() || votes[2].empty()) continue;
        const glm::dvec3 move(mostVoted(votes[0]), mostVoted(votes[1]), mostVoted(votes[2]));

        usedA.assign(a.flats.size(), 0.0);
        usedB.assign(b.flats.size(), 0.0);
        for (const Pair& pair : pairs)
        {
            const FlatFace& f = a.flats[pair.a];
            const FlatFace& g = b.flats[pair.b];
            const glm::dvec3 apart = turn * f.center + move - g.center;
            if (std::abs(glm::dot(apart, g.normal)) > k_sameOffset) continue;
            if (glm::length(apart) > 0.5 * std::sqrt(std::max(f.area, g.area))) continue;
            usedA[pair.a] = std::max(usedA[pair.a], pair.area);
            usedB[pair.b] = std::max(usedB[pair.b], pair.area);
        }
        double areaA = 0.0, areaB = 0.0;
        for (const double area : usedA) areaA += area;
        for (const double area : usedB) areaB += area;
        const double area = std::min(areaA, areaB);

        LookAlike like;
        like.first = area / a.flatArea;
        like.second = area / b.flatArea;
        if ((like.first + like.second) * 0.5 < k_leastFlats) continue;

        std::vector<bool> holeA(a.holes.size()), holeB(b.holes.size());
        for (size_t i = 0; i < a.holes.size(); ++i)
        {
            const glm::dvec3 axis = turn * a.holes[i].axis, point = turn * a.holes[i].point + move;
            for (size_t j = 0; j < b.holes.size(); ++j)
            {
                if (std::abs(a.holes[i].radius - b.holes[j].radius) > k_sameRadius) continue;
                if (std::abs(glm::dot(axis, b.holes[j].axis)) < 0.999) continue;
                const glm::dvec3 apart = point - b.holes[j].point;
                if (glm::length(apart - b.holes[j].axis * glm::dot(apart, b.holes[j].axis)) > k_sameAxis) continue;
                holeA[i] = holeB[j] = true;
            }
        }
        like.holes = static_cast<int>(std::min(std::count(holeA.begin(), holeA.end(), true), std::count(holeB.begin(), holeB.end(), true)));
        if (like.score() < k_leastScore) continue;
        like.placement = glm::dmat4(turn);
        like.placement[3] = glm::dvec4(move, 1.0);
        found.push_back(like);
    }

    double best = 0.0;
    for (const LookAlike& like : found) best = std::max(best, like.score());
    found.erase(std::remove_if(found.begin(), found.end(), [&](const LookAlike& like) { return like.score() < best - k_asGood; }), found.end());
    return found;
}
