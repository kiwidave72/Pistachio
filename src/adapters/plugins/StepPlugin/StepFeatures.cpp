#include "adapters/plugins/StepPlugin/StepFeatures.h"
#include "adapters/plugins/StepPlugin/StepDocument.h"

#include <BRepAdaptor_Surface.hxx>
#include <BRepBndLib.hxx>
#include <BRepGProp.hxx>
#include <Bnd_Box.hxx>
#include <GProp_GProps.hxx>
#include <TopExp_Explorer.hxx>
#include <TopLoc_Location.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Shape.hxx>
#include <XCAFDoc_ShapeTool.hxx>
#include <gp_Cylinder.hxx>
#include <gp_Pln.hxx>
#include <gp_Trsf.hxx>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <exception>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <vector>

using domain::v1::ComponentFile;
using domain::v1::FlatFace;
using domain::v1::PartShape;
using domain::v1::RoundFeature;

namespace {

    constexpr double k_pi = 3.14159265358979323846;
    constexpr double k_smallestFlat = 25.0;   // mm2, smaller ones are no place to join parts
    constexpr double k_same = 0.005;          // mm

    glm::dvec3 toVector(const gp_XYZ& v) { return { v.X(), v.Y(), v.Z() }; }

    // A piece of a round face, before the pieces of one hole are put together.
    struct RoundPiece
    {
        double radius = 0.0;
        bool isHole = true;
        glm::dvec3 axis{ 0.0 };     // direction, with its biggest number positive
        glm::dvec3 foot{ 0.0 };     // the point of the axis that is nearest to the origin
        double from = 0.0, to = 0.0;   // along the axis
        double turn = 0.0;             // radians
    };

    RoundPiece pieceOf(const BRepAdaptor_Surface& surface, bool isReversed)
    {
        const gp_Cylinder cylinder = surface.Cylinder();
        const glm::dvec3 start = toVector(cylinder.Axis().Location().XYZ());
        const glm::dvec3 along = toVector(cylinder.Axis().Direction().XYZ());

        RoundPiece piece;
        piece.radius = cylinder.Radius();
        // The normal of a cylinder points away from its axis, unless one of these turns it around.
        piece.isHole = isReversed == static_cast<bool>(cylinder.Direct());
        piece.turn = std::abs(surface.LastUParameter() - surface.FirstUParameter());

        int biggest = 0;
        for (int i = 1; i < 3; ++i)
            if (std::abs(along[i]) > std::abs(along[biggest]) + 1e-6) biggest = i;
        piece.axis = along[biggest] < 0.0 ? -along : along;
        piece.foot = start - piece.axis * glm::dot(start, piece.axis);
        const double a = glm::dot(start + along * surface.FirstVParameter(), piece.axis);
        const double b = glm::dot(start + along * surface.LastVParameter(), piece.axis);
        piece.from = std::min(a, b);
        piece.to = std::max(a, b);
        return piece;
    }

    bool isSameHole(const RoundPiece& a, const RoundPiece& b)
    {
        return a.isHole == b.isHole && std::abs(a.radius - b.radius) < k_same
            && glm::length(a.axis - b.axis) < 1e-4 && glm::length(a.foot - b.foot) < k_same
            && a.from < b.to + k_same && b.from < a.to + k_same;
    }

    // CAD programs cut a hole into halves or quarters. Rounded edges are pieces of
    // a cylinder too, and are left out because they do not go all the way around.
    std::vector<RoundFeature> joinPieces(const std::vector<RoundPiece>& pieces)
    {
        std::vector<RoundFeature> rounds;
        std::vector<bool> used(pieces.size(), false);
        for (size_t i = 0; i < pieces.size(); ++i)
        {
            if (used[i]) continue;
            RoundPiece whole = pieces[i];
            double surface = whole.turn * (whole.to - whole.from);
            for (size_t j = i + 1; j < pieces.size(); ++j)
            {
                if (used[j] || !isSameHole(whole, pieces[j])) continue;
                used[j] = true;
                whole.from = std::min(whole.from, pieces[j].from);
                whole.to = std::max(whole.to, pieces[j].to);
                surface += pieces[j].turn * (pieces[j].to - pieces[j].from);
            }
            const double length = whole.to - whole.from;
            if (length < 0.1 || surface < 0.7 * 2.0 * k_pi * length) continue;
            rounds.push_back({ whole.radius, whole.isHole, whole.foot + whole.axis * whole.from, whole.foot + whole.axis * whole.to });
        }
        return rounds;
    }

