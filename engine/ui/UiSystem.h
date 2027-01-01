#pragma once

// The game UI system (docs/Architecture.md 10), CPU side: lays out the UiRect tree in render-target pixels,
// runs the buttons and sliders from the pointer, and builds the draw list the UiRenderer draws. GPU-independent
// (tests run it natively).
//
// Frame order in the game: LayoutUi -> UpdateUiInput (before the game code, which reads `clicked`, `changed`)
// -> game code -> LayoutUi again if it changed the UI -> BuildUiDraws. The renderer draws the list's opaque
// occluders into the scene depth before the 3D passes and the quads after tone mapping.

#include <vector>

#include <glm/vec2.hpp>
#include <glm/vec4.hpp>

#include "ecs/World.h"
#include "scene/SceneComponents.h"
#include "ui/UiComponents.h"
#include "ui/UiFont.h"

namespace vt {

inline constexpr f32 kUiReferenceHeight = 1080.0f;

// Render-target pixels per UI pixel.
inline f32 UiScale(glm::vec2 screen) {
    return screen.y > 0.0f ? screen.y / kUiReferenceHeight : 1.0f;
}

struct UiElement {
    Entity entity;
    glm::vec2 min{0.0f}; // render-target pixels, y down
    glm::vec2 max{0.0f};
};

// The visible UiRect entities back to front (a parent before its children; siblings by layer, then creation
// order). Entities hidden for `view` (Visibility) are left out with their subtrees.
std::vector<UiElement> LayoutUi(const World& world, glm::vec2 screen, VisibilityView view);

// The pointer as the input events left it. `pressed` and `released` are the primary button's edges since the
// last UpdateUiInput (set them from the events and clear them after the update), so a click whose press and
// release both fall between two frames still counts, whatever the frame rate.
struct UiPointer {
    glm::vec2 position{0.0f}; // render-target pixels
    bool down = false;        // primary button
    bool inside = false;      // over the render target
    bool pressed = false;     // a press since the last update
    bool released = false;    // a release since the last update
    void ClearEdges() {
        pressed = false;
        released = false;
    }
};

// What the UI remembers between frames.
struct UiInputState {
    Entity pressed;  // the button the press started on
    Entity dragging; // the slider being dragged
    bool wasDown = false;
};

// Updates UiButton and UiSlider state from the pointer (elements from LayoutUi). Text-only elements do not catch
// the pointer; any panel, button or slider does (the topmost one under the pointer wins). Every button and
// slider of the world starts the frame cleared (`clicked`, `changed`...), the hidden ones too: a button hidden
// by its own click must not stay clicked. Returns true if the pointer is over the UI (game code may ignore such
// clicks).
bool UpdateUiInput(World& world, const std::vector<UiElement>& elements, const UiPointer& pointer, UiInputState& state);

// One screen-space quad: a rounded rectangle (kind Solid) or a glyph of the font atlas (kind Glyph).
struct UiQuad {
    enum Kind : u32 { Solid = 0, Glyph = 1 };
    glm::vec2 min{0.0f};
    glm::vec2 max{0.0f};
    glm::vec2 uvMin{0.0f};
    glm::vec2 uvMax{0.0f};
    glm::vec4 color{1.0f}; // linear RGBA
    f32 radius = 0.0f;     // corner radius in pixels (Solid)
    u32 kind = Solid;
    f32 pad[2] = {};
};
static_assert(sizeof(UiQuad) == 64, "matches `UiQuad` in engine/shaders/ui/ui.wgsl");

struct UiDrawList {
    std::vector<UiQuad> quads;          // back to front
    std::vector<glm::vec4> occluders;   // opaque rectangles (min.x, min.y, max.x, max.y), pixels
    void Clear() {
        quads.clear();
        occluders.clear();
    }
    bool Empty() const { return quads.empty(); }
    bool operator==(const UiDrawList& other) const;
};

// Builds the quads of `elements`; `font` may be null (no text).
void BuildUiDraws(const World& world, const std::vector<UiElement>& elements, glm::vec2 screen, const UiFont* font,
                  UiDrawList& out);

} // namespace vt
