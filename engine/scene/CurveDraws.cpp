#include "scene/CurveDraws.h"

#include "scene/Hierarchy.h"
#include "scene/SceneComponents.h"

namespace vt {

void CollectCurveDraws(World& world, bool inGame, std::vector<CurveDraw>& out) {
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
    // World matrices after the iteration (they read other entities' components).
    for (usize i = 0; i < out.size(); ++i) {
        out[i].world = WorldMatrix(world, entities[i]);
    }
}

} // namespace vt
