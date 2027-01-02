#include "adapters/plugins/ComponentResolverPlugin/MeshFeatures.h"

#include "adapters/loaders/PartMeshLoader.h"
#include "adapters/loaders/StlLoaderAdapter.h"
#include "adapters/loaders/ThreeMfReader.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <numeric>
#include <unordered_map>
#include <unordered_set>

using domain::v1::ComponentFile;
using domain::v1::PartShape;

namespace {

    constexpr double k_pi = 3.14159265358979323846;
    constexpr double k_smallestFlat = 25.0;     // mm2, as in STEP files
    constexpr double k_weld = 0.001;            // mm, corners that are one
    constexpr double k_flat = 0.99999;          // cosine, 0.26 degrees
    constexpr double k_offPlane = 0.01;         // mm
    constexpr double k_mostTurn = 0.70;         // cosine between two sides of a round hole with 8 sides or more
    constexpr size_t k_triedStarts = 2000;
    constexpr size_t k_leastSides = 6;          // triangles
    constexpr size_t k_startSize = 10;          // triangles
    constexpr double k_offCircle = 0.04;        // mm
    constexpr double k_leastAround = 0.7;       // of a whole circle
    constexpr double k_across = 0.03;           // cosine between the axis of a hole and its sides
    constexpr double k_largestRound = 50.0;     // mm, a radius

    struct CornerKey
    {
        std::int64_t x, y, z;
        bool operator==(const CornerKey& other) const { return x == other.x && y == other.y && z == other.z; }
    };
    struct CornerHash
    {
        size_t operator()(const CornerKey& key) const
        {
            return static_cast<size_t>(key.x * 73856093) ^ static_cast<size_t>(key.y * 19349663) ^ static_cast<size_t>(key.z * 83492791);
        }
    };

    class Surface
    {
    public:
        explicit Surface(const std::vector<glm::dvec3>& corners)
        {
            std::unordered_map<CornerKey, int, CornerHash> known;
            for (size_t i = 0; i + 2 < corners.size(); i += 3)
            {
                Triangle triangle;
                for (int k = 0; k < 3; ++k)
                {
                    const glm::dvec3& p = corners[i + k];
                    const CornerKey key{ std::llround(p.x / k_weld), std::llround(p.y / k_weld), std::llround(p.z / k_weld) };
                    const auto [found, isNew] = known.emplace(key, static_cast<int>(m_points.size()));
                    if (isNew) m_points.push_back(p);
                    triangle.points[k] = found->second;
                }
                const glm::dvec3 a = m_points[triangle.points[0]], b = m_points[triangle.points[1]], c = m_points[triangle.points[2]];
                const glm::dvec3 across = glm::cross(b - a, c - a);
                const double length = glm::length(across);
                if (length < 1e-9) continue;
                triangle.normal = across / length;
                triangle.area = length * 0.5;
                triangle.middle = (a + b + c) / 3.0;
                m_volume += glm::dot(a, glm::cross(b, c)) / 6.0;
                m_triangles.push_back(triangle);
            }
            findNeighbors();
            findFaces();
        }

        PartShape describe() const
        {
            PartShape shape;
            if (m_points.empty()) return shape;
            shape.min = shape.max = m_points.front();
            for (const glm::dvec3& p : m_points)
            {
                shape.min = glm::min(shape.min, p);
                shape.max = glm::max(shape.max, p);
            }
            shape.volume = std::abs(m_volume);
            shape.faces = static_cast<int>(m_faces.size());
            // Some programs write the triangles the wrong way around.
            const double side = m_volume < 0.0 ? -1.0 : 1.0;
            for (const Face& face : m_faces)
                if (face.area >= k_smallestFlat) shape.flats.push_back({ face.middle, face.normal * side, face.area });
            findRounds(shape, side);
            return shape;
        }

