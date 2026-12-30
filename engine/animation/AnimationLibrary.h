#pragma once

// The animation clips of a scene (docs/Architecture.md 5.8), like GeometryLibrary for curves: ids start at
// 1 (0 means "no clip" in an Animator) and are not reused until Clear(); every change bumps the revision.

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "animation/AnimationClip.h"

namespace vt {

struct AnimationAsset {
    std::string name; // e.g. "assets/animations/Door.vtanim"
    AnimationClip clip;
};

class AnimationLibrary {
public:
    // The clip must be valid (ValidateClip); an invalid one is refused (returns 0 / false).
    u32 Add(std::string name, AnimationClip clip);
    bool Update(u32 id, AnimationClip clip);
    void Remove(u32 id);
    const AnimationAsset* Get(u32 id) const;
    std::optional<u32> Find(std::string_view name) const;
    // Ids of the live clips, in increasing order.
    std::vector<u32> Ids() const;

    u64 Revision() const { return m_revision; }
    void Clear();

private:
    std::vector<std::optional<AnimationAsset>> m_clips; // id - 1
    u64 m_revision = 0;
};

} // namespace vt
