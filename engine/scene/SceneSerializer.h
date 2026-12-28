#pragma once

// Scene files (Architecture 5.5): every entity with its reflected components as JSON, so a scene survives
// across sessions, engine versions and asset reloads.
//
//   {"format": "verteron.scene", "version": 1,
//    "entities": [{"id": 0, "components": [{"type": "vt::LocalTransform", "version": 1, "fields": {...}}, ...]}]}
//
// Two kinds of fields are not stored by value, because their numbers only mean something inside one
// session:
// - entity references (Parent) become the file-local "id" of the target (null if it is not in the file);
// - asset references (MeshRenderer mesh/material) become the asset's stable name (see AssetNameResolver),
//   e.g. "assets/rock/Rock.0"; a name that is unknown at load time falls back to 0 with a warning.
// Reading is tolerant like FieldSerializer: unknown component types and fields are skipped with a warning.

#include <memory>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <string_view>
#include <vector>

#include "core/serialization/Json.h"
#include "ecs/World.h"

namespace vt {

class AssetNameResolver {
public:
    virtual ~AssetNameResolver() = default;
    // Stable name of a GPU asset id; empty if it has none.
    virtual std::string_view AssetName(AssetKind kind, u32 id) const = 0;
    // The id of a named asset in this session.
    virtual std::optional<u32> FindAsset(AssetKind kind, std::string_view name) const = 0;
};

inline constexpr std::string_view kSceneFormat = "verteron.scene";
inline constexpr u32 kSceneFormatVersion = 1;

// A component of a type that is not registered when the scene is read (typically one of the game code,
// before the module is loaded). It is kept as JSON so that saving does not lose it, and can be added once
// its type exists (AddSceneComponent). Entity references inside it keep the file-local ids of the file it
// came from (`localIds` maps them for AddSceneComponent).
struct PendingComponent {
    Entity entity;
    std::string type;
    JsonValue component;
    std::shared_ptr<const std::unordered_map<u64, Entity>> localIds;
};

// Serializes every live entity of `world`, plus the `pending` components of those entities whose type is
// still not registered (written back unchanged).
JsonValue SaveScene(const World& world, const AssetNameResolver& assets, std::span<const PendingComponent> pending = {});

struct SceneLoadResult {
    bool ok = false;
    std::string error;                    // when !ok (wrong format, malformed structure)
    std::vector<std::string> warnings;    // skipped fields, unknown assets, dangling references
    std::vector<Entity> entities;         // created, in file order
    std::vector<PendingComponent> unknown; // components of types that are not registered
};

// Adds one component given as in a scene file to `entity`. Entity references are file-local ids mapped by
// `byLocalId` (null: they become null). False if the type is unknown or the data cannot be read.
bool AddSceneComponent(World& world, Entity entity, const JsonValue& component, const AssetNameResolver& assets,
                       const std::unordered_map<u64, Entity>* byLocalId, std::vector<std::string>* warnings);

// Creates the file's entities in `world` (existing entities are left alone: clear the world first to
// replace the scene). Nothing is created when the file is rejected.
SceneLoadResult LoadScene(World& world, const JsonValue& scene, const AssetNameResolver& assets);

} // namespace vt
