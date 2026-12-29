#pragma once

// The curves to draw this frame (CurveRenderer components with their world matrices), handed to the
// renderer's line pass (gpu/CurveLineRenderer.h).

#include <vector>

#include "scene/SceneComponents.h"

#include <glm/glm.hpp>

#include "ecs/World.h"

namespace vt {

struct CurveDraw {
    u32 curve = 0; // GeometryLibrary id
    glm::mat4 world{1.0f};
    glm::vec4 color{1.0f};
    f32 widthPixels = 3.0f;
    bool depthTest = true;

    bool operator==(const CurveDraw&) const = default;
};

// `inGame`: only the renderers with visibleInGame (the player, the editor's game view).
// `view`: nodes hidden in that view (Visibility) are skipped.
void CollectCurveDraws(World& world, bool inGame, std::vector<CurveDraw>& out, VisibilityView view = VisibilityView::Game);

} // namespace vt
