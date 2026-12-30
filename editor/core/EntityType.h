#pragma once

// A human-readable type of an entity from its components ("Point light", "Mesh · dynamic rigid body",
// "UI button", "Group"), shown in the Details panel's header.

#include <string>

#include "ecs/World.h"

namespace vt::editor {

class GeometryEditor;

// `hasChildren` tells an empty node (a "Group" with children, else "Empty"); `geometry` (may be null) tells
// curves from surfaces.
std::string EntityTypeName(const World& world, Entity entity, bool hasChildren, const GeometryEditor* geometry);

} // namespace vt::editor
