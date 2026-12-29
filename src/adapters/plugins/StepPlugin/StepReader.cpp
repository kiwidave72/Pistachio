#include "adapters/plugins/StepPlugin/StepReader.h"

#include <BRepMesh_IncrementalMesh.hxx>
#include <BRepTools.hxx>
#include <BRep_Builder.hxx>
#include <BRep_Tool.hxx>
#include <Poly_Triangulation.hxx>
#include <Quantity_ColorRGBA.hxx>
#include <STEPCAFControl_Reader.hxx>
#include <Standard_Failure.hxx>
#include <TDF_LabelSequence.hxx>
#include <TDocStd_Document.hxx>
#include <TopExp_Explorer.hxx>
#include <TopLoc_Location.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Compound.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Iterator.hxx>
#include <TopoDS_Shape.hxx>
#include <XCAFDoc_DocumentTool.hxx>
#include <XCAFDoc_ShapeTool.hxx>
#include <XCAFPrs.hxx>
#include <XCAFPrs_IndexedDataMapOfShapeStyle.hxx>
#include <XCAFPrs_Style.hxx>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <new>
#include <set>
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

    using domain::v1::VertexColor;

    VertexColor toScreenColor(const Quantity_Color& color)
    {
        double red = 0.0, green = 0.0, blue = 0.0;
        color.Values(red, green, blue, Quantity_TOC_sRGB);
        const auto byte = [](double value) { return static_cast<uint8_t>(std::lround(std::clamp(value, 0.0, 1.0) * 255.0)); };
        return { byte(red), byte(green), byte(blue), 255 };
    }

    // Calls visit(face, color) for every face in the shape, in the same order as
    // forEachFace(). A face has its own color, or else that of the nearest shape
    // around it that has one: its body, or the part or assembly that is in.
    template <typename Visit>
    void forEachColoredFace(const TopoDS_Shape& shape, const XCAFPrs_IndexedDataMapOfShapeStyle& styles,
        VertexColor color, Visit& visit)
    {
        if (const XCAFPrs_Style* style = styles.Seek(shape); style && style->IsSetColorSurf())
            color = toScreenColor(style->GetColorSurf());

        if (shape.ShapeType() == TopAbs_FACE)
        {
            visit(TopoDS::Face(shape), color);
            return;
        }
        for (TopoDS_Iterator child(shape); child.More(); child.Next())
            forEachColoredFace(child.Value(), styles, color, visit);
    }

    void addFace(const TopoDS_Face& face, const VertexColor& color, domain::v1::Mesh& mesh)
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
                mesh.colors.push_back(color);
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

        // This reader also gives the colors. It puts everything in a document.
        STEPCAFControl_Reader reader;
        reader.SetColorMode(Standard_True);
        reader.SetNameMode(Standard_False);
        reader.SetLayerMode(Standard_False);
        reader.SetPropsMode(Standard_False);
        // OpenCASCADE takes UTF-8.
        if (reader.ReadFile(file.u8string().c_str()) != IFSelect_RetDone)
            return failure("this is not a STEP file, or it is damaged");

        const Handle(TDocStd_Document) document = new TDocStd_Document("BinXCAF");
        if (!reader.Transfer(document)) return failure("there is no solid model in this STEP file");

        TDF_LabelSequence roots;
        XCAFDoc_DocumentTool::ShapeTool(document->Main())->GetFreeShapes(roots);

        TopoDS_Compound shape;
        BRep_Builder builder;
        builder.MakeCompound(shape);
        XCAFPrs_IndexedDataMapOfShapeStyle styles;
        for (const TDF_Label& root : roots)
        {
            const TopoDS_Shape rootShape = XCAFDoc_ShapeTool::GetShape(root);
            if (rootShape.IsNull()) continue;
            builder.Add(shape, rootShape);
            XCAFPrs::CollectStyleSettings(root, TopLoc_Location(), styles);
        }

        const size_t faces = countFaces(shape);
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
        mesh->colors.reserve(triangles * 3);

        std::set<VertexColor> colors;
        size_t coloredFaces = 0;
        auto visit = [&](const TopoDS_Face& face, const VertexColor& color)
            {
                addFace(face, color, *mesh);
                if (color[3] == 0) return;
                colors.insert(color);
                ++coloredFaces;
            };
        forEachColoredFace(shape, styles, VertexColor{}, visit);
        if (colors.empty()) mesh->colors = {};
        if (mesh->vertices.empty()) return failure("there is no solid model in this STEP file");
        domain::v1::measureMesh(*mesh);

        printf("[Step] %s: %zu faces, %zu triangles within %g mm\n", mesh->fileName.c_str(), faces,
            mesh->indices.size() / 3, detail.distance);
        printf("[Step] %s: %zu colors, on %zu faces\n", mesh->fileName.c_str(), colors.size(), coloredFaces);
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
