#include "animation/Animator.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <vector>

#include "scene/SceneComponents.h"

namespace vt {
namespace {

// Children by parent, built on first use (only clips with descendant targets need it).
class ChildIndex {
public:
    explicit ChildIndex(World& world) : m_world(world) {}

    Entity Find(Entity root, std::string_view path) {
        Entity current = root;
        while (!path.empty() && !current.IsNull()) {
            const usize slash = path.find('/');
            const std::string_view name = path.substr(0, slash);
            path = slash == std::string_view::npos ? std::string_view() : path.substr(slash + 1);
            if (name.empty()) {
                continue; // tolerate "a//b" and a trailing '/'
            }
            Build();
            Entity next = kNullEntity;
            if (const auto it = m_children.find(current); it != m_children.end()) {
                for (const Entity child : it->second) {
                    const Name* childName = m_world.GetConst<Name>(child);
                    if (childName != nullptr && childName->value.View() == name) {
                        next = child;
                        break;
                    }
                }
            }
            current = next;
        }
        return current;
    }

private:
    void Build() {
        if (m_built) {
            return;
        }
        m_built = true;
        m_world.Select<const Parent>().EachWithEntity([this](Entity child, const Parent& parent) {
            m_children[parent.entity].push_back(child);
        });
    }

    World& m_world;
    bool m_built = false;
    std::unordered_map<Entity, std::vector<Entity>> m_children;
};

u32 Apply(World& world, ChildIndex& children, Entity root, const AnimationClip& clip, f32 time) {
    ComponentRegistry& registry = world.Registry();
    u32 applied = 0;
    for (const AnimationTrack& track : clip.tracks) {
        const Entity target = track.target.empty() ? root : children.Find(root, track.target);
        if (target.IsNull() || !world.IsAlive(target)) {
            continue;
        }
        const std::optional<ComponentId> id = registry.FindByName(track.component);
        if (!id || !world.HasRaw(target, *id)) {
            continue;
        }
        const ComponentInfo& info = registry.Info(*id);
        for (const FieldInfo& field : info.fields) {
            if (field.name != track.field) {
                continue;
            }
            if (AnimatableWidth(field.type) == track.width) {
                f32 values[4] = {};
                SampleTrack(track, time, IsRotationField(field.type), values);
                WriteFieldFloats(field, static_cast<u8*>(world.GetRaw(target, *id, true)), values);
                ++applied;
            }
            break;
        }
    }
    return applied;
}

} // namespace

f32 ClipTime(f32 time, f32 duration, AnimationWrap wrap) {
    if (!(duration > 0.0f) || !std::isfinite(time)) {
        return 0.0f;
    }
    switch (wrap) {
    case AnimationWrap::Loop: {
        const f32 t = std::fmod(time, duration);
        return t < 0.0f ? t + duration : t;
    }
    case AnimationWrap::PingPong: {
        f32 t = std::fmod(time, 2.0f * duration);
        if (t < 0.0f) {
            t += 2.0f * duration;
        }
        return t <= duration ? t : 2.0f * duration - t;
    }
    case AnimationWrap::Once: break;
    }
    return std::clamp(time, 0.0f, duration);
}

void AdvanceAnimator(Animator& animator, f32 duration, f32 deltaSeconds) {
    if (!animator.playing || !(duration > 0.0f)) {
        return;
    }
    f32 time = animator.time + animator.speed * deltaSeconds;
    switch (static_cast<AnimationWrap>(animator.wrap)) {
    case AnimationWrap::Loop:
        time = std::fmod(time, duration);
        time = time < 0.0f ? time + duration : time;
        break;
    case AnimationWrap::PingPong:
        time = std::fmod(time, 2.0f * duration);
        time = time < 0.0f ? time + 2.0f * duration : time;
        break;
    default: // Once (and unknown values)
        if (time >= duration || time <= 0.0f) {
            animator.playing = time <= 0.0f && animator.speed > 0.0f; // still at the start: keep going
        }
        time = std::clamp(time, 0.0f, duration);
        break;
    }
    animator.time = std::isfinite(time) ? time : 0.0f;
}

void UpdateAnimators(World& world, const AnimationLibrary& library, f32 deltaSeconds) {
    // Collect first: applying writes components, which must not happen while iterating the query.
    struct Playing {
        Entity entity;
        u32 clip;
        f32 time;
    };
    std::vector<Playing> playing;
    world.Select<Animator>().EachWithEntity([&](Entity entity, Animator& animator) {
        const AnimationAsset* asset = library.Get(animator.clip);
        if (asset == nullptr) {
            return;
        }
        if (animator.playing) {
            AdvanceAnimator(animator, asset->clip.duration, deltaSeconds);
        }
        playing.push_back({entity, animator.clip,
                           ClipTime(animator.time, asset->clip.duration, static_cast<AnimationWrap>(animator.wrap))});
    });
    ChildIndex children(world);
    for (const Playing& item : playing) {
        Apply(world, children, item.entity, library.Get(item.clip)->clip, item.time);
    }
}

u32 ApplyClip(World& world, Entity root, const AnimationClip& clip, f32 time) {
    ChildIndex children(world);
    return Apply(world, children, root, clip, time);
}

Entity FindDescendant(const World& world, Entity root, std::string_view path) {
    ChildIndex children(const_cast<World&>(world)); // reads only (Select over const components)
    return children.Find(root, path);
}

} // namespace vt
