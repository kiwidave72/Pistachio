// -----------------------------------------------------------------------
// pistachio_cli
//
// Runs Pistachio without a window: opens a workspace, and can arrange and
// slice one of its build plates. Uses pistachio_core and the service plugins
// only, so it must not use ImGui or OpenGL. This also proves that the
// business logic does not depend on the UI.
//
// Results go to stdout and errors to stderr. The log of the core and the
// plugins is hidden, or goes to stderr with --verbose.
// -----------------------------------------------------------------------

#include "adapters/loaders/StepArchive.h"
#include "rootstock/core/TaskProgressReporterConsole.h"
#include "core/Application.h"
#include "domain/ToolpathBinaryIO.h"
#include "domain/ToolpathSerialization.h"
#include "domain/WorkspaceStore.h"
#include "rootstock/core/EventSubscriptions.h"
#include "ports/IAbTestService.h"
#include "ports/IComponentResolver.h"
#include "ports/IExternalSlicer.h"
#include "ports/IPartFileCache.h"
#include "ports/ISliceService.h"
#include "ports/IStlLibrary.h"
#include "ports/IWorkspaceService.h"
#include "ports/ProjectProfiles.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif

namespace {

    constexpr const char* k_usage =
        "Usage: pistachio_cli <workspace.json> [options]\n"
        "       pistachio_cli --ab-models <STL folder> --ab <folder> [options]\n"
        "       pistachio_cli --resolve <printer.step> [--with <file or folder>]...\n"
        "\n"
        "Opens a workspace and lists its build plates. Run it from the Pistachio\n"
        "folder, because the settings and the build plate model are found there.\n"
        "\n"
        "  --plate <name>       Plate to work on, by name, label or id (default: the first)\n"
        "  --add <file>         Add this STL, STEP or 3MF file to the plate, which also arranges\n"
        "                       it. Can be given more than once\n"
        "  --extract            Save every part nested in the STEP and 3MF files on the plate\n"
        "                       as a file of its own in the file cache\n"
        "  --arrange            Arrange the plate. Parts that do not fit move to the other\n"
        "                       plates, or to new ones\n"
        "  --save <file>        Save the workspace, for example after arranging\n"
        "  --slice              Slice the plate, without the hidden parts. Fails if\n"
        "                       the plate itself is hidden\n"
        "  --toolpath <file>    Save the toolpath, as JSON if the name ends in .json,\n"
        "                       otherwise in Pistachio's binary format. Implies --slice\n"
        "  --prusa <file>       Slice the plate with PrusaSlicer too, and save its G-code.\n"
        "                       The name must end in .gcode\n"
        "  --ab <folder>        A/B test: slice the plate with Pistachio and with\n"
        "                       PrusaSlicer, compare them, and save the results there\n"
        "  --ab-gcode <file>    Compare with this G-code file from PrusaSlicer, instead\n"
        "                       of running PrusaSlicer. Needs --ab\n"
        "  --ab-models <dir>    A/B test every STL file in this folder and the folders in\n"
        "                       it, one at a time, instead of a workspace. Needs --ab\n"
        "  --ab-own-settings    Use PrusaSlicer's own profile for the A/B test. Without\n"
        "                       this it gets our layer height, line width, number of\n"
        "                       walls, infill and solid layers\n"
        "  --resolve <file>     Find every toolhead that fits on the printer in this STEP file,\n"
        "                       and the parts between them, instead of opening a workspace.\n"
        "                       ZIP files with a STEP file in them work too. The first time\n"
        "                       takes minutes, because every file has to be read\n"
        "  --with <path>        File or folder to find the toolheads and mods in, for --resolve.\n"
        "                       STL and 3MF files are only used from folders without a STEP\n"
        "                       file. Can be given more than once (default: the folders of\n"
        "                       the library)\n"
        "  --nozzle <mm>        Nozzle size to use instead of the one in the settings.\n"
        "                       The line width follows from it\n"
        "  --layer-height <mm>  Height of every layer, instead of the ones in the settings\n"
        "  --prusaslicer <exe>  PrusaSlicer.exe to use instead of the one in the settings\n"
        "  --library <folder>   Folder to find parts in, instead of the repositories and\n"
        "                       folders on the list of the app\n"
        "  --verbose            Show the log\n"
        "  --help               Show this text\n";

    struct Options
    {
        std::string workspace;
        std::string plate;
        std::string saveAs;
        std::string toolpath;
        std::string prusaGcode;
        std::string prusaSlicer;
        std::string abFolder;
        std::string abGcode;
        std::string abModels;
        bool abOwnSettings = false;
        float nozzle = 0.0f;        // 0 means from the settings
        float layerHeight = 0.0f;
        std::string library;
        std::vector<std::string> parts;   // files to add
        std::string resolvePrinter;
        std::vector<std::string> resolveWith;   // files and folders
        bool extract = false;
        bool arrange = false;
        bool slice = false;
        bool verbose = false;
        bool help = false;
    };

