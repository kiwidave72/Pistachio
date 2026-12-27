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

#include <glm/glm.hpp>

#include <memory>
#include <string>
#include <vector>

namespace ports {

    // How far the nozzle moves, in mm.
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

        // What the slicer itself says about the print. Empty if it does not.
        std::string printTime;
        std::string filament;
    };

    // How far the middle of the outer wall lines of one slicer is from those
    // of the other, in mm. Measured in both directions.
    struct AbWallGap
    {
        // Longer distances count as this, for example when a wall is missing.
        static constexpr float k_longest = 2.0f;

        bool measured = false;       // false if neither has outer walls here
        float average = 0.0f;
        float biggest = 0.0f;
        glm::vec3 biggestAt{ 0.0f }; // on the build plate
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
        AbWallGap wallGap;           // only measured if both have the layer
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
        AbWallGap wallGap;           // over all layers that both have
    };

    struct AbTestRequest
    {
        std::string buildPlateId;

        // Where the files of the test go, as UTF-8. Created if needed, and
        // files of an earlier test in it are replaced.
        std::string folder;

        // G-code to use as B, as UTF-8. If empty, B is the plate sliced with
        // ports::IExternalSlicer.
        std::string gcodeFile;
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

        virtual bool running() const = 0;

        // The last test that finished, or null. Call it on the UI thread, and
        // don't keep the result after the plugin is unloaded.
        virtual std::shared_ptr<const AbTestResult> latest() const = 0;
    };

} // namespace ports