    private:
        struct Triangle
        {
            std::array<int, 3> points{};
            std::array<int, 3> neighbors{ -1, -1, -1 };   // behind the edge from point k to the next
            glm::dvec3 normal{ 0.0 }, middle{ 0.0 };
            double area = 0.0;
            int face = -1;
        };
        // Triangles in one plane that touch each other.
        struct Face
        {
            glm::dvec3 normal{ 0.0 }, middle{ 0.0 };
            double area = 0.0;
        };
        void findNeighbors()
        {
            std::unordered_map<std::uint64_t, std::pair<int, int>> open;
            for (int i = 0; i < static_cast<int>(m_triangles.size()); ++i)
                for (int k = 0; k < 3; ++k)
                {
                    const auto a = static_cast<std::uint64_t>(m_triangles[i].points[k]);
                    const auto b = static_cast<std::uint64_t>(m_triangles[i].points[(k + 1) % 3]);
                    const auto other = open.find(b << 32 | a);
                    if (other == open.end())
                    {
                        open[a << 32 | b] = { i, k };
                        continue;
                    }
                    m_triangles[i].neighbors[k] = other->second.first;
                    m_triangles[other->second.first].neighbors[other->second.second] = i;
                    open.erase(other);
                }
        }

        void findFaces()
        {
            // From the largest triangle, because the normal of a tiny one is not exact.
            std::vector<int> order(m_triangles.size());
            std::iota(order.begin(), order.end(), 0);
            std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return m_triangles[a].area > m_triangles[b].area; });
            std::vector<int> next;
            for (const int first : order)
            {
                if (m_triangles[first].face >= 0) continue;
                const int index = static_cast<int>(m_faces.size());
                const glm::dvec3 normal = m_triangles[first].normal, origin = m_triangles[first].middle;
                Face face;
                face.normal = normal;
                m_triangles[first].face = index;
                next.assign(1, first);
                while (!next.empty())
                {
                    const Triangle& triangle = m_triangles[next.back()];
                    next.pop_back();
                    face.area += triangle.area;
                    face.middle += triangle.middle * triangle.area;
                    for (const int i : triangle.neighbors)
                    {
                        if (i < 0 || m_triangles[i].face >= 0) continue;
                        if (glm::dot(m_triangles[i].normal, normal) < k_flat && m_triangles[i].area > 1e-4) continue;
                        const auto& points = m_triangles[i].points;
                        if (std::any_of(points.begin(), points.end(), [&](int p) { return std::abs(glm::dot(m_points[p] - origin, normal)) > k_offPlane; })) continue;
                        m_triangles[i].face = index;
                        next.push_back(i);
                    }
                }
                face.middle /= face.area;
                m_faces.push_back(face);
            }
        }

        // Only those along one of the axes, because parts are not compared in other
        // directions. The corners of a side can be anywhere along the axis, as in a
        // hole that ends in a sloped surface.
        void findRounds(PartShape& shape, double side) const
        {
            std::vector<int> group;
            for (int axis = 0; axis < 3; ++axis)
                for (const bool isHole : { true, false })
                {
                    std::vector<bool> used(m_triangles.size(), false);
                    std::vector<Piece> pieces;
                    for (int first = 0; first < static_cast<int>(m_triangles.size()); ++first)
                    {
                        if (used[first] || !isAlong(m_triangles[first], axis)) continue;
                        used[first] = true;
                        group.assign(1, first);
                        for (size_t at = 0; at < group.size(); ++at)
                        {
                            const Triangle& triangle = m_triangles[group[at]];
                            for (const int i : triangle.neighbors)
                            {
                                if (i < 0 || used[i] || !isAlong(m_triangles[i], axis) || !goesAround(triangle, m_triangles[i], isHole ? side : -side)) continue;
                                used[i] = true;
                                group.push_back(i);
                            }
                        }
                        if (group.size() >= k_leastSides) addPieces(group, axis, pieces);
                    }
                    joinPieces(pieces, axis, isHole, shape);
                }
        }

        static bool isAlong(const Triangle& triangle, int axis) { return std::abs(triangle.normal[axis]) < k_across; }

        // Flat, or a small turn to the inside.
        static bool goesAround(const Triangle& a, const Triangle& b, double side)
        {
            const double turn = glm::dot(a.normal, b.normal);
            return turn > k_flat || (turn > k_mostTurn && glm::dot(a.normal, b.middle - a.middle) * side > 0.0);
        }

        struct Circle
        {
            glm::dvec2 center{ 0.0 };
            double radius = 0.0;
        };
        // A part of a round surface.
        struct Piece
        {
            Circle circle;
            double from, to;              // along the axis
            std::vector<double> angles;   // of its corners
        };

        // The one that is nearest to all the points: x2 + y2 = 2 a x + 2 b y + c.
        static Circle circleOf(const std::vector<glm::dvec2>& points)
        {
            glm::dvec2 origin(0.0);
            for (const auto& p : points) origin += p / static_cast<double>(points.size());
            glm::dmat3 sums(0.0);
            glm::dvec3 right(0.0);
            for (const auto& p : points)
            {
                const glm::dvec3 row(p - origin, 1.0);
                sums += glm::outerProduct(row, row);
                right += row * glm::dot(p - origin, p - origin);
            }
            if (std::abs(glm::determinant(sums)) < 1e-9) return {};
            const glm::dvec3 solved = glm::inverse(sums) * right;
            const glm::dvec2 offset(solved.x * 0.5, solved.y * 0.5);
            return { origin + offset, std::sqrt(std::max(0.0, solved.z + glm::dot(offset, offset))) };
        }

        // Mostly the group is one round hole or a piece of one. But what runs smoothly into
        // a hole is in the group too, such as the rounded edge of something else. Then
        // this starts with a few triangles next to each other, and adds what is on the
        // same circle.
        void addPieces(const std::vector<int>& group, int axis, std::vector<Piece>& pieces) const
        {
            std::vector<int> found = group;
            Circle circle = circleOf(pointsOf(found, axis));
            if (keepOn(found, axis, circle) == 0)
            {
                addPiece(found, axis, circle, pieces);
                return;
            }
            std::unordered_set<int> left(group.begin(), group.end());
            const size_t step = std::max<size_t>(1, group.size() / k_triedStarts);
            for (size_t start = 0; start < group.size(); start += step)
            {
                if (!left.count(group[start])) continue;
                found.assign(1, group[start]);
                for (size_t at = 0; at < found.size() && found.size() < k_startSize; ++at)
                    for (const int i : m_triangles[found[at]].neighbors)
                        if (left.count(i) && std::find(found.begin(), found.end(), i) == found.end()) found.push_back(i);
                circle = circleOf(pointsOf(found, axis));
                if (found.size() < k_leastSides || circle.radius > k_largestRound || keepOn(found, axis, circle) != 0) continue;
                found.assign(left.begin(), left.end());
                keepOn(found, axis, circle);
                for (const int i : found) left.erase(i);
                addPiece(found, axis, circle, pieces);
            }
        }

        std::vector<glm::dvec2> pointsOf(const std::vector<int>& group, int axis) const
        {
            std::vector<glm::dvec2> points;
            for (const int i : group)
                for (const int point : m_triangles[i].points) points.push_back({ m_points[point][(axis + 1) % 3], m_points[point][(axis + 2) % 3] });
            return points;
        }

        // Returns how many triangles are not on the circle.
        size_t keepOn(std::vector<int>& group, int axis, const Circle& circle) const
        {
            const std::vector<glm::dvec2> points = pointsOf(group, axis);
            const size_t before = group.size();
            size_t kept = 0;
            for (size_t i = 0; i < before; ++i)
                if (std::all_of(points.begin() + 3 * i, points.begin() + 3 * i + 3,
                    [&](const glm::dvec2& p) { return std::abs(glm::length(p - circle.center) - circle.radius) <= k_offCircle; })) group[kept++] = group[i];
            group.resize(kept);
            return before - kept;
        }

        static std::vector<double> anglesOf(const std::vector<glm::dvec2>& points, const Circle& circle)
        {
            std::vector<double> angles;
            for (const auto& p : points) angles.push_back(std::atan2(p.y - circle.center.y, p.x - circle.center.x));
            return angles;
        }

        static bool goAllAround(std::vector<double> angles)
        {
            std::sort(angles.begin(), angles.end());
            double widest = angles.front() + 2.0 * k_pi - angles.back();
            for (size_t i = 1; i < angles.size(); ++i) widest = std::max(widest, angles[i] - angles[i - 1]);
            return widest <= (1.0 - k_leastAround) * 2.0 * k_pi;
        }

        void addPiece(const std::vector<int>& group, int axis, const Circle& circle, std::vector<Piece>& pieces) const
        {
            if (group.size() < k_leastSides || circle.radius < 0.2 || circle.radius > k_largestRound) return;
            Piece piece{ circle, std::numeric_limits<double>::max(), std::numeric_limits<double>::lowest(), anglesOf(pointsOf(group, axis), circle) };
            for (const int i : group)
                for (const int point : m_triangles[i].points)
                {
                    piece.from = std::min(piece.from, m_points[point][axis]);
                    piece.to = std::max(piece.to, m_points[point][axis]);
                }
            pieces.push_back(std::move(piece));
        }

        // A hole can be cut into pieces by something that goes through it. Rounded edges
        // are pieces of a circle too, and are left out because they do not go around.
        static void joinPieces(const std::vector<Piece>& pieces, int axis, bool isHole, PartShape& shape)
        {
            std::vector<bool> used(pieces.size(), false);
            for (size_t i = 0; i < pieces.size(); ++i)
            {
                if (used[i]) continue;
                Piece whole = pieces[i];
                for (size_t j = i + 1; j < pieces.size(); ++j)
                {
                    const Piece& other = pieces[j];
                    if (used[j] || std::abs(other.circle.radius - whole.circle.radius) > k_offCircle
                        || glm::length(other.circle.center - whole.circle.center) > k_offCircle
                        || other.from > whole.to + k_offCircle || whole.from > other.to + k_offCircle) continue;
                    used[j] = true;
                    whole.from = std::min(whole.from, other.from);
                    whole.to = std::max(whole.to, other.to);
                    whole.angles.insert(whole.angles.end(), other.angles.begin(), other.angles.end());
                }
                if (!goAllAround(std::move(whole.angles))) continue;
                glm::dvec3 start(0.0);
                start[axis] = whole.from;
                start[(axis + 1) % 3] = whole.circle.center.x;
                start[(axis + 2) % 3] = whole.circle.center.y;
                glm::dvec3 end = start;
                end[axis] = whole.to;
                shape.rounds.push_back({ whole.circle.radius, isHole, start, end });
            }
        }

        std::vector<glm::dvec3> m_points;
        std::vector<Triangle> m_triangles;
        std::vector<Face> m_faces;
        double m_volume = 0.0;
    };

    // Without a scale and not mirrored.
    bool isRigid(const glm::dmat4& placement)
    {
        const glm::dmat3 turn(placement);
        const glm::dmat3 product = glm::transpose(turn) * turn;
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j)
                if (std::abs(product[i][j] - (i == j ? 1.0 : 0.0)) > 1e-4) return false;
        return glm::determinant(turn) > 0.0;
    }

}