    struct UsageError : std::runtime_error
    {
        using std::runtime_error::runtime_error;
    };

    Options parseOptions(int argc, char** argv)
    {
        Options options;
        for (int i = 1; i < argc; ++i)
        {
            const std::string arg = argv[i];
            auto value = [&]() -> std::string
                {
                    if (i + 1 >= argc || !*argv[i + 1]) throw UsageError(arg + " needs a value");
                    return argv[++i];
                };
            auto millimetres = [&]() -> float
                {
                    const std::string text = value();
                    char* end = nullptr;
                    const float number = std::strtof(text.c_str(), &end);
                    if (*end || !(number > 0.0f && number < 10.0f)) throw UsageError(arg + " can't be " + text);
                    return number;
                };

            if (arg == "--plate") options.plate = value();
            else if (arg == "--add") options.parts.push_back(value());
            else if (arg == "--extract") options.extract = true;
            else if (arg == "--arrange") options.arrange = true;
            else if (arg == "--save") options.saveAs = value();
            else if (arg == "--slice") options.slice = true;
            else if (arg == "--toolpath") { options.toolpath = value(); options.slice = true; }
            else if (arg == "--prusa") options.prusaGcode = value();
            else if (arg == "--ab") options.abFolder = value();
            else if (arg == "--ab-gcode") options.abGcode = value();
            else if (arg == "--ab-models") options.abModels = value();
            else if (arg == "--ab-own-settings") options.abOwnSettings = true;
            else if (arg == "--resolve") options.resolvePrinter = value();
            else if (arg == "--with") options.resolveWith.push_back(value());
            else if (arg == "--nozzle") options.nozzle = millimetres();
            else if (arg == "--layer-height") options.layerHeight = millimetres();
            else if (arg == "--prusaslicer") options.prusaSlicer = value();
            else if (arg == "--library") options.library = value();
            else if (arg == "--verbose") options.verbose = true;
            else if (arg == "--help") options.help = true;
            else if (arg.rfind("--", 0) == 0) throw UsageError("unknown option " + arg);
            else if (options.workspace.empty()) options.workspace = arg;
            else throw UsageError("more than one workspace given");
        }
        if (options.workspace.empty() && options.abModels.empty() && options.resolvePrinter.empty() && !options.help) throw UsageError("no workspace given");
        if (!options.abGcode.empty() && options.abFolder.empty()) throw UsageError("--ab-gcode needs --ab");
        if (!options.abModels.empty())
        {
            if (options.abFolder.empty()) throw UsageError("--ab-models needs --ab");
            if (!options.workspace.empty() || !options.plate.empty() || !options.abGcode.empty() || options.arrange || options.extract
                || options.slice || !options.saveAs.empty() || !options.prusaGcode.empty())
                throw UsageError("--ab-models does not work with a workspace or what is done to one");
        }
        if (!options.resolveWith.empty() && options.resolvePrinter.empty()) throw UsageError("--with needs --resolve");
        if (!options.resolvePrinter.empty()
            && (!options.workspace.empty() || !options.plate.empty() || !options.parts.empty() || options.arrange || options.extract
                || options.slice || !options.saveAs.empty() || !options.prusaGcode.empty() || !options.abFolder.empty()))
            throw UsageError("--resolve does not work with a workspace or what is done to one");
        return options;
    }

    // Everything in the process logs to stdout. Keeps the real stdout for our
    // results, and sends the log to stderr or nowhere.
    FILE* takeOverStdout(bool verbose)
    {
        fflush(stdout);
#ifdef _WIN32
        FILE* results = _fdopen(_dup(_fileno(stdout)), "w");
        if (verbose) _dup2(_fileno(stderr), _fileno(stdout));
        else (void)freopen("NUL", "w", stdout);
#else
        FILE* results = fdopen(dup(fileno(stdout)), "w");
        if (verbose) dup2(fileno(stderr), fileno(stdout));
        else (void)!freopen("/dev/null", "w", stdout);
#endif
        if (!results) throw std::runtime_error("could not open stdout");
        return results;
    }

    template<typename T>
    T& require(core::ServiceRegistry& services, const char* name)
    {
        T* service = services.resolve<T>();
        if (!service) throw std::runtime_error(std::string("no ") + name + ", is its plugin in the services folder?");
        return *service;
    }

