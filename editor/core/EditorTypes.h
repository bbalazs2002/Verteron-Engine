#pragma once

#include "core/Base.h"

namespace vt::editor {

// Edit: the scene is authored (undoable). Play: gameplay systems run on a copy of the scene state that is
// thrown away on Stop. Paused: Play state, systems stopped.
enum class EditorMode : u8 { Edit, Play, Paused };

enum class GizmoTool : u8 { Select, Move, Rotate, Scale };
enum class GizmoSpace : u8 { World, Local };

} // namespace vt::editor
