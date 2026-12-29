#include "adapters/plugins/StepPlugin/StepReader.h"

#include <BRepMesh_IncrementalMesh.hxx>
#include <BRepTools.hxx>
#include <BRep_Tool.hxx>
#include <Poly_Triangulation.hxx>
#include <STEPControl_Reader.hxx>
#include <Standard_Failure.hxx>
#include <TopExp_Explorer.hxx>
#include <TopLoc_Location.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Shape.hxx>

#include <chrono>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <new>
#include <utility>

namespace {

    // How far the triangles may be from the exact surface.
    struct Detail
    {
        double distance;   // mm
        double angle;      // radians, between neighbouring triangles
    };

    constexpr Detail k_fine{ 0.005, 0.1 };
    constexpr Detail k_coarse{ 0.05, 0.35 };

    // A part to print has tens to hundreds of faces. A file with more than this
    // is an assembly.
    constexpr size_t k_mostFacesForFine = 5000;

    // Takes about 0.4 GB in memory, and as much again on the graphics card.
    constexpr size_t k_mostTriangles = 5'000'000;

    template <typename Visit>
    void forEachFace(const TopoDS_Shape& shape, Visit visit)
    {
        for (TopExp_Explorer faces(shape, TopAbs_FACE); faces.More(); faces.Next())
            visit(TopoDS::Face(faces.Current()));
    }

    size_t countFaces(const TopoDS_Shape& shape)
    {
        size_t count = 0;
        forEachFace(shape, [&](const TopoDS_Face&) { ++count; });
        return count;
    }

    size_t makeTriangles(const TopoDS_Shape& shape, const Detail& detail)
    {
        BRepTools::Clean(shape);
        BRepMesh_IncrementalMesh(shape, detail.distance, Standard_False, detail.angle, Standard_True);

        size_t count = 0;
        forEachFace(shape, [&](const TopoDS_Face& face)
            {
                TopLoc_Location location;
                const auto triangles = BRep_Tool::Triangulation(face, location);
                if (!triangles.IsNull()) count += static_cast<size_t>(triangles->NbTriangles());
            });
        return count;
    }

    void addFace(const TopoDS_Face& face, domain::v1::Mesh& mesh)
    {
        TopLoc_Location location;
        const auto triangles = BRep_Tool::Triangulation(face, location);
        if (triangles.IsNull()) return;

        const gp_Trsf placement = location.Transformation();
        // Counter-clockwise from outside, as in STL files.
        const bool flip = (face.Orientation() == TopAbs_REVERSED) != static_cast<bool>(placement.IsNegative());

        for (int i = 1; i <= triangles->NbTriangles(); ++i)
        {
            int nodes[3];
            triangles->Triangle(i).Get(nodes[0], nodes[1], nodes[2]);
            if (flip) std::swap(nodes[1], nodes[2]);

            glm::vec3 corners[3];
            for (int corner = 0; corner < 3; ++corner)
            {
                const gp_Pnt point = triangles->Node(nodes[corner]).Transformed(placement);
                corners[corner] = glm::vec3(static_cast<float>(point.X()), static_cast<float>(point.Y()),
                    static_cast<float>(point.Z()));
            }

            const glm::vec3 across = glm::cross(corners[1] - corners[0], corners[2] - corners[0]);
            const float length = glm::length(across);
            if (!(length > 0.0f)) continue;   // no area, once rounded to float

            // Three corners of its own for every triangle, like the STL loader.
            for (const glm::vec3& corner : corners)
            {
                domain::v1::Vertex vertex;
                vertex.position = corner;
                vertex.normal = across / length;
                mesh.indices.push_back(static_cast<uint32_t>(mesh.vertices.size()));
                mesh.vertices.push_back(vertex);
            }
        }
    }

    ports::StepReadResult failure(std::string problem)
    {
        return { nullptr, std::move(problem) };
    }

    ports::StepReadResult readFile(const std::string& path)
    {
        const std::filesystem::path file(path);

        STEPControl_Reader reader;
        // OpenCASCADE takes UTF-8.
        if (reader.ReadFile(file.u8string().c_str()) != IFSelect_RetDone)
            return failure("this is not a STEP file, or it is damaged");

        reader.TransferRoots();
        const TopoDS_Shape shape = reader.OneShape();
        const size_t faces = shape.IsNull() ? 0 : countFaces(shape);
        if (faces == 0) return failure("there is no solid model in this STEP file");

        Detail detail = faces <= k_mostFacesForFine ? k_fine : k_coarse;
        size_t triangles = makeTriangles(shape, detail);
        if (triangles > k_mostTriangles && detail.distance < k_coarse.distance)
        {
            detail = k_coarse;
            triangles = makeTriangles(shape, detail);
        }
        if (triangles > k_mostTriangles)
            return failure("it is too big, with " + std::to_string(faces) + " faces. Export the parts you need to files of their own");

        const auto mesh = domain::v1::createMesh({});
        mesh->fileName = file.filename().string();
        mesh->fileLocation = path;
        mesh->vertices.reserve(triangles * 3);
        mesh->indices.reserve(triangles * 3);
        forEachFace(shape, [&](const TopoDS_Face& face) { addFace(face, *mesh); });
        if (mesh->vertices.empty()) return failure("there is no solid model in this STEP file");
        domain::v1::measureMesh(*mesh);

        printf("[Step] %s: %zu faces, %zu triangles within %g mm\n", mesh->fileName.c_str(), faces,
            mesh->indices.size() / 3, detail.distance);
        return { mesh, {} };
    }

}

ports::StepReadResult StepReader::read(const std::string& path)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    const auto start = std::chrono::steady_clock::now();

    ports::StepReadResult result;
    try
    {
        result = readFile(path);
    }
    catch (const std::bad_alloc&)
    {
        result = failure("there is not enough memory to open it");
    }
    catch (const Standard_Failure& error)
    {
        result = failure(std::string("OpenCASCADE could not read it: ") + error.GetMessageString());
    }
    catch (const std::exception& error)
    {
        result = failure(error.what());
    }

    const std::chrono::duration<double> seconds = std::chrono::steady_clock::now() - start;
    if (result.mesh)
        printf("[Step] read %s in %.1f s\n", path.c_str(), seconds.count());
    else
        printf("[Step] could not read %s: %s (%.1f s)\n", path.c_str(), result.problem.c_str(), seconds.count());
    return result;
}
