#include "animation/AnimationComponents.h"

#include "ecs/ComponentRegistry.h"

namespace vt {

void RegisterAnimationComponents(ComponentRegistry& registry) {
    registry.Register<Animator>();
}

} // namespace vt
