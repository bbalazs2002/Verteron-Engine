#include "animation/AnimationLibrary.h"

#include "core/Log.h"

namespace vt {

u32 AnimationLibrary::Add(std::string name, AnimationClip clip) {
    if (const std::string error = ValidateClip(clip); !error.empty()) {
        VT_LOG_ERROR("animation: {}: {}", name, error);
        return 0;
    }
    m_clips.push_back(AnimationAsset{std::move(name), std::move(clip)});
    ++m_revision;
    return static_cast<u32>(m_clips.size());
}

bool AnimationLibrary::Update(u32 id, AnimationClip clip) {
    if (id < 1 || id > m_clips.size() || !m_clips[id - 1]) {
        return false;
    }
    if (const std::string error = ValidateClip(clip); !error.empty()) {
        VT_LOG_ERROR("animation: {}: {}", m_clips[id - 1]->name, error);
        return false;
    }
    m_clips[id - 1]->clip = std::move(clip);
    ++m_revision;
    return true;
}

void AnimationLibrary::Remove(u32 id) {
    if (id >= 1 && id <= m_clips.size() && m_clips[id - 1]) {
        m_clips[id - 1].reset();
        ++m_revision;
    }
}

const AnimationAsset* AnimationLibrary::Get(u32 id) const {
    return id >= 1 && id <= m_clips.size() && m_clips[id - 1] ? &*m_clips[id - 1] : nullptr;
}

std::optional<u32> AnimationLibrary::Find(std::string_view name) const {
    for (usize i = 0; i < m_clips.size(); ++i) {
        if (m_clips[i] && m_clips[i]->name == name) {
            return static_cast<u32>(i + 1);
        }
    }
    return std::nullopt;
}

std::vector<u32> AnimationLibrary::Ids() const {
    std::vector<u32> ids;
    for (usize i = 0; i < m_clips.size(); ++i) {
        if (m_clips[i]) {
            ids.push_back(static_cast<u32>(i + 1));
        }
    }
    return ids;
}

void AnimationLibrary::Clear() {
    m_clips.clear();
    ++m_revision;
}

} // namespace vt
