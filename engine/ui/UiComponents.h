#pragma once

// Game UI components (docs/Architecture.md 10): screen-space rectangles drawn over the scene. An entity with a
// UiRect is a UI element; UiPanel, UiButton and UiSlider draw its background, UiText its label (on top). A
// UiRect under a parent UiRect (Parent component) is placed in the parent's rectangle, otherwise in the
// screen's. Sizes are in UI pixels: the screen is 1080 UI pixels tall (the width follows the aspect ratio), so
// a layout looks the same at every resolution. Colours are linear RGBA (alpha 1 = opaque).
//
// The UI layer renders first: opaque panels and buttons write the scene depth before the 3D passes, so the
// scene behind them is rejected by the depth test and the occlusion culling (ui/UiDraws.h).

#include <glm/vec2.hpp>
#include <glm/vec4.hpp>

#include "core/reflection/Reflection.h"

namespace vt {

// Place and size: the point `anchor` of the parent rectangle (0,0 top left .. 1,1 bottom right) plus `offset`
// is where the rectangle's own `pivot` point lies. `layer` orders siblings and whole trees (higher on top).
struct UiRect {
    glm::vec2 anchor{0.5f, 0.5f};
    glm::vec2 pivot{0.5f, 0.5f};
    glm::vec2 offset{0.0f, 0.0f}; // UI pixels, +y down
    glm::vec2 size{200.0f, 60.0f};
    i32 layer = 0;
};
static_assert(sizeof(UiRect) == 36 && alignof(UiRect) == 4, "game code sees vt::UiRect with this layout (sdk.h)");

// A filled rectangle with rounded corners.
struct UiPanel {
    glm::vec4 color{0.02f, 0.025f, 0.04f, 0.85f};
    f32 cornerRadius = 8.0f; // UI pixels
};
static_assert(sizeof(UiPanel) == 20 && alignof(UiPanel) == 4, "game code sees vt::UiPanel with this layout (sdk.h)");

enum class UiAlign : u32 { Left = 0, Center = 1, Right = 2 };

// A line of text (UTF-8), vertically centred in the rectangle and aligned horizontally.
struct UiText {
    FixedString<128> text{"Text"};
    glm::vec4 color{0.95f, 0.96f, 0.98f, 1.0f};
    f32 size = 32.0f; // line height in UI pixels
    u32 align = static_cast<u32>(UiAlign::Center); // UiAlign
};
static_assert(sizeof(UiText) == 152 && alignof(UiText) == 4, "game code sees vt::UiText with this layout (sdk.h)");

// A clickable rectangle. The UI system sets the state every frame of the game: `clicked` is true for the one
// frame after a press and release inside it; `clicks` counts them.
struct UiButton {
    glm::vec4 color{0.10f, 0.13f, 0.20f, 1.0f};
    glm::vec4 hoverColor{0.16f, 0.20f, 0.30f, 1.0f};
    glm::vec4 pressedColor{0.91f, 0.36f, 0.02f, 1.0f};
    f32 cornerRadius = 8.0f;
    bool interactable = true;
    bool hovered = false;
    bool pressed = false;
    bool clicked = false;
    u32 clicks = 0;
};
static_assert(sizeof(UiButton) == 60 && alignof(UiButton) == 4, "game code sees vt::UiButton with this layout (sdk.h)");

// A horizontal slider: dragging sets `value` between `min` and `max`; `changed` is true for the frames in which
// the user moved it.
struct UiSlider {
    f32 value = 0.5f;
    f32 min = 0.0f;
    f32 max = 1.0f;
    glm::vec4 trackColor{0.10f, 0.13f, 0.20f, 1.0f};
    glm::vec4 fillColor{0.91f, 0.36f, 0.02f, 1.0f};
    glm::vec4 handleColor{0.95f, 0.96f, 0.98f, 1.0f};
    bool interactable = true;
    bool dragging = false;
    bool changed = false;
};
static_assert(sizeof(UiSlider) == 64 && alignof(UiSlider) == 4, "game code sees vt::UiSlider with this layout (sdk.h)");

class ComponentRegistry;
void RegisterUiComponents(ComponentRegistry& registry);

} // namespace vt

VT_COMPONENT(vt::UiRect, 1, VT_FIELD(anchor), VT_FIELD(pivot), VT_FIELD(offset), VT_FIELD(size),
             VT_FIELD(layer, vt::Range(-1000.0f, 1000.0f)));
VT_COMPONENT(vt::UiPanel, 1, VT_FIELD(color, vt::Color()), VT_FIELD(cornerRadius, vt::Range(0.0f, 500.0f)));
VT_COMPONENT(vt::UiText, 1, VT_FIELD(text), VT_FIELD(color, vt::Color()), VT_FIELD(size, vt::Range(4.0f, 400.0f)),
             VT_FIELD(align, vt::EnumNames("Left\0Center\0Right\0")));
VT_COMPONENT(vt::UiButton, 1, VT_FIELD(color, vt::Color()), VT_FIELD(hoverColor, vt::Color()),
             VT_FIELD(pressedColor, vt::Color()), VT_FIELD(cornerRadius, vt::Range(0.0f, 500.0f)),
             VT_FIELD(interactable), VT_FIELD(hovered, vt::ReadOnly()), VT_FIELD(pressed, vt::ReadOnly()),
             VT_FIELD(clicked, vt::ReadOnly()), VT_FIELD(clicks, vt::ReadOnly()));
VT_COMPONENT(vt::UiSlider, 1, VT_FIELD(value), VT_FIELD(min), VT_FIELD(max), VT_FIELD(trackColor, vt::Color()),
             VT_FIELD(fillColor, vt::Color()), VT_FIELD(handleColor, vt::Color()), VT_FIELD(interactable),
             VT_FIELD(dragging, vt::ReadOnly()), VT_FIELD(changed, vt::ReadOnly()));