PartShape resolver::describeTriangles(const std::vector<glm::dvec3>& corners)
{
    return Surface(corners).describe();
}

std::string resolver::readMeshFeatures(const std::string& path, ComponentFile& file)
{
    const std::filesystem::path source(path);
    file = {};
    std::shared_ptr<domain::v1::Mesh> mesh;
    if (adapters::is3mfFile(source))
    {
        ports::StepReadResult read = adapters::read3mf(path);
        if (!read.mesh) return read.problem;
        mesh = read.mesh;
    }
    else
    {
        domain::v1::ModelCache cache;
        StlLoaderAdapter loader(cache);
        if (!loader.load(path)) return "there is no model in this file";
        mesh = loader.getMesh();
    }

    const auto cornersOf = [&](const domain::v1::IndexRange& range, const glm::dmat4& toPart)
        {
            std::vector<glm::dvec3> corners;
            corners.reserve(range.count);
            for (std::uint32_t i = range.first; i < range.first + range.count; ++i)
                corners.emplace_back(toPart * glm::dvec4(mesh->vertices[mesh->indices[i]].position, 1.0));
            return corners;
        };
    const auto addPart = [&](const std::string& name, int parent, const glm::dmat4& placement, const domain::v1::IndexRange& range)
        {
            file.parts.push_back({ name, parent, static_cast<int>(file.shapes.size()), placement });
            file.shapes.push_back(describeTriangles(cornersOf(range, glm::inverse(placement))));
        };
    if (mesh->parts.empty())
    {
        addPart(source.stem().u8string(), -1, glm::dmat4(1.0), { 0, static_cast<std::uint32_t>(mesh->indices.size()) });
        return {};
    }
    // All of them, so that the numbers of the parents stay the same.
    for (size_t i = 0; i < mesh->parts.size(); ++i)
    {
        const auto& part = mesh->parts[i];
        if (part.nested == 0 && mesh->partRanges[i].count > 0 && isRigid(part.placement))
            addPart(part.name, part.parent, part.placement, mesh->partRanges[i]);
        else
            file.parts.push_back({ part.name, part.parent, -1, part.placement });
    }
    return {};
}
