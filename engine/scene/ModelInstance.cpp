#include "scene/ModelInstance.h"

namespace vt {

Entity InstantiateModel(World& world, const GpuModel& model, const ModelInstanceOptions& options) {
    const Entity root = world.Create();
    world.Add(root, options.transform);
    if (!options.parent.IsNull()) {
        world.Add(root, Parent{options.parent});
    }
    for (const GpuModel::Part& part : model.parts) {
        const Entity child = world.Create();
        world.Add(child, LocalTransform{});
        world.Add(child, Parent{root});
        world.Add(child, MeshRenderer{part.primitive, part.material, options.castShadows});
        if (!part.name.empty()) {
            world.Add(child, Name{part.name});
        }
    }
    return root;
}

} // namespace vt