    PartShape describe(const TopoDS_Shape& shape)
    {
        PartShape result;
        std::vector<RoundPiece> pieces;
        for (TopExp_Explorer faces(shape, TopAbs_FACE); faces.More(); faces.Next())
        {
            const TopoDS_Face& face = TopoDS::Face(faces.Current());
            const bool isReversed = face.Orientation() == TopAbs_REVERSED;
            ++result.faces;

            const BRepAdaptor_Surface surface(face, Standard_True);
            if (surface.GetType() == GeomAbs_Cylinder) pieces.push_back(pieceOf(surface, isReversed));
            else if (surface.GetType() == GeomAbs_Plane)
            {
                GProp_GProps properties;
                BRepGProp::SurfaceProperties(face, properties);
                if (std::abs(properties.Mass()) < k_smallestFlat) continue;
                const gp_Pln plane = surface.Plane();
                glm::dvec3 normal = toVector(plane.Axis().Direction().XYZ());
                if (isReversed == static_cast<bool>(plane.Direct())) normal = -normal;
                result.flats.push_back({ toVector(properties.CentreOfMass().XYZ()), normal, std::abs(properties.Mass()) });
            }
        }
        result.rounds = joinPieces(pieces);

        Bnd_Box box;
        BRepBndLib::AddOptimal(shape, box, Standard_False, Standard_False);
        if (!box.IsVoid())
        {
            box.Get(result.min.x, result.min.y, result.min.z, result.max.x, result.max.y, result.max.z);
        }
        GProp_GProps properties;
        BRepGProp::VolumeProperties(shape, properties);
        result.volume = properties.Mass();
        return result;
    }

    class FeatureCollector
    {
    public:
        explicit FeatureCollector(ComponentFile& file) : m_file(file) {}

        void add(const TDF_Label& label, std::string name, const TopLoc_Location& place, int parent)
        {
            const int part = static_cast<int>(m_file.parts.size());
            m_file.parts.push_back({ std::move(name), parent, -1, step::toMatrix(place) });

            TDF_LabelSequence components;
            if (!XCAFDoc_ShapeTool::GetComponents(label, components) || components.IsEmpty())
            {
                const int shape = shapeOf(XCAFDoc_ShapeTool::GetShape(label));
                m_file.parts[part].shape = shape;
                return;
            }
            for (const TDF_Label& component : components)
            {
                TDF_Label original;
                if (!XCAFDoc_ShapeTool::GetReferredShape(component, original)) continue;
                // As in StepReader, so that the parts have the names of the parts tree.
                std::string componentName = step::nameOf(original);
                if (componentName.empty()) componentName = step::nameOf(component);
                add(original, std::move(componentName), place * XCAFDoc_ShapeTool::GetLocation(component), part);
            }
        }

        // After everything was added. Takes as long as reading the file, so this is
        // done on several threads. They only look at the shapes.
        void describeShapes()
        {
            m_file.shapes.resize(m_found.size());
            std::atomic<size_t> next{ 0 };
            std::mutex mutex;
            std::exception_ptr problem;
            const auto work = [&]()
                {
                    try
                    {
                        for (size_t i = next++; i < m_found.size(); i = next++) m_file.shapes[i] = describe(m_found[i]);
                    }
                    catch (...)
                    {
                        std::lock_guard<std::mutex> lock(mutex);
                        problem = std::current_exception();
                        next = m_found.size();
                    }
                };
            // One is left for the window.
            const size_t count = std::min<size_t>({ std::max(std::thread::hardware_concurrency(), 2u) - 1, 8, m_found.size() });
            std::vector<std::thread> threads;
            for (size_t i = 1; i < count; ++i) threads.emplace_back(work);
            work();
            for (std::thread& thread : threads) thread.join();
            if (problem) std::rethrow_exception(problem);
        }

    private:
        int shapeOf(const TopoDS_Shape& shape)
        {
            if (shape.IsNull()) return -1;
            const auto [known, isNew] = m_shapes.emplace(shape.TShape().get(), static_cast<int>(m_found.size()));
            if (isNew) m_found.push_back(shape);
            return known->second;
        }

        ComponentFile& m_file;
        std::unordered_map<const void*, int> m_shapes;
        std::vector<TopoDS_Shape> m_found;   // as in m_file.shapes
    };

}

std::string step::readFeatures(const std::string& path, ComponentFile& file)
{
    const Document source = openDocument(path);
    if (!source.problem.empty()) return source.problem;

    FeatureCollector collector(file);
    for (const TDF_Label& root : source.roots) collector.add(root, nameOf(root), TopLoc_Location(), -1);
    collector.describeShapes();
    return file.shapes.empty() ? "there is no solid model in this STEP file" : std::string();
}