    // Waits for all background tasks, and runs their completion callbacks on
    // this thread, as the UI does every frame.
    void finishTasks(TaskRunner& tasks, ports::ITaskProgressReporter& reporter)
    {
        while (tasks.anyRunning())
        {
            reporter.display();
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
        tasks.waitAll();
        reporter.display();
    }

    // Lists the plates, and returns the one to work on.
    domain::v1::BuildPlate& selectPlate(const domain::v1::WorkspaceStore& store, const std::string& wanted, FILE* out)
    {
        domain::v1::BuildPlate* selected = nullptr;
        store.read([&](const domain::v1::Workspace& ws)
            {
                for (const auto* project : ws.projects)
                {
                    if (!project) continue;
                    fprintf(out, "%s\n", project->name.c_str());
                    for (auto* plate : project->buildPlates)
                    {
                        if (!plate) continue;
                        fprintf(out, "  %s (%s): %zu part(s)%s\n", plate->name.c_str(), plate->label.c_str(),
                            plate->modelInstances.size(), plate->visible ? "" : ", hidden");
                        if (!selected && (wanted.empty() || plate->Id == wanted
                            || plate->name == wanted || plate->label == wanted))
                            selected = plate;
                    }
                }
            });
        if (!selected)
            throw std::runtime_error(wanted.empty() ? "the workspace has no build plates" : "no build plate " + wanted);
        return *selected;
    }

    void checkParts(const domain::v1::BuildPlate& plate, domain::v1::ModelCache& cache)
    {
        if (plate.modelInstances.empty()) throw std::runtime_error("there are no parts on " + plate.name);

        std::string missing;
        for (const auto& part : plate.modelInstances)
        {
            if (!part->visible) continue;
            const auto model = cache.getModel(part->modelHash);
            if (!model || !model->mesh) missing += "\n  " + part->name;
        }
        if (!missing.empty())
            throw std::runtime_error("these parts are not in the STL library:" + missing);
    }

    void checkSizes(const ports::ArrangeResult& arranged)
    {
        if (arranged.tooBig.empty()) return;

        std::string names;
        for (const std::string& name : arranged.tooBig) names += "\n  " + name;
        throw std::runtime_error("these parts are bigger than the build plate:" + names);
    }

    void addParts(ports::IWorkspaceService& workspaces, domain::v1::WorkspaceStore& store,
        const std::string& buildPlateId, const std::vector<std::string>& files, FILE* out)
    {
        std::string problems;
        for (const auto& file : workspaces.readParts(files)) problems += "\n  " + file.path + ": " + file.problem;
        if (!problems.empty()) throw std::runtime_error("could not add:" + problems);

        checkSizes(workspaces.addParts(store, buildPlateId, files));
        for (const std::string& file : files) fprintf(out, "Added %s\n", file.c_str());
    }

    void extractParts(ports::IPartFileCache& partFiles, const domain::v1::ModelCache& cache,
        const domain::v1::BuildPlate& plate, FILE* out)
    {
        std::set<std::string> done;   // several parts can be of the same file
        for (const auto& part : plate.modelInstances)
        {
            const auto model = cache.getModel(part->modelHash);
            if (!model || !model->mesh || model->mesh->parts.empty() || !done.insert(part->modelHash).second) continue;

            const ports::ExtractResult result = partFiles.extract(part->modelHash,
                ports::IPartFileCache::k_wholeObject, ports::ExtractAs::SeparateFiles);
            if (!result.problem.empty()) throw std::runtime_error("can't extract the parts of " + part->name + ": " + result.problem);
            fprintf(out, "Extracted %d part(s) of %s to %d file(s) in %s, %d new\n", result.parts, part->name.c_str(),
                result.files, result.folder.c_str(), result.newFiles);
        }
        if (done.empty()) fprintf(out, "No STEP or 3MF file on %s has parts to extract\n", plate.name.c_str());
    }

    domain::v1::Toolpath slice(core::Application& app, ports::ITaskProgressReporter& reporter,
        const domain::v1::WorkspaceStore& store, const std::string& buildPlateId)
    {
        auto& services = app.services();

        ports::SliceResult result{ "slicing failed, use --verbose to see why", {} };
        const std::string problem = require<ports::ISliceService>(services, "slice service").start(store, buildPlateId,
            [&](ports::SliceResult finished) { result = std::move(finished); });
        if (!problem.empty()) throw std::runtime_error(problem);
        finishTasks(app.taskRunner(), reporter);
        if (!result.problem.empty()) throw std::runtime_error("can't slice: " + result.problem);
        return std::move(result.toolpath);
    }

    void printAbTest(const ports::AbTestResult& result, FILE* out)
    {
        const ports::AbSide& a = result.a;
        const ports::AbSide& b = result.b;
        auto text = [&](const char* label, const std::string& valueA, const std::string& valueB)
            {
                fprintf(out, "  %-24s %18s %18s\n", label, valueA.c_str(), valueB.c_str());
            };
        auto number = [&](const char* label, double valueA, double valueB, int decimals, const char* unit)
            {
                char texts[2][32];
                snprintf(texts[0], sizeof(texts[0]), "%.*f%s", decimals, valueA, unit);
                snprintf(texts[1], sizeof(texts[1]), "%.*f%s", decimals, valueB, unit);
                text(label, texts[0], texts[1]);
            };
        auto length = [&](const char* label, double ports::AbLengths::* part)
            {
                if (a.lengths.*part > 0.0 || b.lengths.*part > 0.0)
                    number(label, a.lengths.*part / 1000.0, b.lengths.*part / 1000.0, 2, " m");
            };

        fprintf(out, "A/B test of %s\n", result.plateName.c_str());
        text("", a.name, b.name);
        number("Layers", a.layers, b.layers, 0, "");
        number("Height", a.height, b.height, 2, " mm");
        number("Outer wall line width", a.outerWallWidth, b.outerWallWidth, 3, " mm");
        length("Outer walls", &ports::AbLengths::outerWall);
        length("Inner walls", &ports::AbLengths::innerWall);
        length("Overhanging walls", &ports::AbLengths::overhangWall);
        length("Infill", &ports::AbLengths::infill);
        length("Solid layers", &ports::AbLengths::skin);
        length("Support", &ports::AbLengths::support);
        length("Skirt and brim", &ports::AbLengths::skirt);
        length("Other", &ports::AbLengths::other);
        length("Travel", &ports::AbLengths::travel);
        auto speed = [&](const char* label, double ports::AbLengths::* part)
            {
                const auto average = [&](const ports::AbSide& side)
                    {
                        return side.printSeconds.*part > 0.0 ? side.lengths.*part / (side.printSeconds.*part) : 0.0;
                    };
                if (average(a) > 0.0 || average(b) > 0.0) number(label, average(a), average(b), 1, " mm/s");
            };
        speed("Outer wall speed", &ports::AbLengths::outerWall);
        speed("Inner wall speed", &ports::AbLengths::innerWall);
        speed("Infill speed", &ports::AbLengths::infill);
        speed("Solid layer speed", &ports::AbLengths::skin);
        const auto pushed = [](const ports::AbSide& side)
            {
                const ports::AbLengths& p = side.pushed;
                return p.outerWall + p.innerWall + p.overhangWall + p.infill + p.skin + p.support + p.skirt + p.other;
            };
        number("Filament in the lines", pushed(a), pushed(b), 1, " mm");
        if (b.seconds > 0.0) number("Time to slice", a.seconds, b.seconds, 1, " s");
        if (!b.printTime.empty()) text("Print time", "-", b.printTime);
        if (!b.filament.empty()) text("Filament, all", "-", b.filament);

        fprintf(out, "Layers only in %s: %d, only in %s: %d\n", a.name.c_str(), result.layersOnlyInA,
            b.name.c_str(), result.layersOnlyInB);
        fprintf(out, "Layers with a different number of outlines or holes: %d\n", result.layersWithOtherLoops);
        auto gap = [&](const char* label, const ports::AbWallGap& walls)
            {
                if (!walls.measured) return;
                fprintf(out, "%-12s %5.1f %% the same, %.3f mm apart on average, up to %.3f mm%s at X %.1f, Y %.1f, Z %.2f\n",
                    label, walls.same * 100.0f, walls.average, walls.biggest,
                    walls.biggest >= ports::AbWallGap::k_longest ? " or more" : "",
                    walls.biggestAt.x, walls.biggestAt.y, walls.biggestAt.z);
            };
        gap("Outlines:", result.gaps.outlines);
        gap("Holes:", result.gaps.holes);
        gap("Inner walls:", result.gaps.innerWalls);
        gap("Solid:", result.gaps.solid);
        fprintf(out, "Saved the results in %s\n", result.folder.c_str());
    }

    // The files with one of these extensions, in alphabetical order.
    std::vector<std::filesystem::path> filesIn(const std::filesystem::path& folder, const std::set<std::string>& extensions)
    {
        std::vector<std::filesystem::path> files;
        for (const auto& entry : std::filesystem::recursive_directory_iterator(folder))
        {
            std::string extension = entry.path().extension().string();
            for (char& c : extension) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            if (entry.is_regular_file() && extensions.count(extension)) files.push_back(entry.path());
        }
        std::sort(files.begin(), files.end());
        return files;
    }

    // As UTF-8.
    std::vector<std::string> stlFilesIn(const std::filesystem::path& folder)
    {
        std::vector<std::string> files;
        for (const auto& file : filesIn(folder, { ".stl" })) files.push_back(file.u8string());
        return files;
    }

    void printModel(const ports::AbModelResult& model, FILE* out)
    {
        const ports::AbTestResult& test = model.test;
        if (!test.problem.empty())
        {
            fprintf(out, "%-40.40s FAILED: %s\n", model.model.c_str(), test.problem.c_str());
            return;
        }
        auto same = [](const ports::AbWallGap& gap)
            {
                char text[16] = "-";
                if (gap.measured) snprintf(text, sizeof(text), "%.1f %%", gap.same * 100.0f);
                return std::string(text);
            };
        fprintf(out, "%-40.40s %6d %6d %7d %9s %9s %9s %9s\n", model.model.c_str(), test.a.layers, test.b.layers,
            test.layersWithOtherLoops, same(test.gaps.outlines).c_str(), same(test.gaps.holes).c_str(),
            same(test.gaps.innerWalls).c_str(), same(test.gaps.solid).c_str());
    }

    void testModels(core::Application& app, const Options& options, ports::ExternalSettings settings, FILE* out)
    {
        auto& services = app.services();
        auto& tests = require<ports::IAbTestService>(services, "A/B test service");
        auto& reporter = require<ports::ITaskProgressReporter>(services, "progress reporter");

        fprintf(out, "%-40s %6s %6s %7s %9s %9s %9s %9s\n", "", "Layers", "Layers", "Layers", "Outlines", "Holes",
            "Inner", "Solid");
        fprintf(out, "%-40s %6s %6s %7s %9s %9s %9s %9s\n", "Model", "ours", "theirs", "differ", "the same", "the same",
            "the same", "the same");
        ports::EventSubscriptions subscriptions;
        subscriptions.add(require<ports::IEventBus>(services, "event bus"), "abtest.finished", [&](const std::string&)
            {
                printModel(tests.models().back(), out);
                fflush(out);
            });

        const std::string problem = tests.startModels({ stlFilesIn(options.abModels),
            std::filesystem::path(options.abFolder).u8string(), settings });
        if (!problem.empty()) throw std::runtime_error(problem);
        while (tests.running()) finishTasks(app.taskRunner(), reporter);
        fprintf(out, "Saved the results in %s\n", options.abFolder.c_str());

        const auto& models = tests.models();
        const auto failed = std::count_if(models.begin(), models.end(),
            [](const ports::AbModelResult& model) { return !model.test.problem.empty(); });
        if (failed > 0) throw std::runtime_error(std::to_string(failed) + " model(s) could not be tested");
    }

    void printCombination(const ports::ComponentCombination& combination, int number, double lowestNow, FILE* out)
    {
        static const char* const k_confidence[] = { "possible", "likely", "certain" };
        const auto nameOf = [](const std::string& file) { return std::filesystem::u8path(file).filename().u8string(); };

        std::string title;
        for (auto mate = combination.mates.rbegin(); mate != combination.mates.rend(); ++mate)
            title += (title.empty() ? "" : " on ") + nameOf(mate->file);
        fprintf(out, "\n%d. %s (%s)\n", number, title.c_str(), k_confidence[static_cast<int>(combination.confidence)]);
        for (const auto& mate : combination.mates)
        {
            fprintf(out, "   %s: %s on %s\n", nameOf(mate.file).c_str(), mate.partOnFile.c_str(), mate.partBefore.c_str());
            fprintf(out, "     %s, %.2f mm apart\n", mate.connector.c_str(), mate.gap);
            for (const auto& reason : mate.reasons) fprintf(out, "     + %s\n", reason.c_str());
            for (const auto& doubt : mate.doubts) fprintf(out, "     ? %s\n", doubt.c_str());
            std::string leftOut;
            for (size_t part = 0; part < mate.leftOut.size() && part < 5; ++part) leftOut += (part ? ", " : "") + mate.leftOut[part].name;
            if (mate.leftOut.size() > 5) leftOut += " and " + std::to_string(mate.leftOut.size() - 5) + " more";
            if (!leftOut.empty()) fprintf(out, "     leave out: %s\n", leftOut.c_str());
            const glm::dmat4& p = mate.placement;
            fprintf(out, "     moved to %.3f, %.3f, %.3f, axes (%.3f %.3f %.3f) (%.3f %.3f %.3f) (%.3f %.3f %.3f)\n", p[3].x, p[3].y, p[3].z,
                p[0].x, p[0].y, p[0].z, p[1].x, p[1].y, p[1].z, p[2].x, p[2].y, p[2].z);
        }
        fprintf(out, "   %s at %.2f, %.2f, %.2f, which is %.2f mm %s than the lowest point now\n", combination.hasNozzle ? "nozzle" : "hot end",
            combination.nozzle.x, combination.nozzle.y, combination.nozzle.z, std::abs(combination.nozzle.z - lowestNow),
            combination.nozzle.z < lowestNow ? "lower" : "higher");
        if (combination.overlaps.empty()) return;
        fprintf(out, "   may be inside the rail or the frame:");
        for (size_t i = 0; i < combination.overlaps.size(); ++i) fprintf(out, "%s %s", i ? "," : "", combination.overlaps[i].c_str());
        fprintf(out, "\n");
    }

    void printMod(const ports::ComponentMod& mod, const std::vector<ports::FrameBeam>& beams, FILE* out)
    {
        static const char* const k_confidence[] = { "possible", "likely", "certain" };
        const auto nameOf = [](const std::string& file) { return std::filesystem::u8path(file).filename().u8string(); };
        fprintf(out, "\n%s: %s, %s (%s)\n", mod.kind.c_str(), nameOf(mod.file).c_str(), mod.part.c_str(), k_confidence[static_cast<int>(mod.confidence)]);
        fprintf(out, "   %s %s of %s\n", mod.replaced.empty() ? "on" : "in place of", mod.partBefore.c_str(),
            mod.toolhead.empty() ? "the printer" : nameOf(mod.toolhead).c_str());
        if (mod.seat)
        {
            const auto& beam = beams[mod.placing.beam];
            fprintf(out, "     suggested: %s, %s, at most %d next to each other\n", beam.name.c_str(), ports::sideName(beam, mod.placing.side),
                ports::mostOnBeam(beam, mod.versions.front().reach));
        }
        for (const auto& reason : mod.reasons) fprintf(out, "     + %s\n", reason.c_str());
        for (const auto& doubt : mod.doubts) fprintf(out, "     ? %s\n", doubt.c_str());
        for (const glm::dmat4& p : mod.placements)
            fprintf(out, "     moved to %.3f, %.3f, %.3f, axes (%.3f %.3f %.3f) (%.3f %.3f %.3f) (%.3f %.3f %.3f)\n", p[3].x, p[3].y, p[3].z,
                p[0].x, p[0].y, p[0].z, p[1].x, p[1].y, p[1].z, p[2].x, p[2].y, p[2].z);
    }

    void resolveComponents(core::Application& app, const Options& options, FILE* out)
    {
        auto& services = app.services();
        auto& resolver = require<ports::IComponentResolver>(services, "component resolver");

        std::vector<std::filesystem::path> places(options.resolveWith.begin(), options.resolveWith.end());
        if (places.empty())
        {
            auto& library = require<ports::IStlLibrary>(services, "STL library");
            library.scan();
            finishTasks(app.taskRunner(), require<ports::ITaskProgressReporter>(services, "progress reporter"));
            for (const auto& folder : library.folders()) places.push_back(std::filesystem::u8path(folder.folderLocation));
            if (places.empty()) throw std::runtime_error("there are no folders in the library, use --with");
        }
        std::vector<std::string> files;
        for (const auto& place : places)
        {
            if (!std::filesystem::exists(place)) throw std::runtime_error("there is no " + place.string());
            if (!std::filesystem::is_directory(place)) files.push_back(place.string());
            else
                for (const auto& file : adapters::findComponentFiles(place))
                    if (!std::filesystem::equivalent(file, options.resolvePrinter)) files.push_back(file.string());
        }

        const ports::ComponentResolveResult result = resolver.resolve(options.resolvePrinter, files,
            [](const std::string& file, double done) { fprintf(stderr, "%3.0f%% %s\n", done * 100.0, file.c_str()); return true; });
        if (!result.problem.empty()) throw std::runtime_error(result.problem);

        const auto list = [&](const char* title, const std::vector<std::string>& lines)
            {
                if (!lines.empty()) fprintf(out, "\n%s\n", title);
                for (const auto& line : lines) fprintf(out, "  %s\n", line.c_str());
            };
        fprintf(out, "Toolheads go on the %s\n", result.slot.c_str());
        list("These parts are there now, and come off:", result.replaced);
        fprintf(out, "\n%zu combination(s)\n", result.combinations.size());
        for (size_t i = 0; i < result.combinations.size(); ++i)
            printCombination(result.combinations[i], static_cast<int>(i) + 1, result.lowestNow, out);
        fprintf(out, "\n%zu mod(s)\n", result.mods.size());
        for (const auto& mod : result.mods) printMod(mod, result.beams, out);
        list("Fits on the printer, but no toolhead was found for it:", result.unfinished);
        list("Don't know where these go:", result.unused);
        list("Left out, because they are whole printers:", result.printers);
        list("Could not be read:", result.problems);
    }

    // What the command line says instead of the project's profile, for this run.
    void changeProfile(ports::IConfigPort& config, const Options& options)
    {
        if (options.nozzle > 0.0f) config.setForThisRun(ports::k_toolheadSettings, "nozzle.size", options.nozzle);
        if (options.layerHeight > 0.0f)
        {
            config.setForThisRun("slicer.Settings", "slicer.layerHeight", options.layerHeight);
            config.setForThisRun("slicer.Settings", "slicer.firstLayerHeight", options.layerHeight);
        }
    }

    // The profile in use, which is the one of the plate's project.
    void printProfile(const ports::IConfigPort& config, const nlohmann::json& overrides, FILE* out)
    {
        const auto name = [&](const char* type, const std::string& id)
            {
                for (const auto& profile : config.listProfiles(type))
                    if (profile.id == id) return profile.name;
                return id;
            };
        const domain::v1::ProjectProfile used = ports::usedProfile(config);
        const std::vector<std::string> filaments = config.profilesInUse(ports::k_filamentProfile);
        fprintf(out, "Profile: printer %s", name(ports::k_printerProfile, used.printer).c_str());
        for (size_t place = 0; place < used.toolheads.size(); ++place)
            fprintf(out, ", T%zu %s with %s", place, name(ports::k_toolheadProfile, used.toolheads[place]).c_str(),
                name(ports::k_filamentProfile, filaments[place]).c_str());
        fprintf(out, ", print %s\n", name(ports::k_printProfile, used.print).c_str());
        for (const auto& [ns, settings] : overrides.items())
            for (const auto& [key, value] : settings.items())
                fprintf(out, "Changed for this project: %s %s = %s\n", ns.c_str(), key.c_str(), value.dump().c_str());
    }

    void run(core::Application& app, const Options& options, FILE* out)
    {
        auto& services = app.services();
        auto& reporter = require<ports::ITaskProgressReporter>(services, "progress reporter");
        auto& cache = require<domain::v1::ModelCache>(services, "model cache");
        auto& store = require<domain::v1::WorkspaceStore>(services, "workspace store");
        auto& library = require<ports::IStlLibrary>(services, "STL library");
        auto& workspaces = require<ports::IWorkspaceService>(services, "workspace service");

        // Workspaces find their parts in the library.
        if (!options.library.empty()) library.useOnly(std::filesystem::path(options.library).u8string());
        if (!options.prusaSlicer.empty())
            app.config().set("slicer.prusa", "executable", std::filesystem::path(options.prusaSlicer).u8string());
        const ports::ExternalSettings abSettings =
            options.abOwnSettings ? ports::ExternalSettings::Own : ports::ExternalSettings::Matched;
        if (!options.resolvePrinter.empty())
        {
            resolveComponents(app, options, out);
            return;
        }
        if (!options.abModels.empty())
        {
            changeProfile(app.config(), options);
            testModels(app, options, abSettings, out);
            return;
        }

        library.scan();
        finishTasks(app.taskRunner(), reporter);
        if (library.status().failed)
            throw std::runtime_error(options.library.empty()
                ? std::string("could not scan the folders in pistachio.library.json") : "could not scan the folder " + options.library);
        fprintf(out, "STL library: %d file(s)\n", library.status().fileCount);
        for (const auto& folder : library.folders())
            fprintf(out, "  %d in %s\n", folder.totalAssetCount(), folder.folderLocation.c_str());

        if (!workspaces.load(store, options.workspace))
            throw std::runtime_error("could not open the workspace " + options.workspace);

        const domain::v1::BuildPlate& plate = selectPlate(store, options.plate, out);
        const domain::v1::ProjectProfile profile = ports::profileOfPlate(store, plate.Id);
        ports::useProfile(app.config(), profile);
        printProfile(app.config(), profile.overrides, out);
        changeProfile(app.config(), options);

        const bool slicing = options.slice || !options.prusaGcode.empty() || !options.abFolder.empty();
        if (slicing)
        {
            const auto missing = ports::missingProfiles(app.config(), profile);
            if (!missing.empty())
                throw std::runtime_error("the project uses the profile \"" + missing.front() + "\", which is not in the settings");
        }
        if (!options.parts.empty()) addParts(workspaces, store, plate.Id, options.parts, out);
        if (options.arrange || options.extract || slicing) checkParts(plate, cache);
        if (options.extract)
            extractParts(require<ports::IPartFileCache>(services, "file cache for parts"), cache, plate, out);

        // Before arranging and saving, which would be for nothing.
        if (options.slice)
        {
            const std::string problem = require<ports::ISliceService>(services, "slice service").whyNot(store, plate.Id);
            if (!problem.empty()) throw std::runtime_error(problem);
        }

        if (options.arrange)
        {
            if (!plate.buildPlateModel)
                throw std::runtime_error("could not load the build plate model, run this from the Pistachio folder");

            const ports::ArrangeResult arranged = workspaces.arrange(store, plate.Id);
            checkSizes(arranged);

            fprintf(out, "Arranged %s\n", plate.name.c_str());
            for (const auto& part : plate.modelInstances)
                fprintf(out, "  %s at %.1f, %.1f\n", part->name.c_str(),
                    part->transform.position.x, part->transform.position.y);

            if (arranged.movedToOtherPlates > 0)
            {
                fprintf(out, "%d part(s) did not fit and moved to other plates, %d plate(s) added. Now:\n",
                    arranged.movedToOtherPlates, arranged.platesAdded);
                selectPlate(store, plate.Id, out);
            }
        }

        if (!options.saveAs.empty())
        {
            if (!workspaces.save(store, options.saveAs))
                throw std::runtime_error("could not save " + options.saveAs);
            fprintf(out, "Saved %s\n", options.saveAs.c_str());
        }

        if (options.slice)
        {
            const auto start = std::chrono::steady_clock::now();
            const domain::v1::Toolpath toolpath = slice(app, reporter, store, plate.Id);
            const std::chrono::duration<double> seconds = std::chrono::steady_clock::now() - start;

            size_t segments = 0;
            double filament = 0.0, minutes = 0.0;
            for (const auto& layer : toolpath.layers)
            {
                segments += layer.segments.size();
                for (const auto& segment : layer.segments) filament += segment.extrusionDelta;
                minutes += layer.conditions.printSeconds / 60.0;
            }
            if (segments == 0) throw std::runtime_error("slicing gave an empty toolpath");
            fprintf(out, "Sliced %s in %.1f s: %d layers, %zu segments\n", plate.name.c_str(), seconds.count(),
                toolpath.layerCount(), segments);
            fprintf(out, "Needs %.2f m of filament, and %.1f min without travel and speeding up\n", filament / 1000.0, minutes);

            if (!options.toolpath.empty())
            {
                const bool json = std::filesystem::path(options.toolpath).extension() == ".json";
                const bool saved = json ? domain::v1::saveToolpathToFile(toolpath, options.toolpath)
                    : domain::v1::saveToolpathBinary(toolpath, options.toolpath);
                if (!saved) throw std::runtime_error("could not save " + options.toolpath);
                fprintf(out, "Saved %s\n", options.toolpath.c_str());
            }
        }

        if (!options.prusaGcode.empty())
        {
            auto& prusa = require<ports::IExternalSlicer>(services, "external slicer");
            const auto start = std::chrono::steady_clock::now();
            const std::string gcodeFile = std::filesystem::path(options.prusaGcode).u8string();
            const ports::ExternalSliceResult result = prusa.slice(store, plate.Id, gcodeFile, ports::ExternalSettings::Own);
            if (!result.problem.empty()) throw std::runtime_error(result.problem);
            const std::chrono::duration<double> seconds = std::chrono::steady_clock::now() - start;
            fprintf(out, "Sliced %s with %s in %.1f s\nSaved %s\nSaved %s\n", plate.name.c_str(),
                prusa.name().c_str(), seconds.count(), gcodeFile.c_str(), result.settingsFile.c_str());
        }

        if (!options.abFolder.empty())
        {
            auto& tests = require<ports::IAbTestService>(services, "A/B test service");
            const std::string problem = tests.start(store, { plate.Id, std::filesystem::path(options.abFolder).u8string(),
                abSettings, std::filesystem::path(options.abGcode).u8string() });
            if (!problem.empty()) throw std::runtime_error(problem);
            // Its first tasks start new ones when they are done.
            while (tests.running()) finishTasks(app.taskRunner(), reporter);

            const auto result = tests.latest();
            if (!result->problem.empty()) throw std::runtime_error(result->problem);
            printAbTest(*result, out);
        }
    }

}

int main(int argc, char** argv)
{
    Options options;
    try
    {
        options = parseOptions(argc, argv);
    }
    catch (const UsageError& e)
    {
        fprintf(stderr, "Error: %s\n\n%s", e.what(), k_usage);
        return 2;
    }
    if (options.help)
    {
        printf("%s", k_usage);
        return 0;
    }

    int exitCode = 0;
    try
    {
        FILE* out = takeOverStdout(options.verbose);

        core::Application app;
        try
        {
            app.attachTaskProgressReporter(
                std::make_unique<adapters::console::TaskProgressReporterConsole>(app.taskRunner()));
            if (!app.initialize()) throw std::runtime_error(app.getStatus());
            run(app, options, out);
        }
        catch (const std::exception& e)
        {
            fflush(out);
            fprintf(stderr, "Error: %s\n", e.what());
            exitCode = 1;
        }

        app.shutdown();
        fclose(out);
    }
    catch (const std::exception& e)
    {
        fprintf(stderr, "Error: %s\n", e.what());
        exitCode = 1;
    }
    return exitCode;
}
