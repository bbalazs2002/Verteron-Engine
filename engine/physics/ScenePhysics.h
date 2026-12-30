#pragma once

// The physics settings of a scene (docs/Architecture.md 6.4), stored in the scene file next to the entities
// ("physics": {...}) and edited in the editor's Physics panel: the gravity and a list of global forces that act
// on every dynamic body (wind, a current, ...). Later physics settings of the scene belong here too.
//
//   "physics": {"gravity": {"direction": [0, -1, 0], "strength": 9.81},
//               "forces": [{"name": "Wind", "mode": "acceleration", "direction": [1, 0, 0], "strength": 2,
//                           "enabled": true}]}

#include <string>
#include <vector>

#include <glm/glm.hpp>

#include "core/Base.h"
#include "core/serialization/Json.h"

namespace vt {

// Acceleration: every body speeds up the same (like gravity; m/s²). Force: a push in newtons, so lighter
// bodies move more. A body's gravity scale scales the gravity only, not these forces.
enum class GlobalForceMode : u32 { Acceleration = 0, Force = 1 };

struct GlobalForce {
    std::string name = "Wind";
    GlobalForceMode mode = GlobalForceMode::Acceleration;
    glm::vec3 direction{1.0f, 0.0f, 0.0f}; // normalized when applied (a zero direction does nothing)
    f32 strength = 2.0f;
    bool enabled = true;

    // direction (normalized) * strength; zero when disabled or without a direction.
    glm::vec3 Vector() const;
    friend bool operator==(const GlobalForce&, const GlobalForce&) = default;
};

struct ScenePhysics {
    glm::vec3 gravityDirection{0.0f, -1.0f, 0.0f};
    f32 gravityStrength = 9.81f; // m/s²
    std::vector<GlobalForce> forces;

    // The gravity vector (zero without a direction).
    glm::vec3 Gravity() const;
    friend bool operator==(const ScenePhysics&, const ScenePhysics&) = default;
};

JsonValue SaveScenePhysics(const ScenePhysics& physics);
// Tolerant: missing values keep their defaults, bad ones are skipped with a warning. A null `json` (a scene
// written before these settings existed) gives the defaults.
ScenePhysics LoadScenePhysics(const JsonValue* json, std::vector<std::string>* warnings = nullptr);

} // namespace vt
