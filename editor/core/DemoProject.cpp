#include "core/DemoProject.h"

#include <algorithm>
#include <array>

namespace vt::editor {

namespace {

constexpr std::string_view kGameCpp =
#include "core/GameTemplate.inc"
    ;

constexpr std::string_view kWaveH = R"(// Helpers shared by the systems in game.cpp.
#pragma once
#include <verteron/sdk.h>

// A smooth 0..1..0 pulse with the given period in seconds.
inline float Pulse(float time, float period) {
    return 0.5f - 0.5f * vt::Cos(time * 6.2831853f / period);
}
)";

constexpr std::string_view kScene = R"({
  "format": "verteron.scene",
  "version": 1,
  "entities": [
    {
      "id": 0,
      "components": [
        { "type": "vt::Name", "version": 1, "fields": { "value": "Camera" } },
        { "type": "vt::LocalTransform", "version": 1,
          "fields": { "position": [0, 3, 9], "rotation": [-0.1305262, 0, 0, 0.9914449], "scale": [1, 1, 1] } },
        { "type": "vt::Camera", "version": 1, "fields": { "fovDegrees": 55, "nearPlane": 0.1, "farPlane": 200, "active": true } }
      ]
    },
    {
      "id": 1,
      "components": [
        { "type": "vt::Name", "version": 1, "fields": { "value": "Path" } },
        { "type": "vt::CurveRenderer", "version": 1,
          "fields": { "curve": "assets/curves/Path.vtcurve", "color": [1.0, 0.62, 0.1], "widthPixels": 3,
                     "depthTest": true, "visibleInGame": true } }
      ]
    },
    {
      "id": 2,
      "components": [
        { "type": "vt::Name", "version": 1, "fields": { "value": "Rider" } },
        { "type": "vt::MeshRenderer", "version": 2, "fields": { "mesh": "Cube", "material": "Pink", "castShadows": true } },
        { "type": "Rider", "version": 1, "fields": { "speed": 2.5 } }
      ]
    }
  ]
}
)";

constexpr std::string_view kCurve = R"({
  "format": "verteron.curve",
  "version": 1,
  "kind": "bspline",
  "degree": 3,
  "closed": true,
  "points": [
    [4.6, 0.6, 0.0], [2.828, 1.0, 2.828], [0.0, 0.6, 3.4], [-2.828, 0.2, 2.828],
    [-4.6, 0.6, 0.0], [-2.828, 1.0, -2.828], [0.0, 0.6, -3.4], [2.828, 0.2, -2.828]
  ],
  "samples": 192
}
)";

constexpr std::string_view kMtl = R"(# Column material
newmtl Stone
Kd 0.82 0.80 0.76
Ks 0.10 0.10 0.10
Ns 24
map_Kd ../textures/stone.png
)";

constexpr std::string_view kReadme = R"(# My Verteron game

- `src/` game code (C++20, Verteron SDK); saved files are built and reloaded by the editor.
- `scenes/main.vtscene` the scene the game starts with.
- `assets/` models (OBJ + MTL), textures, curves and surfaces.
)";

constexpr u64 Size(std::string_view text) {
    return static_cast<u64>(text.size());
}

const std::array<DemoFile, 9> kFiles = {{
    {"README.md", Size(kReadme), kReadme},
    {"assets/curves/Path.vtcurve", Size(kCurve), kCurve},
    {"assets/models/column.mtl", Size(kMtl), kMtl},
    {"assets/models/column.obj", 48'712, {}},
    {"assets/textures/stone.png", 216'540, {}},
    {"build/game.wasm", 61'204, {}},
    {"scenes/main.vtscene", Size(kScene), kScene},
    {"src/game.cpp", Size(kGameCpp), kGameCpp},
    {"src/wave.h", Size(kWaveH), kWaveH},
}};

std::array<UploadEntry, 3> MakeUploads() {
    std::array<UploadEntry, 3> uploads;
    uploads[0] = {"column.obj", "assets/column.obj", 48'712, 48'712, UploadEntry::State::Done, {}};
    uploads[1] = {"stone.png", "assets/stone.png", 141'000, 216'540, UploadEntry::State::Running, {}};
    uploads[2] = {"terrain_8k.png", "assets/terrain_8k.png", 0, 92'400'000, UploadEntry::State::Failed, "over the project's storage quota"};
    return uploads;
}

} // namespace

std::span<const DemoFile> DemoProjectFiles() {
    return kFiles;
}

const DemoFile* FindDemoFile(std::string_view path) {
    const auto it = std::find_if(kFiles.begin(), kFiles.end(), [&](const DemoFile& file) { return file.path == path; });
    return it != kFiles.end() ? &*it : nullptr;
}

std::span<const UploadEntry> DemoUploads() {
    static const std::array<UploadEntry, 3> uploads = MakeUploads();
    return uploads;
}

bool IsTextPath(std::string_view path) {
    static constexpr std::array<std::string_view, 16> kExtensions = {
        ".wgsl", ".cpp", ".cc", ".h", ".hpp", ".c", ".txt", ".md", ".json",
        ".mtl", ".vtscene", ".vtcurve", ".vtsurface", ".glsl", ".ini", ".csv"};
    return std::any_of(kExtensions.begin(), kExtensions.end(), [&](std::string_view extension) {
        return path.size() > extension.size() && path.substr(path.size() - extension.size()) == extension;
    });
}

} // namespace vt::editor
