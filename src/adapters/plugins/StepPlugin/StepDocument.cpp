#include "adapters/plugins/StepPlugin/StepDocument.h"

#include <STEPCAFControl_Reader.hxx>
#include <TDataStd_Name.hxx>
#include <TopExp_Explorer.hxx>
#include <XCAFDoc_DocumentTool.hxx>
#include <XCAFDoc_ShapeTool.hxx>
#include <gp_Trsf.hxx>

#include <filesystem>
#include <vector>

step::Document step::openDocument(const std::string& path)
{
    Document result;
    STEPCAFControl_Reader reader;
    reader.SetColorMode(Standard_True);
    reader.SetNameMode(Standard_True);
    reader.SetLayerMode(Standard_False);
    reader.SetPropsMode(Standard_False);
    // OpenCASCADE takes UTF-8.
    if (reader.ReadFile(std::filesystem::path(path).u8string().c_str()) != IFSelect_RetDone)
    {
        result.problem = "this is not a STEP file, or it is damaged";
        return result;
    }

    result.document = new TDocStd_Document("BinXCAF");
    if (!reader.Transfer(result.document))
    {
        result.problem = "there is no solid model in this STEP file";
        return result;
    }
    XCAFDoc_DocumentTool::ShapeTool(result.document->Main())->GetFreeShapes(result.roots);
    return result;
}

std::string step::nameOf(const TDF_Label& label)
{
    Handle(TDataStd_Name) attribute;
    if (!label.FindAttribute(TDataStd_Name::GetID(), attribute)) return {};

    const TCollection_ExtendedString& name = attribute->Get();
    std::vector<char> text(static_cast<size_t>(name.LengthOfCString()) + 1, '\0');
    Standard_PCharacter start = text.data();
    name.ToUTF8CString(start);
    return text.data();
}

glm::dmat4 step::toMatrix(const TopLoc_Location& place)
{
    const gp_Trsf transform = place.Transformation();
    glm::dmat4 matrix(1.0);
    for (int row = 1; row <= 3; ++row)
        for (int column = 1; column <= 4; ++column) matrix[column - 1][row - 1] = transform.Value(row, column);
    return matrix;
}

std::size_t step::countBodies(const TopoDS_Shape& shape)
{
    size_t count = 0;
    for (TopExp_Explorer bodies(shape, TopAbs_SOLID); bodies.More(); bodies.Next()) ++count;
    return count;
}
