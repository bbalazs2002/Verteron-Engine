#include "scene/CurveDraws.h"

#include "scene/Hierarchy.h"
#include "scene/SceneComponents.h"

namespace vt {

void CollectCurveDraws(World& world, bool inGame, std::vector<CurveDraw>& out, VisibilityView view) {
    out.clear();
    std::vector<Entity> entities;
    world.Select<const CurveRenderer, const LocalTransform>().EachWithEntity(
        [&](Entity entity, const CurveRenderer& renderer, const LocalTransform&) {
            if (renderer.curve == 0 || (inGame && !renderer.visibleInGame)) {
                return;
            }
            out.push_back({renderer.curve, glm::mat4(1.0f), glm::vec4(renderer.color, 1.0f), renderer.widthPixels,
                           renderer.depthTest});
            entities.push_back(entity);
        });
    // World matrices and visibility after the iteration (they read other components).
    usize kept = 0;
    for (usize i = 0; i < out.size(); ++i) {
        if (IsHidden(world.GetConst<Visibility>(entities[i]), view)) {
            continue;
        }
        out[kept] = out[i];
        out[kept].world = WorldMatrix(world, entities[i]);
        ++kept;
    }
    out.resize(kept);
}

} // namespace vt
