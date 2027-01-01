#include "adapters/plugins/PrusaSlicerPlugin/PrusaSlicer.h"

#include "adapters/plugins/PrusaSlicerPlugin/PlateStl.h"
#include "adapters/plugins/PrusaSlicerPlugin/PrusaSettings.h"
#include "adapters/process/ProcessRunner.h"
#include "ports/ProjectProfiles.h"

#include <chrono>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <utility>
#include <vector>

namespace fs = std::filesystem;

namespace {

    constexpr std::chrono::minutes k_timeout{ 15 };

    // Holds the files of one run, and removes them again.
    class RunFolder
    {
    public:
        explicit RunFolder(const fs::path& parent)
        {
            const auto now = std::chrono::system_clock::now().time_since_epoch().count();
            m_path = parent / ("run-" + std::to_string(now));
            fs::create_directories(m_path);
        }
        ~RunFolder()
        {
            std::error_code ignored;
            fs::remove_all(m_path, ignored);
        }
        RunFolder(const RunFolder&) = delete;
        RunFolder& operator=(const RunFolder&) = delete;

        fs::path file(const char* name) const { return m_path / name; }

    private:
        fs::path m_path;
    };

    // PrusaSlicer says at the end what went wrong.
    std::string endOfLog(const fs::path& file)
    {
        constexpr size_t longest = 1500;
        std::ifstream in(file, std::ios::binary);
        std::string log{ std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>() };
        if (log.size() > longest) log = "..." + log.substr(log.size() - longest);
        return log;
    }

    // Runs PrusaSlicer, which has to write the output file. Its exit code
    // alone is not enough: it can be 0 when nothing was written.
    void runPrusa(const fs::path& program, const std::vector<std::string>& arguments, const fs::path& output,
        const fs::path& log)
    {
        adapters::process::ProcessOptions options;
        options.logFile = log;
        options.timeout = k_timeout;
        const adapters::process::ProcessResult result = adapters::process::runProcess(program, arguments, options);
        if (!result.started) throw std::runtime_error("could not start " + program.u8string());

        std::string problem;
        std::error_code ignored;
        if (result.timedOut) problem = "it took too long and was stopped";
        else if (result.exitCode != 0) problem = "it stopped with code " + std::to_string(result.exitCode);
        else if (!fs::exists(output, ignored) || fs::file_size(output, ignored) == 0) problem = "it wrote no file";
        if (!problem.empty()) throw std::runtime_error(problem + "\n" + endOfLog(log));
    }

}

ports::ExternalSliceResult PrusaSlicer::slice(const domain::v1::WorkspaceStore& store, const std::string& buildPlateId,
    const std::string& gcodeFile, ports::ExternalSettings settings)
{
    ports::ExternalSliceResult result;
    try
    {
        // PrusaSlicer writes its binary format to any other name.
        const fs::path gcode = fs::u8path(gcodeFile);
        if (gcode.extension() != ".gcode") throw std::runtime_error("the G-code file name has to end in .gcode");

        const auto config = ports::settingsForPlate(m_config, store, buildPlateId);
        const std::string executable = prusa::executable(*config);
        if (executable.empty()) throw std::runtime_error("PrusaSlicer.exe is not set in the settings");
        const fs::path program = fs::u8path(executable);
        if (!fs::is_regular_file(program)) throw std::runtime_error("there is no file " + executable);

        const prusa::Presets presets = prusa::chosenPresets(*config);
        if (!presets.problem.empty()) throw std::runtime_error(presets.problem);

        // PrusaSlicer fills an empty data folder with its own presets. With a
        // folder of our own, the user's PrusaSlicer profiles are not used and
        // not changed.
        const fs::path work = fs::temp_directory_path() / "pistachio-prusaslicer";
        const fs::path data = work / "data";
        fs::create_directories(data);
        const RunFolder run(work);

        const fs::path stl = run.file("plate.stl");
        const std::string stlProblem = prusa::savePlateAsStl(store, m_cache, buildPlateId, stl);
        if (!stlProblem.empty()) throw std::runtime_error(stlProblem);

        std::vector<std::string> arguments = presets.arguments();
        arguments.insert(arguments.begin(), { "--datadir", data.u8string() });
        if (settings == ports::ExternalSettings::Matched)
            for (std::string& setting : prusa::matchedSettings(*config)) arguments.push_back(std::move(setting));

        std::vector<std::string> saveSettings = arguments;
        const fs::path newSettings = run.file("settings.json");
        saveSettings.insert(saveSettings.end(), { "--save", newSettings.u8string() });
        runPrusa(program, saveSettings, newSettings, run.file("log.txt"));

        const fs::path newGcode = run.file("plate.gcode");
        arguments.insert(arguments.end(),
            { "--dont-arrange", "--export-gcode", "--output", newGcode.u8string(), stl.u8string() });
        runPrusa(program, arguments, newGcode, run.file("log.txt"));

        // Only now, so that a failed run leaves the old files alone.
        fs::path settingsFile = gcode;
        settingsFile.replace_extension(".settings.json");
        fs::copy_file(newSettings, settingsFile, fs::copy_options::overwrite_existing);
        fs::copy_file(newGcode, gcode, fs::copy_options::overwrite_existing);
        result.settingsFile = settingsFile.u8string();
    }
    catch (const std::exception& e)
    {
        result.problem = std::string("PrusaSlicer could not slice the plate: ") + e.what();
    }
    printf("[PrusaSlicer] %s\n", result.problem.empty() ? "done" : result.problem.c_str());
    return result;
}
