#include "project/ProjectAnimations.h"

#include <algorithm>
#include <filesystem>
#include <system_error>

#include "animation/AnimationFile.h"
#include "asset/FileReader.h"
#include "core/Format.h"
#include "core/Log.h"

namespace vt {

ProjectAnimations::ProjectAnimations(AnimationLibrary& library, AssetCatalog& catalog, std::string root)
    : m_library(library), m_catalog(catalog), m_root(std::move(root)) {}

bool ProjectAnimations::IsAnimationFile(std::string_view path) {
    return path.starts_with("assets/") && path.ends_with(kAnimationExtension);
}

ProjectAnimationsResult ProjectAnimations::LoadAll() {
    ProjectAnimationsResult result;
    namespace fs = std::filesystem;
    std::error_code error;
    std::vector<std::string> paths;
    for (fs::recursive_directory_iterator it(fs::path(m_root) / "assets", error), end; !error && it != end; it.increment(error)) {
        const std::string path = it->path().lexically_relative(m_root).generic_string();
        if (it->is_regular_file(error) && IsAnimationFile(path)) {
            paths.push_back(path);
        }
    }
    std::sort(paths.begin(), paths.end());
    for (const std::string& path : paths) {
        Load(path, result);
    }
    return result;
}

ProjectAnimationsResult ProjectAnimations::Update(const std::vector<std::string>& changedPaths) {
    ProjectAnimationsResult result;
    for (const std::string& path : changedPaths) {
        if (!IsAnimationFile(path)) {
            continue;
        }
        std::error_code error;
        if (std::filesystem::is_regular_file(std::filesystem::path(m_root) / path, error)) {
            Load(path, result);
        } else {
            Remove(path, result);
        }
    }
    return result;
}

void ProjectAnimations::Load(const std::string& path, ProjectAnimationsResult& result) {
    NativeFileReader files;
    const std::optional<std::string> text = files.ReadText(m_root + "/" + path);
    if (!text) {
        result.failed.push_back(path);
        return;
    }
    AnimationFileResult read = ParseAnimationFile(*text);
    for (const std::string& warning : read.warnings) {
        VT_LOG_WARN("project: {}: {}", path, warning);
    }
    bool ok = false;
    if (!read.ok) {
        VT_LOG_ERROR("project: {}: {}", path, read.error);
    } else if (const std::optional<u32> id = m_library.Find(path)) {
        ok = m_library.Update(*id, std::move(read.clip));
    } else if (const u32 added = m_library.Add(path, std::move(read.clip)); added != 0) {
        m_catalog.SetAnimationName(added, path);
        ok = true;
    }
    if (!ok) {
        result.failed.push_back(path);
        return;
    }
    if (!Owns(path)) {
        m_paths.push_back(path);
    }
    std::erase(m_dirty, path); // the file is the truth again (edited outside, or our own write echoed)
    result.loaded.push_back(path);
}

void ProjectAnimations::Remove(const std::string& path, ProjectAnimationsResult& result) {
    const std::optional<u32> id = m_library.Find(path);
    if (!id) {
        return;
    }
    m_catalog.RemoveAnimationName(*id);
    m_library.Remove(*id);
    std::erase(m_paths, path);
    std::erase(m_dirty, path);
    result.removed.push_back(path);
}

void ProjectAnimations::ReleaseAll() {
    ProjectAnimationsResult ignored;
    const std::vector<std::string> paths = m_paths;
    for (const std::string& path : paths) {
        Remove(path, ignored);
    }
}

u32 ProjectAnimations::Create(const std::string& path, AnimationClip clip) {
    if (!IsAnimationFile(path) || m_library.Find(path)) {
        return 0;
    }
    const u32 id = m_library.Add(path, std::move(clip));
    if (id != 0) {
        m_catalog.SetAnimationName(id, path);
        m_paths.push_back(path);
        MarkDirty(path);
    }
    return id;
}

std::string ProjectAnimations::FreePath(const std::string& stem) const {
    for (u32 n = 1;; ++n) {
        const std::string path = Format("{} {}{}", stem, n, kAnimationExtension);
        std::error_code error;
        if (!Owns(path) && !m_library.Find(path) && !std::filesystem::exists(std::filesystem::path(m_root) / path, error)) {
            return path;
        }
    }
}

bool ProjectAnimations::Owns(const std::string& path) const {
    return std::find(m_paths.begin(), m_paths.end(), path) != m_paths.end();
}

void ProjectAnimations::MarkDirty(const std::string& path) {
    if (Owns(path) && std::find(m_dirty.begin(), m_dirty.end(), path) == m_dirty.end()) {
        m_dirty.push_back(path);
    }
}

std::vector<std::string> ProjectAnimations::WriteDirty(std::vector<std::string>* failed) {
    namespace fs = std::filesystem;
    std::vector<std::string> written;
    std::vector<std::string> remaining;
    for (const std::string& path : m_dirty) {
        const std::optional<u32> id = m_library.Find(path);
        if (!id) {
            continue; // removed meanwhile
        }
        const fs::path file = fs::path(m_root) / path;
        std::error_code error;
        fs::create_directories(file.parent_path(), error);
        NativeFileWriter writer;
        if (writer.WriteText(file.string(), WriteAnimationFile(m_library.Get(*id)->clip))) {
            written.push_back(path);
        } else {
            VT_LOG_ERROR("project: cannot write {}", path);
            remaining.push_back(path);
            if (failed != nullptr) {
                failed->push_back(path);
            }
        }
    }
    m_dirty = std::move(remaining);
    return written;
}

} // namespace vt
