#include "core/SampleGame.h"

#include <algorithm>
#include <filesystem>
#include <set>
#include <system_error>

namespace vt::editor {

namespace fs = std::filesystem;

namespace {
std::string Relative(const fs::path& path, const fs::path& root) {
    return path.lexically_relative(root).generic_string();
}
} // namespace

DemoCopyResult CopyDemoProject(const std::string& demoDir, const std::string& projectRoot) {
    DemoCopyResult result;
    std::error_code error;
    const fs::path demo(demoDir);
    const fs::path project(projectRoot);
    if (!fs::is_directory(demo, error)) {
        result.error = "the sample game is not in this editor (" + demoDir + ")";
        return result;
    }
    std::set<std::string> files;
    for (fs::recursive_directory_iterator it(demo, error), end; !error && it != end; it.increment(error)) {
        if (it->is_regular_file(error)) {
            files.insert(Relative(it->path(), demo));
        }
    }
    if (error || files.empty()) {
        result.error = "the sample game's files could not be listed";
        return result;
    }
    // The project's own game code goes: it would be compiled with the sample's.
    const fs::path sources = project / "src";
    if (fs::is_directory(sources, error)) {
        std::vector<fs::path> stale;
        for (fs::recursive_directory_iterator it(sources, error), end; !error && it != end; it.increment(error)) {
            if (it->is_regular_file(error) && !files.contains(Relative(it->path(), project))) {
                stale.push_back(it->path());
            }
        }
        for (const fs::path& path : stale) {
            if (fs::remove(path, error)) {
                result.removed.push_back(Relative(path, project));
            }
        }
    }
    for (const std::string& file : files) {
        const fs::path target = project / file;
        fs::create_directories(target.parent_path(), error);
        if (!fs::copy_file(demo / file, target, fs::copy_options::overwrite_existing, error)) {
            result.error = "could not write " + file + ": " + error.message();
            return result;
        }
        result.written.push_back(file);
    }
    std::sort(result.removed.begin(), result.removed.end());
    return result;
}

} // namespace vt::editor
