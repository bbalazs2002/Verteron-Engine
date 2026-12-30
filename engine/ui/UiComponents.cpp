#include "ui/UiComponents.h"

#include "ecs/ComponentRegistry.h"

namespace vt {

void RegisterUiComponents(ComponentRegistry& registry) {
    registry.Register<UiRect>();
    registry.Register<UiPanel>();
    registry.Register<UiText>();
    registry.Register<UiButton>();
    registry.Register<UiSlider>();
}

} // namespace vt
