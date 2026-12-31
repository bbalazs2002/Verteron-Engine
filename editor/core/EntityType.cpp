#include "core/EntityType.h"

#include <optional>

#include "animation/AnimationComponents.h"
#include "core/GeometryEditor.h"
#include "physics/PhysicsComponents.h"
#include "scene/Particles.h"
#include "scene/SceneComponents.h"
#include "ui/UiComponents.h"

namespace vt::editor {

namespace {

std::string BaseType(const World& world, Entity e, bool hasChildren, const GeometryEditor* geometry) {
    if (world.Has<Camera>(e)) {
        return "Camera";
    }
    if (const Light* light = world.GetConst<Light>(e)) {
        switch (static_cast<LightType>(light->type)) {
        case LightType::Directional: return "Directional light";
        case LightType::Spot: return "Spot light";
        case LightType::Ambient: return "Ambient light";
        default: return "Point light";
        }
    }
    if (world.Has<ParticleEmitter>(e)) {
        return "Particle emitter";
    }
    if (world.Has<UiRect>(e)) {
        if (world.Has<UiButton>(e)) {
            return "UI button";
        }
        if (world.Has<UiSlider>(e)) {
            return "UI slider";
        }
        if (world.Has<UiPanel>(e)) {
            return "UI panel";
        }
        return world.Has<UiText>(e) ? "UI text" : "UI element";
    }
    if (geometry != nullptr) {
        if (const std::optional<GeometryTarget> target = geometry->TargetOf(world, e)) {
            return target->kind == GeometryKind::Surface ? "NURBS surface" : "Curve";
        }
    }
    if (world.Has<CurveSweep>(e)) {
        return "Curve sweep";
    }
    if (world.Has<CurveRenderer>(e)) {
        return "Curve";
    }
    if (world.Has<MeshRenderer>(e)) {
        return "Mesh";
    }
    if (world.Has<Collider>(e) || world.Has<RigidBody>(e)) {
        return "Collider";
    }
    return hasChildren ? "Group" : "Empty";
}

} // namespace

std::string EntityTypeName(const World& world, Entity e, bool hasChildren, const GeometryEditor* geometry) {
    std::string type = BaseType(world, e, hasChildren, geometry);
    if (const RigidBody* body = world.GetConst<RigidBody>(e)) {
        switch (static_cast<BodyMotion>(body->motion)) {
        case BodyMotion::Static: type += " · static body"; break;
        case BodyMotion::Kinematic: type += " · kinematic body"; break;
        default: type += " · dynamic body"; break;
        }
    } else if (world.Has<Collider>(e) && type != "Collider") {
        type += " · collider";
    }
    if (world.Has<Animator>(e)) {
        type += " · animated";
    }
    if (world.Has<PathFollower>(e)) {
        type += " · path follower";
    }
    if (world.Has<Spin>(e)) {
        type += " · spin";
    }
    return type;
}

} // namespace vt::editor
