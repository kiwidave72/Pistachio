#pragma once

#include "adapters/plugins/ApplicationPlugin/AssemblyFile.h"
#include "ports/IAssemblyService.h"
#include "ports/IRepositoryService.h"
#include "rootstock/core/IConfigPort.h"
#include "rootstock/core/ServiceRegistry.h"

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

class TaskRunner;
struct AssemblyFileRead;

// Reads the files and looks for combinations in the background, one thing at a
// time. Remembers the printer in the config.
class AssemblyService final : public ports::IAssemblyService
{
public:
    AssemblyService(ports::IRepositoryService& repositories, ports::IConfigPort& config, TaskRunner& taskRunner,
        const core::ServiceRegistry& services);
    ~AssemblyService() override;

    const ports::Assembly& assembly() const override { return m_assembly; }
    void start() override;
    void refreshLibrary() override;
    void openPrinter(const std::string& path) override;
    void openSaved(const std::string& path) override;
    bool save(const std::string& path) override;
    void setSourceIncluded(const std::string& id, bool isIncluded) override;
    void findToolheads() override;
    void stopFinding() override;
    void keep(int combination) override;
    bool isModAvailable(int mod) const override;
    void setModKept(int mod, bool isKept) override;
    void look(const std::optional<ports::AssemblyPick>& pick) override;
    const ports::Assembly* readForPicture(const ports::AssemblyPick& pick) override;
    bool isUnreadable(const ports::AssemblyPick& pick) const override;
    void setModPlacing(int mod, const ports::BeamPlacing& placing) override;
    const ports::ComponentVersion* modVersion(int mod) const override { return versionFor(mod, m_assembly.shown); }
    void setPartVisible(int file, int part, bool visible) override;
    std::string sourceName(const std::string& path) const override;

private:
    // What a worker thread and the main thread share.
    struct Job;
    using Work = ports::Assembly::Work;

    bool isBusy() const { return m_assembly.work != Work::None; }
    // Runs `work` in the background and then `finished` on the main thread, which can
    // start something else. Not while it is busy.
    void run(Work work, const std::string& label, std::function<void(Job&)> task, std::function<void()> finished);
    // Starts what was asked for while it was busy.
    void continueWithWanted();

    // The innermost repository or folder that this file is in, or null.
    const ports::RepositoryInfo* sourceOf(const std::string& path) const;
    std::set<std::string> excludedSources() const;   // ids, from the config

    void readPrinter();
    void readSaved();
    // Where a file of a saved assembly is now, or where it was.
    std::string locate(const assembly_file::CadFile& file, const std::filesystem::path& folder) const;
    void find();
    void findReplacedParts();   // of the printer, from Assembly::found
    // What to show, by the places in Assembly::found.
    struct Choice
    {
        int combination = ports::Assembly::k_asInFile;
        std::set<int> mods;
        bool operator==(const Choice& other) const { return combination == other.combination && mods == other.mods; }
    };
    Choice kept() const { return { m_assembly.kept, m_assembly.keptMods }; }
    // What is picked and what is looked at.
    Choice wanted() const;
    // Takes off what is in the same place.
    void putOn(int mod, Choice& choice) const;
    void dropWhatDoesNotGo(Choice& choice) const;
    std::vector<std::string> filesFor(const Choice& choice) const;
    std::vector<std::string> unreadFilesFor(const Choice& choice) const;
    static Choice choiceFor(const ports::AssemblyPick& pick);
    bool goesWith(int mod, int combination) const;
    const ports::ComponentVersion* versionFor(int mod, int combination) const;
    void pick(Choice choice);
    // Shows wanted(), now or as soon as its files are read.
    void showWanted();
    void readForChoice(const std::vector<std::string>& files);
    void readForPicture();
    void addRead(const std::map<std::string, AssemblyFileRead>& read);
    void put(const Choice& choice);
    std::vector<ports::AssemblyFile> assemble(const Choice& choice) const;
    void addMod(int mod, const Choice& choice, std::vector<ports::AssemblyFile>& files, std::map<int, glm::dvec3>& moved) const;
    // Of files that were not used for the longest time, once there are too many.
    void forgetMeshes();

    ports::IRepositoryService& m_repositories;
    ports::IConfigPort& m_config;
    TaskRunner& m_taskRunner;
    const core::ServiceRegistry& m_services;   // for the STEP reader and the resolver, which other plugins bring

    // Also has what the running job reports, which assembly() gives.
    ports::Assembly m_assembly;
    std::shared_ptr<Job> m_job;
    bool m_isStarted = false;

    // Asked for while it was busy with something else.
    std::string m_wantedPrinter;
    std::string m_wantedSaved;   // never both
    bool m_wantsLibrary = false;
    bool m_wantsToolheads = false;
    bool m_wantsChoice = false;              // to show wanted()
    std::vector<std::string> m_wantedForPicture;   // files
    std::optional<ports::AssemblyPick> m_looked;
    Choice m_lastKept;                       // the last one that was shown, without what was looked at

    // The files read for this printer, by their path.
    std::map<std::string, std::shared_ptr<domain::v1::Mesh>> m_meshes;
    std::map<std::string, std::string> m_hashes;   // also of files that were forgotten
    std::set<std::string> m_unreadable;
    std::map<std::string, uint64_t> m_lastUsed;
    uint64_t m_uses = 0;

    ports::Assembly m_picture;
    std::optional<std::pair<ports::AssemblyPick, int>> m_pictureOf;   // with Assembly::foundVersion
    // What the user has hidden or shown. Kept while other things are shown.
    struct ChangedPart
    {
        std::string file;
        int copy = 0;   // the same file can be in Assembly::files more than once
        int part = 0;

        bool operator<(const ChangedPart& other) const { return std::tie(file, copy, part) < std::tie(other.file, other.copy, other.part); }
    };
    ChangedPart changedPart(int file, int part) const;
    std::map<ChangedPart, bool> m_changedParts;     // whether it is visible
    std::vector<std::set<int>> m_hiddenAtFirst;     // of each of Assembly::files
};
