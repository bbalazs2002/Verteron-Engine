#pragma once

// project.json of an exported game (Architecture 18), written by the export next to the scene, the assets
// and the game module:
//
//   {"format": "verteron.game", "version": 1, "name": "My Game", "scene": "scenes/main.vtscene",
//    "module": "build/game.wasm", "engine": "0.0.3"}
//
// "module" is absent for a game without code. Paths are package paths (asset/GamePackage.h).

#include <string>
#include <string_view>

#include "core/Base.h"

namespace vt {

inline constexpr std::string_view kGameManifestFormat = "verteron.game";
inline constexpr u32 kGameManifestVersion = 1;

struct GameManifest {
    std::string name;
    std::string scene;
    std::string module; // empty: the game has no code
    std::string engine; // the editor version that exported it (informational)
};

struct GameManifestResult {
    bool ok = false;
    std::string error;
    GameManifest manifest;
};

GameManifestResult ParseGameManifest(std::string_view text);

} // namespace vt
