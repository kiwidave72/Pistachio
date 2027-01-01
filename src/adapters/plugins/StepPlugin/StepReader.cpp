#include "adapters/plugins/StepPlugin/StepReader.h"

#include <BRepMesh_IncrementalMesh.hxx>
#include <BRepTools.hxx>
#include <BRep_Builder.hxx>
#include <BRep_Tool.hxx>
#include <Poly_Triangulation.hxx>
#include <Quantity_ColorRGBA.hxx>
#include <Standard_Version.hxx>
#include <STEPCAFControl_Reader.hxx>
#include <Standard_Failure.hxx>
#include <TDF_Label.hxx>
#include <TDF_LabelSequence.hxx>
#include <TDataStd_Name.hxx>
#include <TDocStd_Document.hxx>
#include <TopExp_Explorer.hxx>
#include <TopLoc_Location.hxx>
#include <gp_Trsf.hxx>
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
#include <vector>

namespace {

    // How far the triangles may be from the exact surface.
    struct Detail
    {
        double distance;   // mm
        double angle;      // radians, between neighbouring triangles
    };

    // Add 1 after every change that gives other triangles, colors, or names or order
    // of nested parts, also to the numbers below. Otherwise files that were opened
    // before keep the old ones.
    constexpr int k_version = 1;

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

