#include "adapters/loaders/StepArchive.h"

#include "adapters/loaders/PartMeshLoader.h"

#include <miniz.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <random>
#include <set>
#include <system_error>

namespace fs = std::filesystem;

namespace {

    std::string randomName()
    {
        std::random_device random;
        char name[17];
        std::snprintf(name, sizeof(name), "%08x%08x", random(), random());
        return name;
    }

    class Archive
    {
    public:
        explicit Archive(const fs::path& path)
        {
            // miniz takes UTF-8.
            m_isOpen = mz_zip_reader_init_file(&m_zip, path.u8string().c_str(), 0);
            if (!m_isOpen) return;

            for (mz_uint i = 0; i < mz_zip_reader_get_num_files(&m_zip); ++i)
            {
                mz_zip_archive_file_stat entry;
                if (!mz_zip_reader_file_stat(&m_zip, i, &entry) || entry.m_is_directory) continue;
                if (!adapters::isStepFile(fs::u8path(entry.m_filename)) || entry.m_uncomp_size <= m_size) continue;
                m_biggestStep = static_cast<int>(i);
                m_size = entry.m_uncomp_size;
            }
        }
        ~Archive() { if (m_isOpen) mz_zip_reader_end(&m_zip); }
        Archive(const Archive&) = delete;
        Archive& operator=(const Archive&) = delete;

        bool isOpen() const { return m_isOpen; }
        bool hasStep() const { return m_biggestStep >= 0; }
        std::uintmax_t stepSize() const { return m_size; }
        bool saveStep(const fs::path& file)
        {
            return mz_zip_reader_extract_to_file(&m_zip, static_cast<mz_uint>(m_biggestStep), file.u8string().c_str(), 0);
        }

    private:
        mz_zip_archive m_zip{};
        bool m_isOpen = false;
        int m_biggestStep = -1;
        mz_uint64 m_size = 0;   // unpacked
    };

}

adapters::TemporaryFile::~TemporaryFile()
{
    std::error_code ignored;
    if (!path.empty()) fs::remove(path, ignored);
}

bool adapters::isZipFile(const fs::path& path)
{
    std::string extension = path.extension().u8string();
    for (char& c : extension) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return extension == ".zip";
}

std::string adapters::unpackStep(const fs::path& archive, TemporaryFile& unpacked)
{
    Archive zip(archive);
    if (!zip.isOpen()) return "this is not a ZIP file, or it is damaged";
    if (!zip.hasStep()) return "there is no STEP file in this ZIP file";

    // The name in the archive is not used, so that it can't be written anywhere else.
    unpacked.path = fs::temp_directory_path() / ("pistachio-" + randomName() + ".step");
    return zip.saveStep(unpacked.path) ? std::string() : "the STEP file in it can't be unpacked, it is damaged or the disk is full";
}

std::uintmax_t adapters::stepSize(const fs::path& path)
{
    if (isZipFile(path)) return Archive(path).stepSize();
    std::error_code error;
    const std::uintmax_t size = fs::file_size(path, error);
    return error ? 0 : size;
}

std::vector<fs::path> adapters::findComponentFiles(const fs::path& folder)
{
    // A STEP file says where the parts go, and the STL files next to it are mostly the
    // same parts. The groups are named after the first folder on the way to the file,
    // or nothing for the files that are in no other folder.
    struct Mesh
    {
        fs::path file, group;
    };
    std::vector<Mesh> meshes;
    std::set<fs::path> withStep;
    std::error_code error;
    const bool isRepository = fs::exists(folder / ".git", error);
    const auto groupOf = [&](const fs::path& file)
        {
            const fs::path inFolder = file.lexically_relative(folder);
            return isRepository || inFolder.parent_path().empty() ? fs::path() : *inFolder.begin();
        };

    std::vector<fs::path> files;
    error.clear();
    fs::recursive_directory_iterator entry(folder, fs::directory_options::skip_permission_denied, error), end;
    while (!error && entry != end)
    {
        const fs::path& path = entry->path();
        std::error_code ignored;
        if (entry->is_directory(ignored))
        {
            // Such as .git
            if (path.filename().u8string().rfind('.', 0) == 0) entry.disable_recursion_pending();
        }
        else if (isStepFile(path) || (isZipFile(path) && Archive(path).hasStep()))
        {
            files.push_back(path);
            withStep.insert(groupOf(path));
        }
        else if (isPartFile(path))
        {
            meshes.push_back({ path, groupOf(path) });
        }
        entry.increment(error);
    }
    for (Mesh& mesh : meshes)
        if (!withStep.count(mesh.group) && !withStep.count({})) files.push_back(std::move(mesh.file));
    std::sort(files.begin(), files.end());
    return files;
}
