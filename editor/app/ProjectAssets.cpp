#include "app/ProjectAssets.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <set>
#include <system_error>
#include <unordered_map>

#include "asset/FileReader.h"
#include "asset/ObjImporter.h"
#include "core/Log.h"
#include "scene/SceneComponents.h"

namespace vt::editor {

namespace {

bool HasExtension(const std::string& path, std::string_view extension) {
    if (path.size() < extension.size()) {
        return false;
    }
    for (usize i = 0; i < extension.size(); ++i) {
        const char c = path[path.size() - extension.size() + i];
        if (std::tolower(static_cast<unsigned char>(c)) != extension[i]) {
            return false;
        }
    }
    return true;
}

std::string Directory(const std::string& path) {
    const usize slash = path.rfind('/');
    return slash == std::string::npos ? std::string() : path.substr(0, slash);
}

std::string WithoutExtension(const std::string& path) {
    const usize dot = path.rfind('.');
    const usize slash = path.rfind('/');
    return dot == std::string::npos || (slash != std::string::npos && dot < slash) ? path : path.substr(0, dot);
}

std::string Stem(const std::string& path) {
    const std::string base = WithoutExtension(path);
    const usize slash = base.rfind('/');
    return slash == std::string::npos ? base : base.substr(slash + 1);
}

bool IsProjectAsset(const std::string& path) {
    return path.rfind("assets/", 0) == 0;
}

} // namespace

ProjectAssets::ProjectAssets(GpuResources& resources, const wgpu::Device& device, ModelUploader& uploader,
                             AssetCatalog& catalog, std::string root)
    : m_resources(resources), m_device(device), m_uploader(uploader), m_catalog(catalog), m_root(std::move(root)) {}

ProjectAssets::~ProjectAssets() = default;

ProjectAssetsResult ProjectAssets::LoadAll(World& world) {
    ProjectAssetsResult result;
    namespace fs = std::filesystem;
    const fs::path root = fs::path(m_root) / "assets";
    std::error_code error;
    std::vector<std::string> paths;
    for (fs::recursive_directory_iterator it(root, error), end; !error && it != end; it.increment(error)) {
        const std::string path = it->path().lexically_relative(m_root).generic_string();
        if (it->is_regular_file(error) && HasExtension(path, ".obj")) {
            paths.push_back(path);
        }
    }
    std::sort(paths.begin(), paths.end());
    for (const std::string& path : paths) {
        const std::string source = m_root + "/" + path;
        const bool loaded = std::any_of(m_catalog.Models().begin(), m_catalog.Models().end(),
                                        [&](const AssetCatalog::Model& m) { return m.source == source; });
        if (!loaded) {
            Import(world, path, result);
        }
    }
    return result;
}

ProjectAssetsResult ProjectAssets::Update(World& world, const std::vector<std::string>& changedPaths) {
    ProjectAssetsResult result;
    std::set<std::string> objs;
    std::set<std::string> directories;
    for (const std::string& path : changedPaths) {
        if (!IsProjectAsset(path)) {
            continue;
        }
        if (HasExtension(path, ".obj")) {
            objs.insert(path);
        } else {
            directories.insert(Directory(path)); // an MTL or texture: the OBJ files next to it
        }
    }
    if (!directories.empty()) {
        namespace fs = std::filesystem;
        std::error_code error;
        for (const std::string& directory : directories) {
            for (fs::directory_iterator it(fs::path(m_root) / directory, error), end; !error && it != end; it.increment(error)) {
                const std::string path = it->path().lexically_relative(m_root).generic_string();
                if (HasExtension(path, ".obj")) {
                    objs.insert(path);
                }
            }
        }
    }
    for (const std::string& path : objs) {
        Import(world, path, result);
    }
    return result;
}

bool ProjectAssets::Import(World& world, const std::string& path, ProjectAssetsResult& result) {
    const std::string source = m_root + "/" + path;
    NativeFileReader files;
    const std::optional<std::string> text = files.ReadText(source);
    if (!text) {
        result.failed.push_back(path);
        return false;
    }
    const std::string directory = m_root + "/" + Directory(path);
    const ObjImportResult imported = ObjImporter::Import(*text, directory, &files);
    if (!imported.success) {
        VT_LOG_ERROR("project: {}: {}", path, imported.error);
        result.failed.push_back(path);
        return false;
    }
    const wgpu::CommandEncoder encoder = m_device.CreateCommandEncoder();
    ModelUploadResult uploaded = m_uploader.Upload(imported.model, directory, &files, encoder);
    const wgpu::CommandBuffer commands = encoder.Finish();
    m_resources.Submit(&commands, 1);
    for (const std::string& warning : imported.model.warnings) {
        VT_LOG_WARN("project: {}: {}", path, warning);
    }
    for (const std::string& warning : uploaded.warnings) {
        VT_LOG_WARN("project: {}: {}", path, warning);
    }
    if (!uploaded.ok) {
        VT_LOG_ERROR("project: {}: {}", path, uploaded.error);
        result.failed.push_back(path);
        return false;
    }

    // Stable names (scene files refer to them).
    const std::string prefix = WithoutExtension(path);
    std::vector<std::string> meshNames(uploaded.model.parts.size());
    for (usize i = 0; i < uploaded.model.parts.size(); ++i) {
        meshNames[i] = prefix + "/" + uploaded.model.parts[i].name + "." + std::to_string(i);
    }
    std::vector<std::string> materialNames;
    for (usize i = 0; i < imported.model.materials.size() && i < uploaded.model.materials.size(); ++i) {
        materialNames.push_back(prefix + "/" + imported.model.materials[i].name);
    }

    // A reimport: move the scene's renderers to the new data by name, then release the old model.
    auto& models = m_catalog.Models();
    const auto existing = std::find_if(models.begin(), models.end(), [&](const AssetCatalog::Model& m) { return m.source == source; });
    if (existing != models.end()) {
        std::unordered_map<std::string, u32> newMeshes;
        std::unordered_map<std::string, u32> newMaterials;
        for (usize i = 0; i < meshNames.size(); ++i) {
            newMeshes.emplace(meshNames[i], uploaded.model.parts[i].primitive);
        }
        for (usize i = 0; i < materialNames.size(); ++i) {
            newMaterials.emplace(materialNames[i], uploaded.model.materials[i]);
        }
        std::unordered_map<u32, u32> meshRemap;
        std::unordered_map<u32, u32> materialRemap;
        for (const GpuModel::Part& part : existing->model.parts) {
            if (const auto it = newMeshes.find(std::string(m_catalog.MeshName(part.primitive))); it != newMeshes.end()) {
                meshRemap.emplace(part.primitive, it->second);
            }
        }
        for (const u32 material : existing->model.materials) {
            if (const auto it = newMaterials.find(std::string(m_catalog.MaterialName(material))); it != newMaterials.end()) {
                materialRemap.emplace(material, it->second);
            }
        }
        world.Select<MeshRenderer>().Each([&](MeshRenderer& renderer) {
            if (const auto it = meshRemap.find(renderer.mesh); it != meshRemap.end()) {
                renderer.mesh = it->second;
                result.remapped = true;
            }
            if (const auto it = materialRemap.find(renderer.material); it != materialRemap.end()) {
                renderer.material = it->second;
                result.remapped = true;
            }
        });
        for (const GpuModel::Part& part : existing->model.parts) {
            m_catalog.RemoveMeshName(part.primitive);
        }
        for (const u32 material : existing->model.materials) {
            m_catalog.RemoveMaterialName(material);
        }
        m_uploader.Release(existing->model);
        models.erase(existing);
    }
    for (usize i = 0; i < meshNames.size(); ++i) {
        m_catalog.SetMeshName(uploaded.model.parts[i].primitive, meshNames[i]);
    }
    for (usize i = 0; i < materialNames.size(); ++i) {
        m_catalog.SetMaterialName(uploaded.model.materials[i], materialNames[i]);
    }
    VT_LOG_INFO("project: {} ({} parts, {} materials)", path, uploaded.model.parts.size(), uploaded.model.materials.size());
    m_catalog.AddModel({Stem(path), source, std::move(uploaded.model)});
    result.loaded.push_back(path);
    return true;
}

void ProjectAssets::ReleaseAll() {
    auto& models = m_catalog.Models();
    const std::string prefix = m_root + "/";
    for (auto it = models.begin(); it != models.end();) {
        if (it->source.rfind(prefix, 0) != 0) {
            ++it;
            continue;
        }
        for (const GpuModel::Part& part : it->model.parts) {
            m_catalog.RemoveMeshName(part.primitive);
        }
        for (const u32 material : it->model.materials) {
            m_catalog.RemoveMaterialName(material);
        }
        m_uploader.Release(it->model);
        it = models.erase(it);
    }
}

} // namespace vt::editor
