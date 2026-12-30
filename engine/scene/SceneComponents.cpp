#include "scene/SceneComponents.h"

#include "animation/AnimationComponents.h"
#include "ecs/ComponentRegistry.h"
#include "physics/PhysicsComponents.h"
#include "scene/Particles.h"
#include "ui/UiComponents.h"

namespace vt {

void RegisterSceneComponents(ComponentRegistry& registry) {
    registry.Register<LocalTransform>();
    registry.Register<Parent>();
    registry.Register<MeshRenderer>();
    registry.Register<Light>();
    registry.Register<Camera>();
    registry.Register<Name>();
    registry.Register<Spin>();
    registry.Register<CurveRenderer>();
    registry.Register<CurveSweep>();
    registry.Register<PathFollower>();
    registry.Register<Visibility>();
    registry.Register<ParticleEmitter>();
    RegisterPhysicsComponents(registry);
    RegisterAnimationComponents(registry);
    RegisterUiComponents(registry);
}

} // namespace vt
