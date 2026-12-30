#include "physics/PhysicsComponents.h"

#include "ecs/ComponentRegistry.h"

namespace vt {

void RegisterPhysicsComponents(ComponentRegistry& registry) {
    registry.Register<RigidBody>();
    registry.Register<Collider>();
}

} // namespace vt
