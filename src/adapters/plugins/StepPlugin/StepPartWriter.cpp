#include "adapters/plugins/StepPlugin/StepPartWriter.h"
#include "adapters/plugins/StepPlugin/StepDocument.h"

#include <APIHeaderSection_MakeHeader.hxx>
#include <BRep_Builder.hxx>
#include <STEPCAFControl_Writer.hxx>
#include <StepData_StepModel.hxx>
#include <StepRepr_NextAssemblyUsageOccurrence.hxx>
#include <TCollection_ExtendedString.hxx>
#include <TCollection_HAsciiString.hxx>
#include <TDataStd_Name.hxx>
#include <TopExp_Explorer.hxx>
#include <TopLoc_Location.hxx>
#include <TopoDS_Compound.hxx>
#include <TopoDS_Iterator.hxx>
#include <XCAFDoc_ColorTool.hxx>
#include <XCAFDoc_DocumentTool.hxx>
#include <XCAFDoc_ShapeTool.hxx>
#include <XCAFPrs.hxx>
#include <XCAFPrs_IndexedDataMapOfShapeStyle.hxx>
#include <XCAFPrs_Style.hxx>

#include <utility>

namespace {

    bool hasFaces(const TopoDS_Shape& shape)
    {
        return TopExp_Explorer(shape, TopAbs_FACE).More();
    }

    // The same tree as MeshBuilder in StepReader.cpp puts in Mesh::parts, with what each
    // part is in the STEP file.
    class PartList
    {
    public:
        struct Part
        {
            std::string name;
            int parent = -1;
            TDF_Label label;     // the part itself, not one of its places. Of the part around it for a body
            TopoDS_Shape body;   // in the coordinates of the label, or null if it is not a body
        };

        explicit PartList(const TDF_LabelSequence& roots)
        {
            for (const TDF_Label& root : roots)
            {
                if (roots.Length() == 1) addContents(root);
                else addPart(root, step::nameOf(root));
            }
        }

        bool isOf(const domain::v1::Mesh& mesh) const
        {
            if (mesh.parts.size() != parts.size()) return false;
            for (size_t i = 0; i < parts.size(); ++i)
                if (mesh.parts[i].name != parts[i].name || mesh.parts[i].parent != parts[i].parent) return false;
            return true;
        }

        std::vector<Part> parts;

    private:
        void addPart(const TDF_Label& label, std::string name)
        {
            // Nothing to see, such as a sketch.
            if (!hasFaces(XCAFDoc_ShapeTool::GetShape(label))) return;
            if (name.empty()) name = "Part " + std::to_string(parts.size() + 1);

            const int around = m_parent;
            m_parent = static_cast<int>(parts.size());
            parts.push_back({ std::move(name), around, label, {} });
            addContents(label);
            m_parent = around;
        }

        void addContents(const TDF_Label& label)
        {
            TDF_LabelSequence components;
            if (!XCAFDoc_ShapeTool::GetComponents(label, components) || components.IsEmpty())
            {
                const TopoDS_Shape shape = XCAFDoc_ShapeTool::GetShape(label);
                int number = 1;
                if (step::countBodies(shape) > 1) addBodies(label, shape, number);
                return;
            }
            for (const TDF_Label& component : components)
            {
                TDF_Label original;
                if (!XCAFDoc_ShapeTool::GetReferredShape(component, original)) continue;
                std::string name = step::nameOf(original);
                if (name.empty()) name = step::nameOf(component);
                addPart(original, std::move(name));
            }
        }

        void addBodies(const TDF_Label& label, const TopoDS_Shape& shape, int& number)
        {
            if (shape.ShapeType() == TopAbs_SOLID)
            {
                const std::string name = "Body " + std::to_string(number++);
                if (hasFaces(shape)) parts.push_back({ name, m_parent, label, shape });
                return;
            }
            for (TopoDS_Iterator child(shape); child.More(); child.Next()) addBodies(label, child.Value(), number);
        }

        int m_parent = -1;
    };

    // What is next to the bodies of a part. Null if there is nothing.
    TopoDS_Shape looseFaces(const TopoDS_Shape& shape)
    {
        TopoDS_Compound loose;
        BRep_Builder builder;
        builder.MakeCompound(loose);
        bool isEmpty = true;
        for (TopExp_Explorer faces(shape, TopAbs_FACE, TopAbs_SOLID); faces.More(); faces.Next())
        {
            builder.Add(loose, faces.Current());
            isEmpty = false;
        }
        return isEmpty ? TopoDS_Shape() : TopoDS_Shape(loose);
    }

