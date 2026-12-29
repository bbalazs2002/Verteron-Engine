#include "scene/SweepSync.h"

#include <vector>

#include "core/Log.h"

namespace vt {
namespace {

u64 Key(Entity e) {
    return (u64{e.generation} << 32) | e.index;
}

} // namespace

SweepSync::~SweepSync() {
    ReleaseAll();
}

bool SweepSync::SameSettings(const CurveSweep& a, const CurveSweep& b) {
    return a.curve == b.curve && a.profile == b.profile && a.width == b.width && a.height == b.height &&
           a.segments == b.segments && a.uvScale == b.uvScale;
}

std::optional<SweepHandle> SweepSync::HandleOf(Entity entity) const {
    const auto it = m_states.find(Key(entity));
    return it == m_states.end() ? std::nullopt : std::optional<SweepHandle>(it->second.handle);
}

void SweepSync::Drop(World* world, State& state) {
    if (world != nullptr && world->IsAlive(state.entity)) {
        // Unhook the node's renderer from the mesh that is going away.
        if (MeshRenderer* renderer = world->Get<MeshRenderer>(state.entity); renderer && renderer->mesh == state.handle.primitive) {
            world->Remove<MeshRenderer>(state.entity);
        }
    }
    m_meshes.ReleaseSweep(state.handle);
}

bool SweepSync::Update(World& world, const GeometryLibrary& library) {
    bool changed = false;
    for (auto& [key, state] : m_states) {
        state.seen = false;
    }
    std::vector<Entity> sweeps;
    world.Select<const CurveSweep>().EachWithEntity([&](Entity e, const CurveSweep&) { sweeps.push_back(e); });
    for (const Entity e : sweeps) {
        const CurveSweep sweep = *world.GetConst<CurveSweep>(e);
        const CurveAsset* curve = library.Curve(sweep.curve);
        auto it = m_states.find(Key(e));
        if (curve == nullptr) {
            continue; // no curve (yet): dropped below like a removed sweep
        }
        const bool fresh = it == m_states.end();
        if (fresh || it->second.curveVersion != curve->version || it->second.curve != sweep.curve ||
            !SameSettings(it->second.settings, sweep)) {
            SweepSettings settings;
            settings.profile = sweep.profile == 1 ? SweepProfile::Rectangle : SweepProfile::Circle;
            settings.width = static_cast<f64>(std::max(sweep.width, 1e-4f));
            settings.height = static_cast<f64>(std::max(sweep.height, 1e-4f));
            settings.segments = sweep.segments;
            settings.rings = curve->data.samples;
            settings.uvScale = static_cast<f64>(sweep.uvScale);
            const SweepMesh mesh = BuildSweepMesh(curve->nurbs, curve->arcLength, settings);
            const std::optional<SweepHandle> handle =
                m_meshes.UploadSweep(fresh ? std::nullopt : std::optional<SweepHandle>(it->second.handle), mesh);
            if (!handle) {
                VT_LOG_ERROR("curve sweep: the mesh could not be uploaded ({} vertices)", mesh.vertices.size());
                continue;
            }
            if (fresh) {
                it = m_states.emplace(Key(e), State{}).first;
            }
            it->second.entity = e;
            it->second.handle = *handle;
            it->second.curve = sweep.curve;
            it->second.curveVersion = curve->version;
            it->second.settings = sweep;
            changed = true;
        }
        it->second.seen = true;
        it->second.settings.material = sweep.material;
        // The node draws the mesh with the sweep's material.
        if (MeshRenderer* renderer = world.Get<MeshRenderer>(e)) {
            if (renderer->mesh != it->second.handle.primitive || renderer->material != sweep.material) {
                renderer->mesh = it->second.handle.primitive;
                renderer->material = sweep.material;
                changed = true;
            }
        } else {
            world.Add(e, MeshRenderer{it->second.handle.primitive, sweep.material, true});
            changed = true;
        }
    }
    for (auto it = m_states.begin(); it != m_states.end();) {
        if (!it->second.seen) {
            Drop(&world, it->second);
            it = m_states.erase(it);
            changed = true;
        } else {
            ++it;
        }
    }
    return changed;
}

void SweepSync::ReleaseAll(World* world) {
    for (auto& [key, state] : m_states) {
        Drop(world, state);
    }
    m_states.clear();
}

} // namespace vt
