#pragma once

// -----------------------------------------------------------------------
// IComponentResolver.h
//
// Finds how toolheads and the parts between them and a printer fit together,
// and where that puts them. Implemented by the pistachio_component_resolver
// plugin. Resolve it from core::ServiceRegistry at the point of use.
// See docs/Pistachio-Mating.md.
// -----------------------------------------------------------------------

#include <glm/glm.hpp>

#include <functional>
#include <string>
#include <vector>

namespace ports {

    // How sure we are that this is how the parts are meant to be joined. Says
    // nothing about how exactly they line up.
    enum class MateConfidence { Possible, Likely, Certain };

    // A part of a CAD file, by what every reader knows of it. They don't all number
    // the parts in the same way.
    struct PartInFile
    {
        std::string name;     // UTF-8
        std::string parent;   // the name of what it is in, or empty
        glm::dmat4 placement{ 1.0 };   // from its own coordinates to those of the file
    };

    // Two files that are joined, in the order from the printer to the toolhead.
    struct ComponentMate
    {
        std::string file;        // the one that is added, UTF-8
        std::string partOnFile;  // where it is joined
        std::string partBefore;  // and the part it is joined to
        std::string connector;   // what they have in common, in words for the user
        double gap = 0.0;        // mm, the most that is left between what should line up
        glm::dmat4 placement{ 1.0 };   // from the coordinates of the file to those of the printer's file

        std::vector<std::string> reasons;   // why we think so, in words for the user
        std::vector<std::string> doubts;
        // The part of the file that the one before takes the place of. Has a name only
        // if there is one.
        PartInFile leftOut;
    };

    // One way to get a toolhead on the printer.
    struct ComponentCombination
    {
        std::vector<ComponentMate> mates;   // the last one adds the toolhead
        MateConfidence confidence = MateConfidence::Possible;

        bool hasNozzle = false;
        // Its tip, in the coordinates of the printer's file. Without a nozzle in the
        // file, the lowest point of the hot end.
        glm::dvec3 nozzle{ 0.0 };
        std::vector<std::string> overlaps;  // parts that may be inside the printer's rail or frame
    };

    struct ComponentResolveResult
    {
        std::string problem;       // why it did not work at all, in words for the user
        std::string slot;          // the part of the printer that toolheads go on, UTF-8
        std::vector<std::string> replaced;   // what is on it now, and would come off
        std::vector<PartInFile> replacedParts;   // the same, with the screws
        double lowestNow = 0.0;    // mm, the lowest point of that

        std::vector<ComponentCombination> combinations;   // the best first
        std::vector<std::string> unfinished;   // files that fit, with no toolhead for them
        std::vector<std::string> unused;       // files for which nothing was found
        std::vector<std::string> printers;     // whole printers, which were left out
        std::vector<std::string> problems;     // files that could not be read
        bool isStopped = false;    // then the rest is empty
    };

    class IComponentResolver
    {
    public:
        virtual ~IComponentResolver() = default;

        // Finds all combinations of these files on the printer. The files are STEP
        // files, or ZIP files with a STEP file in them, in the system encoding. Takes
        // minutes the first time, because every file has to be read. After that, what
        // was found in them is on disk. Leaves out whole printers. Calls progress with the
        // file that it starts with and how much of the work is done, from 0 to 1, and
        // stops if that returns false. Can be called on any thread. Changes nothing.
        virtual ComponentResolveResult resolve(const std::string& printer, const std::vector<std::string>& files,
            const std::function<bool(const std::string&, double)>& progress) = 0;
    };

} // namespace ports