    glm::dmat4 toMatrix(const TopLoc_Location& place)
    {
        const gp_Trsf transform = place.Transformation();
        glm::dmat4 matrix(1.0);
        for (int row = 1; row <= 3; ++row)
            for (int column = 1; column <= 4; ++column) matrix[column - 1][row - 1] = transform.Value(row, column);
        return matrix;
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

    std::string nameOf(const TDF_Label& label)
    {
        Handle(TDataStd_Name) attribute;
        if (!label.FindAttribute(TDataStd_Name::GetID(), attribute)) return {};

        const TCollection_ExtendedString& name = attribute->Get();
        std::vector<char> text(static_cast<size_t>(name.LengthOfCString()) + 1, '\0');
        Standard_PCharacter start = text.data();
        name.ToUTF8CString(start);
        return text.data();
    }

    size_t countBodies(const TopoDS_Shape& shape)
    {
        size_t count = 0;
        for (TopExp_Explorer bodies(shape, TopAbs_SOLID); bodies.More(); bodies.Next()) ++count;
        return count;
    }

    // Fills a mesh with the triangles of the shapes, in the order of the assembly
    // tree, and with that tree itself.
    class MeshBuilder
    {
    public:
        MeshBuilder(domain::v1::Mesh& mesh, const XCAFPrs_IndexedDataMapOfShapeStyle& styles)
            : m_mesh(mesh), m_styles(styles) {}

        std::set<VertexColor> colors;
        size_t coloredFaces = 0;

        // A shape from the file, with what is in it as nested parts. If it is the
        // only one, it is the whole file, and not a nested part itself.
        void addRoot(const TDF_Label& label, bool isOnlyOne)
        {
            if (isOnlyOne) addContents(label, TopLoc_Location(), VertexColor{});
            else addPart(label, nameOf(label), TopLoc_Location(), VertexColor{});
        }

    private:
        // A color is that of the face, or else of the nearest thing around it that
        // has one: its body, or the part or assembly that is in.
        VertexColor colorOf(const TopoDS_Shape& shape, const VertexColor& around) const
        {
            const XCAFPrs_Style* style = m_styles.Seek(shape);
            return style && style->IsSetColorSurf() ? toScreenColor(style->GetColorSurf()) : around;
        }

        int beginPart(std::string name, const TopLoc_Location& place)
        {
            const int part = static_cast<int>(m_mesh.parts.size());
            m_mesh.parts.push_back({ name.empty() ? "Part " + std::to_string(part + 1) : std::move(name), m_parent, 0,
                toMatrix(place) });
            m_mesh.partRanges.push_back({ static_cast<uint32_t>(m_mesh.indices.size()), 0 });
            m_parent = part;
            return part;
        }

        void endPart(int part)
        {
            m_mesh.parts[part].nested = static_cast<int>(m_mesh.parts.size()) - part - 1;
            auto& range = m_mesh.partRanges[part];
            range.count = static_cast<uint32_t>(m_mesh.indices.size()) - range.first;
            m_parent = m_mesh.parts[part].parent;

            // Nothing to see, such as a sketch.
            if (range.count > 0) return;
            m_mesh.parts.resize(part);
            m_mesh.partRanges.resize(part);
        }

        void addPart(const TDF_Label& label, std::string name, const TopLoc_Location& place, const VertexColor& around)
        {
            const int part = beginPart(std::move(name), place);
            addContents(label, place, around);
            endPart(part);
        }

        void addContents(const TDF_Label& label, const TopLoc_Location& place, const VertexColor& around)
        {
            const TopoDS_Shape shape = XCAFDoc_ShapeTool::GetShape(label).Moved(place);
            const VertexColor color = colorOf(shape, around);

            TDF_LabelSequence components;
            if (!XCAFDoc_ShapeTool::GetComponents(label, components) || components.IsEmpty())
            {
                // One body is the part itself.
                int number = countBodies(shape) > 1 ? 1 : 0;
                addShape(shape, around, number, place);
                return;
            }

            for (const TDF_Label& component : components)
            {
                TDF_Label original;
                if (!XCAFDoc_ShapeTool::GetReferredShape(component, original)) continue;
                // The name in the CAD program. That of the component is often only a number.
                std::string name = nameOf(original);
                if (name.empty()) name = nameOf(component);
                const TopLoc_Location componentPlace = place * XCAFDoc_ShapeTool::GetLocation(component);
                addPart(original, std::move(name), componentPlace, color);
            }
        }

        // `body` is the number of the next body, or 0 if bodies are not parts. `place`
        // is that of the part they are in, because a body has no coordinates of its own.
        void addShape(const TopoDS_Shape& shape, const VertexColor& around, int& body, const TopLoc_Location& place)
        {
            const VertexColor color = colorOf(shape, around);
            if (shape.ShapeType() == TopAbs_FACE)
            {
                addFace(TopoDS::Face(shape), color, m_mesh);
                if (color[3] != 0)
                {
                    colors.insert(color);
                    ++coloredFaces;
                }
                return;
            }

            const bool isPart = body > 0 && shape.ShapeType() == TopAbs_SOLID;
            const int part = isPart ? beginPart("Body " + std::to_string(body++), place) : -1;
            for (TopoDS_Iterator child(shape); child.More(); child.Next()) addShape(child.Value(), color, body, place);
            if (isPart) endPart(part);
        }

        domain::v1::Mesh& m_mesh;
        const XCAFPrs_IndexedDataMapOfShapeStyle& m_styles;
        int m_parent = -1;
    };

    ports::StepReadResult failure(std::string problem)
    {
        return { nullptr, std::move(problem) };
    }

    ports::StepReadResult readFile(const std::string& path)
    {
        const std::filesystem::path file(path);

        // This reader also gives the colors, names and assemblies. It puts everything in a document.
        STEPCAFControl_Reader reader;
        reader.SetColorMode(Standard_True);
        reader.SetNameMode(Standard_True);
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

        MeshBuilder contents(*mesh, styles);
        for (const TDF_Label& root : roots) contents.addRoot(root, roots.Length() == 1);
        if (contents.colors.empty()) mesh->colors = {};
        if (mesh->vertices.empty()) return failure("there is no solid model in this STEP file");
        domain::v1::measureMesh(*mesh);

        printf("[Step] %s: %zu faces, %zu triangles within %g mm\n", mesh->fileName.c_str(), faces,
            mesh->indices.size() / 3, detail.distance);
        printf("[Step] %s: %zu colors, on %zu faces\n", mesh->fileName.c_str(), contents.colors.size(), contents.coloredFaces);
        printf("[Step] %s: %zu nested parts\n", mesh->fileName.c_str(), mesh->parts.size());
        return { mesh, {} };
    }

}

std::string StepReader::version() const
{
    return "reader " + std::to_string(k_version) + ", OpenCASCADE " OCC_VERSION_COMPLETE;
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
