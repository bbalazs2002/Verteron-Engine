#pragma once

// Loads a sample game into the open project (File > Load demo > Spire): copies its files over the project's
// and removes the project's own game code, which would otherwise be built together with the sample's.

#include <span>
#include <string>
#include <vector>

#include "core/Base.h"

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

// Spire variants for finding what hangs a GPU (File > Load demo > Spire GPU tests): each one leaves out a
// feature of the copied sample, so that a game that runs without it points at the feature.
enum class SpireVariant : u8 {
    Full,         // the sample as it is
    NoParticles,  // no particle emitter anywhere (the muzzle flash, the explosions, the beacon sparks)
    NoGameLights, // the game creates no light: the templates it copies for shots and explosions have none
    NoRelief,     // no relief (cone step mapping, a ray march in the fragment shader): flat materials
    NoEffects,    // a shot spawns nothing: no muzzle flash, tracer, explosion or debris (targets still vanish)
    Minimal,      // all of the above, and no shadows
};

struct SpireVariantInfo {
    SpireVariant variant;
    const char* name;    // the menu item and the HUD label ("No particles")
    const char* tooltip; // what the variant leaves out
};

// The variants other than Full, in menu order.
std::span<const SpireVariantInfo> SpireTestVariants();
const SpireVariantInfo* FindSpireVariant(SpireVariant variant); // null for Full

// Changes the Spire files already copied into `projectRoot` (CopyDemoProject) into `variant`: the scene
// (scenes/main.vtscene, with a HUD label naming the variant) and, without relief, the materials. Appends the
// project-relative paths it rewrote to `written`; returns an error message, empty on success.
std::string ApplySpireVariant(SpireVariant variant, const std::string& projectRoot, std::vector<std::string>& written);

} // namespace vt::editor
