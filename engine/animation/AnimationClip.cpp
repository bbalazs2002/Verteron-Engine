#include "animation/AnimationClip.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include <glm/gtc/quaternion.hpp>

#include "core/Format.h"

namespace vt {
namespace {

// Hermite basis on [0, 1].
void Hermite(f32 s, f32& h00, f32& h10, f32& h01, f32& h11) {
    const f32 s2 = s * s;
    const f32 s3 = s2 * s;
    h00 = 2.0f * s3 - 3.0f * s2 + 1.0f;
    h10 = s3 - 2.0f * s2 + s;
    h01 = -2.0f * s3 + 3.0f * s2;
    h11 = s3 - s2;
}

// Key `i`'s values, flipped onto the hemisphere of `reference` for rotations (q and -q are the same turn).
void KeyValues(const AnimationTrack& track, usize i, bool rotation, const f32* reference, f32 out[4]) {
    const u32 w = track.width;
    std::memcpy(out, track.values.data() + i * w, sizeof(f32) * w);
    if (rotation && reference != nullptr) {
        f32 dot = 0.0f;
        for (u32 c = 0; c < 4; ++c) {
            dot += out[c] * reference[c];
        }
        if (dot < 0.0f) {
            for (u32 c = 0; c < 4; ++c) {
                out[c] = -out[c];
            }
        }
    }
}

void Normalize4(f32 q[4]) {
    const f32 length = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    if (length > 1e-8f) {
        for (u32 c = 0; c < 4; ++c) {
            q[c] /= length;
        }
    } else {
        q[0] = q[1] = q[2] = 0.0f;
        q[3] = 1.0f;
    }
}

} // namespace

u32 AnimatableWidth(FieldType type) {
    switch (type) {
    case FieldType::Bool:
    case FieldType::I32:
    case FieldType::U32:
    case FieldType::F32: return 1;
    case FieldType::Vec2: return 2;
    case FieldType::Vec3: return 3;
    case FieldType::Vec4:
    case FieldType::Quat: return 4;
    default: return 0;
    }
}

bool IsRotationField(FieldType type) {
    return type == FieldType::Quat;
}

std::string ValidateClip(const AnimationClip& clip) {
    if (!std::isfinite(clip.duration) || clip.duration <= 0.0f) {
        return "the duration must be a positive number of seconds";
    }
    if (clip.tracks.size() > kMaxAnimationTracks) {
        return Format("more than {} tracks", kMaxAnimationTracks);
    }
    for (usize t = 0; t < clip.tracks.size(); ++t) {
        const AnimationTrack& track = clip.tracks[t];
        const std::string where = Format("track {} ({}.{})", t + 1, track.component, track.field);
        if (track.component.empty() || track.field.empty()) {
            return Format("track {} needs a component and a field", t + 1);
        }
        if (track.width < 1 || track.width > 4) {
            return where + ": a key holds 1 to 4 values";
        }
        if (static_cast<u32>(track.interpolation) >= kKeyInterpolationCount) {
            return where + ": unknown interpolation";
        }
        if (track.times.empty() || track.times.size() > kMaxTrackKeys) {
            return Format("{}: needs 1 to {} keys", where, kMaxTrackKeys);
        }
        if (track.values.size() != track.times.size() * track.width) {
            return where + ": every key needs the same number of values";
        }
        for (usize k = 0; k < track.times.size(); ++k) {
            if (!std::isfinite(track.times[k]) || track.times[k] < 0.0f || (k > 0 && track.times[k] <= track.times[k - 1])) {
                return where + ": key times must be increasing and not negative";
            }
        }
        for (const f32 v : track.values) {
            if (!std::isfinite(v)) {
                return where + ": values must be finite numbers";
            }
        }
        for (usize other = 0; other < t; ++other) {
            const AnimationTrack& o = clip.tracks[other];
            if (o.target == track.target && o.component == track.component && o.field == track.field) {
                return where + ": the field has two tracks";
            }
        }
    }
    return {};
}

void SampleTrack(const AnimationTrack& track, f32 time, bool rotation, f32 out[4]) {
    const u32 w = track.width;
    const usize count = track.times.size();
    out[0] = out[1] = out[2] = 0.0f;
    out[3] = rotation ? 1.0f : 0.0f;
    if (count == 0 || w < 1 || w > 4 || track.values.size() < count * w) {
        return;
    }
    rotation = rotation && w == 4;
    if (count == 1 || time <= track.times.front()) {
        KeyValues(track, 0, false, nullptr, out);
        return;
    }
    if (time >= track.times.back()) {
        KeyValues(track, count - 1, false, nullptr, out);
        return;
    }
    // The segment [i, i + 1] that holds `time`.
    const usize i = static_cast<usize>(std::upper_bound(track.times.begin(), track.times.end(), time) - track.times.begin()) - 1;
    if (track.interpolation == KeyInterpolation::Step) {
        KeyValues(track, i, false, nullptr, out);
        return;
    }
    const f32 t0 = track.times[i];
    const f32 t1 = track.times[i + 1];
    const f32 s = (time - t0) / (t1 - t0);
    f32 p0[4] = {};
    f32 p1[4] = {};
    KeyValues(track, i, false, nullptr, p0);
    KeyValues(track, i + 1, rotation, p0, p1);
    if (track.interpolation == KeyInterpolation::Linear) {
        if (rotation) {
            const glm::quat a(p0[3], p0[0], p0[1], p0[2]);
            const glm::quat b(p1[3], p1[0], p1[1], p1[2]);
            const glm::quat q = glm::slerp(a, b, s);
            out[0] = q.x;
            out[1] = q.y;
            out[2] = q.z;
            out[3] = q.w;
            Normalize4(out);
            return;
        }
        for (u32 c = 0; c < w; ++c) {
            out[c] = p0[c] + (p1[c] - p0[c]) * s;
        }
        return;
    }
    // Smooth: cubic Hermite; tangents from the neighbouring keys (Catmull-Rom for uneven spacing), one-sided
    // at the ends.
    f32 before[4] = {};
    f32 after[4] = {};
    const bool hasBefore = i > 0;
    const bool hasAfter = i + 2 < count;
    if (hasBefore) {
        KeyValues(track, i - 1, rotation, p0, before);
    }
    if (hasAfter) {
        KeyValues(track, i + 2, rotation, p1, after);
    }
    const f32 tb = hasBefore ? track.times[i - 1] : t0;
    const f32 ta = hasAfter ? track.times[i + 2] : t1;
    f32 h00 = 0.0f;
    f32 h10 = 0.0f;
    f32 h01 = 0.0f;
    f32 h11 = 0.0f;
    Hermite(s, h00, h10, h01, h11);
    const f32 span = t1 - t0;
    for (u32 c = 0; c < w; ++c) {
        const f32 m0 = hasBefore ? (p1[c] - before[c]) / (t1 - tb) : (p1[c] - p0[c]) / (t1 - t0);
        const f32 m1 = hasAfter ? (after[c] - p0[c]) / (ta - t0) : (p1[c] - p0[c]) / (t1 - t0);
        out[c] = h00 * p0[c] + h10 * span * m0 + h01 * p1[c] + h11 * span * m1;
    }
    if (rotation) {
        Normalize4(out);
    }
}

bool ReadFieldFloats(const FieldInfo& field, const u8* component, f32 out[4]) {
    const u8* p = component + field.offset;
    out[0] = out[1] = out[2] = out[3] = 0.0f;
    switch (field.type) {
    case FieldType::Bool: {
        bool v = false;
        std::memcpy(&v, p, sizeof(bool));
        out[0] = v ? 1.0f : 0.0f;
        return true;
    }
    case FieldType::I32: {
        i32 v = 0;
        std::memcpy(&v, p, sizeof(v));
        out[0] = static_cast<f32>(v);
        return true;
    }
    case FieldType::U32: {
        u32 v = 0;
        std::memcpy(&v, p, sizeof(v));
        out[0] = static_cast<f32>(v);
        return true;
    }
    case FieldType::F32:
    case FieldType::Vec2:
    case FieldType::Vec3:
    case FieldType::Vec4: std::memcpy(out, p, sizeof(f32) * AnimatableWidth(field.type)); return true;
    case FieldType::Quat: {
        glm::quat q;
        std::memcpy(&q, p, sizeof(q));
        out[0] = q.x;
        out[1] = q.y;
        out[2] = q.z;
        out[3] = q.w;
        return true;
    }
    default: return false;
    }
}

bool WriteFieldFloats(const FieldInfo& field, u8* component, const f32 values[4]) {
    u8* p = component + field.offset;
    switch (field.type) {
    case FieldType::Bool: {
        const bool v = values[0] >= 0.5f;
        std::memcpy(p, &v, sizeof(bool));
        return true;
    }
    case FieldType::I32: {
        const i32 v = static_cast<i32>(std::lround(std::clamp(values[0], -2147483520.0f, 2147483520.0f)));
        std::memcpy(p, &v, sizeof(v));
        return true;
    }
    case FieldType::U32: {
        const u32 v = static_cast<u32>(std::lround(std::clamp(values[0], 0.0f, 4294967040.0f)));
        std::memcpy(p, &v, sizeof(v));
        return true;
    }
    case FieldType::F32:
    case FieldType::Vec2:
    case FieldType::Vec3:
    case FieldType::Vec4: std::memcpy(p, values, sizeof(f32) * AnimatableWidth(field.type)); return true;
    case FieldType::Quat: {
        f32 q4[4] = {values[0], values[1], values[2], values[3]};
        Normalize4(q4);
        const glm::quat q(q4[3], q4[0], q4[1], q4[2]);
        std::memcpy(p, &q, sizeof(q));
        return true;
    }
    default: return false;
    }
}

AnimationTrack* FindTrack(AnimationClip& clip, std::string_view target, std::string_view component, std::string_view field) {
    for (AnimationTrack& track : clip.tracks) {
        if (track.target == target && track.component == component && track.field == field) {
            return &track;
        }
    }
    return nullptr;
}

bool SetKey(AnimationClip& clip, std::string_view target, std::string_view component, std::string_view field, u32 width,
            bool stepped, f32 time, std::span<const f32> values, f32 tolerance) {
    if (width < 1 || width > 4 || values.size() < width || !std::isfinite(time) || time < 0.0f) {
        return false;
    }
    AnimationTrack* track = FindTrack(clip, target, component, field);
    if (track == nullptr) {
        AnimationTrack created;
        created.target = std::string(target);
        created.component = std::string(component);
        created.field = std::string(field);
        created.width = width;
        created.interpolation = stepped ? KeyInterpolation::Step : KeyInterpolation::Linear;
        clip.tracks.push_back(std::move(created));
        track = &clip.tracks.back();
    } else if (track->width != width) {
        return false;
    }
    usize index = 0;
    while (index < track->times.size() && track->times[index] < time - tolerance) {
        ++index;
    }
    const bool replace = index < track->times.size() && std::abs(track->times[index] - time) <= tolerance;
    if (replace) {
        std::copy_n(values.begin(), width, track->values.begin() + static_cast<std::ptrdiff_t>(index * width));
    } else {
        track->times.insert(track->times.begin() + static_cast<std::ptrdiff_t>(index), time);
        track->values.insert(track->values.begin() + static_cast<std::ptrdiff_t>(index * width), values.begin(),
                             values.begin() + width);
    }
    clip.duration = std::max(clip.duration, time);
    return true;
}

bool RemoveKey(AnimationClip& clip, usize trackIndex, f32 time, f32 tolerance) {
    if (trackIndex >= clip.tracks.size()) {
        return false;
    }
    AnimationTrack& track = clip.tracks[trackIndex];
    usize best = track.times.size();
    f32 bestDistance = tolerance;
    for (usize k = 0; k < track.times.size(); ++k) {
        const f32 distance = std::abs(track.times[k] - time);
        if (distance <= bestDistance) {
            best = k;
            bestDistance = distance;
        }
    }
    if (best == track.times.size()) {
        return false;
    }
    track.times.erase(track.times.begin() + static_cast<std::ptrdiff_t>(best));
    const auto first = track.values.begin() + static_cast<std::ptrdiff_t>(best * track.width);
    track.values.erase(first, first + track.width);
    if (track.times.empty()) {
        clip.tracks.erase(clip.tracks.begin() + static_cast<std::ptrdiff_t>(trackIndex));
    }
    return true;
}

} // namespace vt