    // A document with only this shape, and the colors it has in the part it comes from.
    Handle(TDocStd_Document) documentOf(const TopoDS_Shape& shape, const std::string& name, const TDF_Label& source)
    {
        XCAFPrs_IndexedDataMapOfShapeStyle styles;
        XCAFPrs::CollectStyleSettings(source, TopLoc_Location(), styles);
        const auto colorOf = [&](const TopoDS_Shape& colored) -> const XCAFPrs_Style*
            {
                const XCAFPrs_Style* style = styles.Seek(colored);
                return style && style->IsSetColorSurf() ? style : nullptr;
            };

        Handle(TDocStd_Document) document = new TDocStd_Document("BinXCAF");
        const auto shapes = XCAFDoc_DocumentTool::ShapeTool(document->Main());
        const auto colors = XCAFDoc_DocumentTool::ColorTool(document->Main());
        const TDF_Label label = shapes->AddShape(shape, Standard_False);
        TDataStd_Name::Set(label, TCollection_ExtendedString(name.c_str(), Standard_True));

        const XCAFPrs_Style* style = colorOf(shape);
        if (!style) style = colorOf(XCAFDoc_ShapeTool::GetShape(source));
        if (style) colors->SetColor(label, style->GetColorSurf(), XCAFDoc_ColorSurf);
        for (TopExp_Explorer faces(shape, TopAbs_FACE); faces.More(); faces.Next())
            if (const XCAFPrs_Style* faceStyle = colorOf(faces.Current()))
                colors->SetColor(shapes->AddSubShape(label, faces.Current()), faceStyle->GetColorSurf(), XCAFDoc_ColorSurf);
        return document;
    }

    bool write(STEPCAFControl_Writer& writer, const std::filesystem::path& file)
    {
        // The name of an extracted file is the hash of its contents, so nothing in it
        // may depend on when and where it was written.
        const auto model = writer.ChangeWriter().Model();
        APIHeaderSection_MakeHeader header(model);
        header.SetName(new TCollection_HAsciiString("Extracted by Pistachio"));
        header.SetTimeStamp(new TCollection_HAsciiString("2000-01-01T00:00:00"));
        // OpenCASCADE numbers these from the start of the program.
        int number = 0;
        for (int i = 1; i <= model->NbEntities(); ++i)
            if (const auto usage = Handle(StepRepr_NextAssemblyUsageOccurrence)::DownCast(model->Value(i)); !usage.IsNull())
                usage->SetId(new TCollection_HAsciiString(++number));
        return writer.Write(file.u8string().c_str()) == IFSelect_RetDone;
    }

}

std::string step::saveParts(const std::string& path, const domain::v1::Mesh& mesh,
    const std::vector<ports::StepPart>& wanted, const std::function<void(std::size_t)>& saved)
{
    const Document source = openDocument(path);
    if (!source.problem.empty()) return source.problem;
    const PartList list(source.roots);
    if (!list.isOf(mesh)) return "the parts in the STEP file are not the ones in the parts tree";

    for (size_t i = 0; i < wanted.size(); ++i)
    {
        const int number = wanted[i].part;
        PartList::Part part;
        if (number >= 0) part = list.parts.at(static_cast<size_t>(number));
        else if (source.roots.Length() == 1) part = { step::nameOf(source.roots.First()), -1, source.roots.First(), {} };
        else return "the file has no single part that holds everything";

        TopoDS_Shape shape = part.body;
        const bool hasBodies = number < 0 ? !mesh.parts.empty() : mesh.parts[static_cast<size_t>(number)].nested > 0;
        if (shape.IsNull() && hasBodies && !wanted[i].isWithNested)
        {
            shape = looseFaces(XCAFDoc_ShapeTool::GetShape(part.label));
            if (shape.IsNull()) return "a part is missing in the STEP file";
        }

        // Without its place in the assembly, because that belongs to the component.
        STEPCAFControl_Writer writer;
        const bool isTransferred = shape.IsNull() ? writer.Transfer(part.label)
            : writer.Transfer(documentOf(shape, part.name, part.label));
        if (!isTransferred) return "\"" + part.name + "\" can't be saved as a STEP file";
        if (!write(writer, wanted[i].file)) return "can't write to the folder, the disk may be full";
        saved(i);
    }
    return {};
}
