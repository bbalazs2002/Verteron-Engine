#include "project/ProjectGeometry.h"

#include <algorithm>
#include <filesystem>
#include <system_error>

#include "asset/FileReader.h"
#include "core/Format.h"
#include "core/Log.h"
#include "geometry/curves/CurveFile.h"

namespace vt {
namespace {

bool EndsWith(const std::string& text, std::string_view suffix) {
    return text.size() >= suffix.size() && text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
}

bool IsCurveFile(const std::string& path) {
    return EndsWith(path, kCurveExtension);
}

} // namespace

ProjectGeometry::ProjectGeometry(GeometryLibrary& library, ISurfaceMeshes& meshes, AssetCatalog& catalog, std::string root)
    : m_library(library), m_meshes(meshes), m_catalog(catalog), m_root(std::move(root)) {}

ProjectGeometry::~ProjectGeometry() = default;

bool ProjectGeometry::IsGeometryFile(const std::string& path) {
    return path.rfind("assets/", 0) == 0 && (EndsWith(path, kCurveExtension) || EndsWith(path, kSurfaceExtension));
}

ProjectGeometryResult ProjectGeometry::LoadAll() {
    ProjectGeometryResult result;
    namespace fs = std::filesystem;
    std::error_code error;
    std::vector<std::string> paths;
    for (fs::recursive_directory_iterator it(fs::path(m_root) / "assets", error), end; !error && it != end; it.increment(error)) {
        const std::string path = it->path().lexically_relative(m_root).generic_string();
        if (it->is_regular_file(error) && IsGeometryFile(path)) {
            paths.push_back(path);
        }
    }
    std::sort(paths.begin(), paths.end());
    for (const std::string& path : paths) {
        Load(path, result);
    }
    Publish();
    return result;
}

ProjectGeometryResult ProjectGeometry::Update(const std::vector<std::string>& changedPaths) {
    ProjectGeometryResult result;
    for (const std::string& path : changedPaths) {
        if (!IsGeometryFile(path)) {
            continue;
        }
        std::error_code error;
        if (std::filesystem::is_regular_file(std::filesystem::path(m_root) / path, error)) {
            Load(path, result);
        } else {
            Remove(path, result);
        }
    }
    if (!result.loaded.empty() || !result.removed.empty()) {
        Publish();
    }
    return result;
}

void ProjectGeometry::Load(const std::string& path, ProjectGeometryResult& result) {
    NativeFileReader files;
    const std::optional<std::string> text = files.ReadText(m_root + "/" + path);
    if (!text) {
        result.failed.push_back(path);
        return;
    }
    bool ok = false;
    if (IsCurveFile(path)) {
        const CurveFileResult read = ParseCurveFile(*text);
        for (const std::string& warning : read.warnings) {
            VT_LOG_WARN("project: {}: {}", path, warning);
        }
        if (!read.ok) {
            VT_LOG_ERROR("project: {}: {}", path, read.error);
        } else if (const std::optional<u32> id = m_library.FindCurve(path)) {
            ok = m_library.UpdateCurve(*id, read.curve);
        } else if (const u32 added = m_library.AddCurve(path, read.curve); added != 0) {
            m_catalog.SetCurveName(added, path);
            ok = true;
        }
    } else {
        const SurfaceFileResult read = ParseSurfaceFile(*text);
        for (const std::string& warning : read.warnings) {
            VT_LOG_WARN("project: {}: {}", path, warning);
        }
        if (!read.ok) {
            VT_LOG_ERROR("project: {}: {}", path, read.error);
        } else if (const std::optional<u32> id = m_library.FindSurface(path)) {
            ok = m_library.UpdateSurface(*id, read.surface);
        } else {
            ok = m_library.AddSurface(path, read.surface) != 0;
        }
    }
    if (!ok) {
        result.failed.push_back(path);
        return;
    }
    if (std::find(m_paths.begin(), m_paths.end(), path) == m_paths.end()) {
        m_paths.push_back(path);
    }
    std::erase(m_dirty, path); // the file is the truth again (edited outside, or our own write echoed)
    result.loaded.push_back(path);
}

void ProjectGeometry::Remove(const std::string& path, ProjectGeometryResult& result) {
    if (const std::optional<u32> id = m_library.FindCurve(path)) {
        m_catalog.RemoveCurveName(*id);
        m_library.RemoveCurve(*id);
    } else if (const std::optional<u32> surface = m_library.FindSurface(path)) {
        if (const std::optional<u32> mesh = m_meshes.SurfaceMesh(*surface)) {
            m_catalog.RemoveMeshName(*mesh);
        }
        m_library.RemoveSurface(*surface);
    } else {
        return;
    }
    std::erase(m_paths, path);
    std::erase(m_dirty, path);
    result.removed.push_back(path);
}

void ProjectGeometry::Publish() {
    m_meshes.SyncGeometry(m_library);
    for (const u32 id : m_library.SurfaceIds()) {
        const SurfaceAsset* surface = m_library.Surface(id);
        if (const std::optional<u32> mesh = m_meshes.SurfaceMesh(id); mesh && surface != nullptr) {
            m_catalog.SetMeshName(*mesh, surface->name);
        }
    }
}

u32 ProjectGeometry::CreateCurve(const std::string& path, CurveData data) {
    if (!IsGeometryFile(path) || !IsCurveFile(path) || m_library.FindCurve(path)) {
        return 0;
    }
    const u32 id = m_library.AddCurve(path, std::move(data));
    if (id != 0) {
        m_catalog.SetCurveName(id, path);
        m_paths.push_back(path);
        MarkDirty(path);
    }
    return id;
}

u32 ProjectGeometry::CreateSurface(const std::string& path, SurfaceData data) {
    if (!IsGeometryFile(path) || IsCurveFile(path) || m_library.FindSurface(path)) {
        return 0;
    }
    const u32 id = m_library.AddSurface(path, std::move(data));
    if (id != 0) {
        m_paths.push_back(path);
        MarkDirty(path);
        Publish();
    }
    return id;
}

std::string ProjectGeometry::FreePath(const std::string& stem, std::string_view extension) const {
    for (u32 n = 1;; ++n) {
        const std::string path = Format("{} {}{}", stem, n, extension);
        std::error_code error;
        if (!Owns(path) && !m_library.FindCurve(path) && !m_library.FindSurface(path) &&
            !std::filesystem::exists(std::filesystem::path(m_root) / path, error)) {
            return path;
        }
    }
}

bool ProjectGeometry::Owns(const std::string& path) const {
    return std::find(m_paths.begin(), m_paths.end(), path) != m_paths.end();
}

void ProjectGeometry::MarkDirty(const std::string& path) {
    if (Owns(path) && std::find(m_dirty.begin(), m_dirty.end(), path) == m_dirty.end()) {
        m_dirty.push_back(path);
    }
}

std::vector<std::string> ProjectGeometry::WriteDirty(std::vector<std::string>* failed) {
    namespace fs = std::filesystem;
    std::vector<std::string> written;
    std::vector<std::string> remaining;
    for (const std::string& path : m_dirty) {
        std::string text;
        if (const std::optional<u32> curve = m_library.FindCurve(path)) {
            text = WriteCurveFile(m_library.Curve(*curve)->data);
        } else if (const std::optional<u32> surface = m_library.FindSurface(path)) {
            text = WriteSurfaceFile(m_library.Surface(*surface)->data);
        } else {
            continue; // removed meanwhile
        }
        const fs::path file = fs::path(m_root) / path;
        std::error_code error;
        fs::create_directories(file.parent_path(), error);
        NativeFileWriter writer;
        if (writer.WriteText(file.string(), text)) {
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

void ProjectGeometry::ReleaseAll() {
    ProjectGeometryResult ignored;
    const std::vector<std::string> paths = m_paths;
    for (const std::string& path : paths) {
        Remove(path, ignored);
    }
    m_meshes.SyncGeometry(m_library);
}

} // namespace vt
