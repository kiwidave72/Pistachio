#pragma once

// -----------------------------------------------------------------------
// IAbTestService.h
//
// Slices the same build plate with Pistachio's own engine (A) and with
// another slicer (B), and compares the two toolpaths. The app and the command
// line both use it, so it draws nothing.
//
// Implemented by the pistachio_abtest plugin.
// Resolve it from core::ServiceRegistry at the point of use.
// -----------------------------------------------------------------------

#include "domain/Toolpath.h"
#include "domain/WorkspaceStore.h"
#include "ports/IExternalSlicer.h"

#include <glm/glm.hpp>

#include <memory>
#include <string>
#include <vector>

namespace ports {

    // One number for each kind of line, such as how far the nozzle moves for it
    // in mm.
    struct AbLengths
    {
        double outerWall = 0.0;
        double innerWall = 0.0;
        double overhangWall = 0.0;   // PrusaSlicer does not say if it is an outer or an inner wall
        double infill = 0.0;
        double skin = 0.0;           // solid infill, top and bottom layers
        double support = 0.0;
        double skirt = 0.0;          // and brim
        double other = 0.0;
        double travel = 0.0;         // without extruding
    };

    struct AbSide
    {
        std::string name;                                    // of the slicer
        std::shared_ptr<const domain::v1::Toolpath> toolpath;
        double seconds = 0.0;                                // to slice. 0 if it was not sliced in this test
        std::string file;                                    // the saved toolpath or G-code, as UTF-8
        std::string settingsFile;                            // every setting used. Empty if not known

        int layers = 0;                                      // that extrude something
        float height = 0.0f;                                 // of the top layer, mm
        float outerWallWidth = 0.0f;                         // average line width, mm
        AbLengths lengths;
        AbLengths printSeconds;                              // at the speed of each line, without speeding up and slowing down
        AbLengths pushed;                                    // mm of filament, without what the start G-code uses

        // What the slicer itself says about the print. Empty if it does not.
        std::string printTime;
        std::string filament;
    };

    // How far the middle of the wall lines of one slicer is from those of the
    // other, in mm. Measured in both directions.
    struct AbWallGap
    {
        // Longer distances count as this, for example when a wall is missing.
        static constexpr float k_longest = 2.0f;

        // Walls closer than this count as the same.
        static constexpr float k_same = 0.05f;

        // For solid layers, about one line. Their lines don't start at the
        // same place, so this only says if the same area is filled.
        static constexpr float k_sameArea = 0.5f;

        bool measured = false;       // false if neither has such walls here
        float average = 0.0f;
        float biggest = 0.0f;
        glm::vec3 biggestAt{ 0.0f }; // on the build plate
        float same = 0.0f;           // the part of the walls that is the same, 0 to 1
    };

    struct AbWallGaps
    {
        AbWallGap outlines;          // outer walls around the part
        AbWallGap holes;             // outer walls around holes
        AbWallGap innerWalls;        // of both
        AbWallGap solid;             // lines of solid layers, top and bottom included
    };

    // Closed loops of outer wall.
    struct AbLoops
    {
        int outlines = 0;
        int holes = 0;
    };

    // Layers are matched by height, so a slicer with a layer more or less does
    // not shift the rest.
    struct AbLayer
    {
        float z = 0.0f;
        int indexA = -1;             // into toolpath->layers. -1 if A has no layer at this height
        int indexB = -1;
        AbLengths a;
        AbLengths b;
        AbLoops loopsA;
        AbLoops loopsB;
        AbWallGaps gaps;             // only measured if both have the layer
    };

    struct AbTestResult
    {
        // Why the test did not work, in words for the user. Empty if it did.
        // Slicers that disagree are a result, not a problem.
        std::string problem;

        std::string plateName;
        std::string folder;          // with the files of this test, as UTF-8
        AbSide a;
        AbSide b;
        std::vector<AbLayer> layers; // from the bottom up
        int layersOnlyInA = 0;
        int layersOnlyInB = 0;
        int layersWithOtherLoops = 0; // that both have, but with a different number of outlines or holes
        AbWallGaps gaps;             // over all layers that both have
    };

    struct AbTestRequest
    {
        std::string buildPlateId;

        // Where the files of the test go, as UTF-8. Created if needed, and
        // files of an earlier test in it are replaced.
        std::string folder;

        // How the other slicer is set up.
        ExternalSettings settings = ExternalSettings::Matched;

        // G-code to use as B, as UTF-8. If empty, B is the plate sliced with
        // ports::IExternalSlicer.
        std::string gcodeFile;
    };

    // The same test for a number of models, each on a plate of its own.
    struct AbModelsRequest
    {
        std::vector<std::string> stlFiles;   // as UTF-8

        // As in AbTestRequest. Each model gets a folder in it.
        std::string folder;
        ExternalSettings settings = ExternalSettings::Matched;
    };

    struct AbModelResult
    {
        std::string model;                   // the name of its file, as UTF-8

        // Without the toolpaths, which would fill the memory. They are in the
        // files of the test.
        AbTestResult test;
    };

    class IAbTestService
    {
    public:
        virtual ~IAbTestService() = default;

        // Starts a test in the background. Returns why it can't start, or
        // nothing. The store has to stay alive until the test is finished.
        // When it is, latest() has the result and "abtest.finished" is
        // published, both on the UI thread. That is also so if it failed.
        virtual std::string start(const domain::v1::WorkspaceStore& store, const AbTestRequest& request) = 0;

        // Tests the models one after the other, away from the open workspace.
        // Returns why it can't start, or nothing. "abtest.finished" is
        // published for each model, and "abtest.models.finished" at the end. A
        // model that can't be tested does not stop the others.
        virtual std::string startModels(const AbModelsRequest& request) = 0;

        // For startModels(), until the last model is done.
        virtual bool running() const = 0;

        // The models tested so far by the last startModels().
        virtual const std::vector<AbModelResult>& models() const = 0;

        // The last test that finished, or null. Call it on the UI thread, and
        // don't keep the result after the plugin is unloaded.
        virtual std::shared_ptr<const AbTestResult> latest() const = 0;
    };

} // namespace ports
