#pragma once

#include <span>

#include "core/Base.h"
#include "render/FrameUniforms.h"

namespace vt::editor {

// Edit: the scene is authored (undoable). Play: gameplay systems run on a copy of the scene state that is
// thrown away on Stop. Paused: Play state, systems stopped.
enum class EditorMode : u8 { Edit, Play, Paused };

enum class GizmoTool : u8 { Select, Move, Rotate, Scale };
enum class GizmoSpace : u8 { World, Local };

// Create > Physics: a static ground slab, a dynamic box, a dynamic ball.
enum class PhysicsPreset : u8 { Ground, Box, Ball };
inline const char* PhysicsPresetName(PhysicsPreset preset) {
    switch (preset) {
    case PhysicsPreset::Ground: return "Ground";
    case PhysicsPreset::Box: return "Box";
    case PhysicsPreset::Ball: return "Ball";
    }
    return "Physics object";
}

// Create > UI: game UI elements (ui/UiComponents.h).
enum class UiPreset : u8 { Panel, Text, Button, Slider };
inline const char* UiPresetName(UiPreset preset) {
    switch (preset) {
    case UiPreset::Panel: return "Panel";
    case UiPreset::Text: return "Text";
    case UiPreset::Button: return "Button";
    case UiPreset::Slider: return "Slider";
    }
    return "UI element";
}

// The viewport's view modes in menu order; `group` starts a new separated group in menus.
struct ViewModeEntry {
    RenderDebugMode mode;
    const char* label;
    bool group;
};
inline std::span<const ViewModeEntry> ViewModes() {
    static constexpr ViewModeEntry kModes[] = {
        {RenderDebugMode::None, "Lit", false},
        {RenderDebugMode::Unlit, "Unlit", false},
        {RenderDebugMode::NoMaterials, "No materials", false},
        {RenderDebugMode::Normals, "Normals", true},
        {RenderDebugMode::LightCount, "Lights per cluster", false},
        {RenderDebugMode::ReliefSteps, "Relief steps", true},
        {RenderDebugMode::ReliefHeight, "Relief height", false},
        {RenderDebugMode::ReliefCone, "Relief cones", false},
    };
    static_assert(std::size(kModes) == kRenderDebugModeCount);
    return kModes;
}
inline const char* ViewModeLabel(RenderDebugMode mode) {
    for (const ViewModeEntry& entry : ViewModes()) {
        if (entry.mode == mode) {
            return entry.label;
        }
    }
    return "Lit";
}

} // namespace vt::editor
