#include "scene/SceneComponents.h"

#include "ecs/ComponentRegistry.h"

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
}

} // namespace vt
