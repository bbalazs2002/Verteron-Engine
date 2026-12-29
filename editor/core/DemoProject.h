#pragma once

// Sample project data for the editor's demo mode (no server project): the file list, the text of the text
// files and a few uploads. The Content Browser's Files section, the Code Editor and the Uploads panels show
// these read-only so that the project features are visible in the demo, marked as unavailable.

#include <span>
#include <string>
#include <string_view>

#include "core/ProjectSession.h"

namespace vt::editor {

// The tooltip and banner text of every project feature shown in the demo.
inline constexpr const char* kProjectOnlyHint =
    "Available inside a server project: open the editor from the Projects page.";

struct DemoFile {
    std::string_view path; // relative to the project root, "/" separated
    u64 size = 0;          // bytes (for text files the length of the text)
    std::string_view text; // empty for binary files
};

// The files of the sample project, sorted by path.
std::span<const DemoFile> DemoProjectFiles();
const DemoFile* FindDemoFile(std::string_view path);
// Uploads in each state (done, running, failed).
std::span<const UploadEntry> DemoUploads();

// True for files the code editor opens (C++, WGSL, JSON, scenes, curves, notes).
bool IsTextPath(std::string_view path);

} // namespace vt::editor
