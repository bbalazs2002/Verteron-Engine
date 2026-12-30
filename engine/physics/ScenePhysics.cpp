#include "physics/ScenePhysics.h"

#include <cmath>

namespace vt {

namespace {

glm::vec3 Scaled(const glm::vec3& direction, f32 strength) {
    const f32 length = glm::length(direction);
    if (!(length > 1e-6f) || !std::isfinite(length) || !std::isfinite(strength)) {
        return glm::vec3(0.0f);
    }
    return direction / length * strength;
}

JsonValue Vec3(const glm::vec3& v) {
    JsonValue array = JsonValue::MakeArray();
    array.Append(v.x);
    array.Append(v.y);
    array.Append(v.z);
    return array;
}

bool ReadVec3(const JsonValue* json, glm::vec3& out) {
    if (json == nullptr || !json->IsArray() || json->AsArray().size() != 3) {
        return false;
    }
    glm::vec3 v;
    for (int i = 0; i < 3; ++i) {
        const JsonValue& item = json->AsArray()[static_cast<usize>(i)];
        if (!item.IsNumber()) {
            return false;
        }
        v[i] = static_cast<f32>(item.AsNumber());
    }
    out = v;
    return true;
}

bool ReadNumber(const JsonValue* json, f32& out) {
    if (json == nullptr || !json->IsNumber()) {
        return false;
    }
    out = static_cast<f32>(json->AsNumber());
    return true;
}

} // namespace

glm::vec3 GlobalForce::Vector() const {
    return enabled ? Scaled(direction, strength) : glm::vec3(0.0f);
}

glm::vec3 ScenePhysics::Gravity() const {
    return Scaled(gravityDirection, gravityStrength);
}

JsonValue SaveScenePhysics(const ScenePhysics& physics) {
    JsonValue gravity = JsonValue::MakeObject();
    gravity.Set("direction", Vec3(physics.gravityDirection));
    gravity.Set("strength", physics.gravityStrength);
    JsonValue forces = JsonValue::MakeArray();
    for (const GlobalForce& force : physics.forces) {
        JsonValue item = JsonValue::MakeObject();
        item.Set("name", force.name);
        item.Set("mode", force.mode == GlobalForceMode::Force ? "force" : "acceleration");
        item.Set("direction", Vec3(force.direction));
        item.Set("strength", force.strength);
        item.Set("enabled", force.enabled);
        forces.Append(std::move(item));
    }
    JsonValue json = JsonValue::MakeObject();
    json.Set("gravity", std::move(gravity));
    json.Set("forces", std::move(forces));
    return json;
}

ScenePhysics LoadScenePhysics(const JsonValue* json, std::vector<std::string>* warnings) {
    auto warn = [warnings](std::string text) {
        if (warnings != nullptr) {
            warnings->push_back(std::move(text));
        }
    };
    ScenePhysics physics;
    if (json == nullptr || json->IsNull()) {
        return physics;
    }
    if (!json->IsObject()) {
        warn("physics: the settings are not an object; using the defaults");
        return physics;
    }
    if (const JsonValue* gravity = json->Find("gravity")) {
        if (const JsonValue* direction = gravity->Find("direction"); direction && !ReadVec3(direction, physics.gravityDirection)) {
            warn("physics: gravity direction is not three numbers");
        }
        if (const JsonValue* strength = gravity->Find("strength"); strength && !ReadNumber(strength, physics.gravityStrength)) {
            warn("physics: gravity strength is not a number");
        }
    }
    if (const JsonValue* forces = json->Find("forces")) {
        for (const JsonValue& item : forces->AsArray()) {
            if (!item.IsObject()) {
                warn("physics: a global force is not an object");
                continue;
            }
            GlobalForce force;
            if (const JsonValue* name = item.Find("name"); name && name->IsString()) {
                force.name = name->AsString();
            }
            if (const JsonValue* mode = item.Find("mode"); mode) {
                if (mode->AsString() == "force") {
                    force.mode = GlobalForceMode::Force;
                } else if (mode->AsString() != "acceleration") {
                    warn("physics: force '" + force.name + "' has an unknown mode; using acceleration");
                }
            }
            if (const JsonValue* direction = item.Find("direction"); direction && !ReadVec3(direction, force.direction)) {
                warn("physics: force '" + force.name + "' direction is not three numbers");
            }
            if (const JsonValue* strength = item.Find("strength"); strength && !ReadNumber(strength, force.strength)) {
                warn("physics: force '" + force.name + "' strength is not a number");
            }
            if (const JsonValue* enabled = item.Find("enabled"); enabled && enabled->IsBool()) {
                force.enabled = enabled->AsBool();
            }
            physics.forces.push_back(std::move(force));
        }
    }
    return physics;
}

} // namespace vt
