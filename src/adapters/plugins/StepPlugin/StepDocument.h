#pragma once

// What StepReader and StepPartWriter both need from a STEP file.

#include <TDF_Label.hxx>
#include <TDF_LabelSequence.hxx>
#include <TDocStd_Document.hxx>
#include <TopLoc_Location.hxx>
#include <TopoDS_Shape.hxx>

#include <glm/glm.hpp>

#include <cstddef>
#include <string>

namespace step {

    struct Document
    {
        Handle(TDocStd_Document) document;   // the labels are only valid as long as this is there
        TDF_LabelSequence roots;             // what is in no other assembly
        std::string problem;                 // in words for the user, or empty
    };

    // With colors, names and assemblies. The path is in the system encoding.
    Document openDocument(const std::string& path);

    // UTF-8, or empty.
    std::string nameOf(const TDF_Label& label);

    glm::dmat4 toMatrix(const TopLoc_Location& place);

    std::size_t countBodies(const TopoDS_Shape& shape);

}
