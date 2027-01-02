#pragma once

// -----------------------------------------------------------------------
// IComponentResolver.h
//
// Finds how toolheads and the parts between them and a printer fit together,
// and where that puts them. Implemented by the pistachio_component_resolver
// plugin. Resolve it from core::ServiceRegistry at the point of use.
// See docs/Pistachio-Mating.md.
// -----------------------------------------------------------------------

#include "ports/BeamPlaces.h"

#include <glm/glm.hpp>

#include <functional>
#include <optional>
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
        // Parts of the file that are not needed here: what the one before takes the place
        // of, its own carriage and belts, the rail that the printer already has.
        std::vector<PartInFile> leftOut;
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

    // What to show of a file that has several versions of the same part in it, such as
    // one dock for each toolhead.
    struct ComponentVersion
    {
        std::string toolhead;   // the file of the toolhead that it is for, UTF-8, or empty for the one in the printer's file
        std::string name;       // in the file of the mod, or empty if none has the name of this toolhead
        std::vector<PartInFile> leftOut;
        BeamReach reach;
    };

    // A part, or a few of them, that changes the printer or a toolhead: another skirt,
    // another extruder mount, a top hat. Any number of them can be used together, as
    // long as they don't replace the same parts and don't have the same place.
    struct ComponentMod
    {
        std::string file;       // UTF-8
        std::string kind;       // such as "Skirts", in words for the user
        std::string part;       // of the file, that told where it goes
        std::string partBefore; // what that is like, or goes on
        std::string place;      // for those that go on a whole side of the frame, which one. Or empty
        std::string toolhead;   // the file of the toolhead that it is for, UTF-8, or empty for the printer
        bool isOnToolheadNow = false;   // for the toolhead in the printer's file, which others replace

        // From the coordinates of the file to those of the printer's or toolhead's
        // file. More than one if it is needed more than once.
        std::vector<glm::dmat4> placements;
        MateConfidence confidence = MateConfidence::Possible;
        std::vector<std::string> reasons;
        std::vector<std::string> doubts;

        std::vector<PartInFile> leftOut;    // of its own file, such as other sizes
        std::vector<PartInFile> replaced;   // of the printer or toolhead
        std::vector<PartInFile> moved;      // of the printer, which go somewhere else
        glm::dvec3 movedBy{ 0.0 };

        // Only for what is screwed to a beam. Then `placements` has the suggested place,
        // and `leftOut` is for the toolhead in the printer's file.
        std::optional<BeamSeat> seat;
        BeamPlacing placing;                     // suggested
        std::vector<ComponentVersion> versions;  // one for every toolhead
    };

    struct ComponentResolveResult
    {
        std::string problem;       // why it did not work at all, in words for the user
        std::string slot;          // the part of the printer that toolheads go on, UTF-8
        std::vector<std::string> replaced;   // what is on it now, and would come off
        std::vector<PartInFile> replacedParts;   // the same, with the screws
        double lowestNow = 0.0;    // mm, the lowest point of that

        std::vector<ComponentCombination> combinations;   // the best first
        std::vector<ComponentMod> mods;        // for the printer and the toolheads above, by their kind
        std::vector<FrameBeam> beams;          // of the printer, for mods that are screwed to one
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
