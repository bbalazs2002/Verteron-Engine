#pragma once

// Loads a sample game into the open project (File > Load demo > Spire): copies its files over the project's
// and removes the project's own game code, which would otherwise be built together with the sample's.

#include <string>
#include <vector>

namespace vt::editor {

// Where the editor finds the Spire sample game (embedded into the editor's file system at build time).
inline constexpr const char* kSpireDemoDir = "/demos/spire";

struct DemoCopyResult {
    std::vector<std::string> written; // project-relative paths
    std::vector<std::string> removed; // project files under src/ that the demo does not have
    std::string error;                // empty on success
};

// Copies every file under `demoDir` into `projectRoot` (same relative paths, overwriting) and removes the files
// under the project's src/ that the demo has no file for.
DemoCopyResult CopyDemoProject(const std::string& demoDir, const std::string& projectRoot);

} // namespace vt::editor
