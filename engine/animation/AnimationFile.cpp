#include "animation/AnimationFile.h"

#include <charconv>
#include <cmath>
#include <cstdlib>

#include "core/Format.h"
#include "core/serialization/Json.h"

namespace vt {

std::string_view KeyInterpolationName(KeyInterpolation interpolation) {
    switch (interpolation) {
    case KeyInterpolation::Step: return "step";
    case KeyInterpolation::Linear: return "linear";
    case KeyInterpolation::Smooth: return "smooth";
    }
    return "linear";
}

namespace {

bool Number(const JsonValue& value, f32& out) {
    if (!value.IsNumber() || !std::isfinite(value.AsNumber()) || std::abs(value.AsNumber()) > 3.0e38) {
        return false;
    }
    out = static_cast<f32>(value.AsNumber());
    return true;
}

// The double that prints as the float's shortest form (0.1f is written as 0.1, not 0.10000000149011612).
f64 Shortest(f32 value) {
    char text[32];
    const auto [end, error] = std::to_chars(text, text + sizeof(text) - 1, value);
    if (error != std::errc()) {
        return static_cast<f64>(value);
    }
    *end = '\0';
    return std::strtod(text, nullptr);
}

// Reads one track; returns an error message or "".
std::string ReadTrack(const JsonValue& item, usize index, AnimationTrack& track, std::vector<std::string>& warnings) {
    const std::string where = Format("track {}", index + 1);
    if (!item.IsObject()) {
        return where + " must be an object";
    }
    for (const auto& [key, value] : item.AsObject()) {
        if (key != "target" && key != "component" && key != "field" && key != "interpolation" && key != "keys") {
            warnings.push_back(Format("{}: unknown field \"{}\" ignored", where, key));
        }
    }
    if (const JsonValue* v = item.Find("target"); v != nullptr && !v->IsNull()) {
        if (!v->IsString()) {
            return where + ": \"target\" must be a string";
        }
        track.target = v->AsString();
    }
    const JsonValue* component = item.Find("component");
    const JsonValue* field = item.Find("field");
    if (component == nullptr || !component->IsString() || field == nullptr || !field->IsString()) {
        return where + ": \"component\" and \"field\" must be strings";
    }
    track.component = component->AsString();
    track.field = field->AsString();
    if (const JsonValue* v = item.Find("interpolation"); v != nullptr) {
        bool found = false;
        for (u32 i = 0; i < kKeyInterpolationCount; ++i) {
            if (v->AsString() == KeyInterpolationName(static_cast<KeyInterpolation>(i))) {
                track.interpolation = static_cast<KeyInterpolation>(i);
                found = true;
            }
        }
        if (!found) {
            return where + ": \"interpolation\" must be \"step\", \"linear\" or \"smooth\"";
        }
    }
    const JsonValue* keys = item.Find("keys");
    if (keys == nullptr || !keys->IsArray() || keys->AsArray().empty() || keys->AsArray().size() > kMaxTrackKeys) {
        return Format("{}: \"keys\" must be an array of 1 to {} keys", where, kMaxTrackKeys);
    }
    for (const JsonValue& key : keys->AsArray()) {
        const auto& parts = key.AsArray();
        if (!key.IsArray() || parts.size() < 2 || parts.size() > 5) {
            return where + ": a key must be [time, value...] with 1 to 4 values";
        }
        const u32 width = static_cast<u32>(parts.size() - 1);
        if (track.times.empty()) {
            track.width = width;
        } else if (width != track.width) {
            return where + ": every key needs the same number of values";
        }
        f32 time = 0.0f;
        if (!Number(parts[0], time)) {
            return where + ": a key time must be a number";
        }
        track.times.push_back(time);
        for (usize i = 1; i < parts.size(); ++i) {
            f32 value = 0.0f;
            if (!Number(parts[i], value)) {
                return where + ": key values must be numbers";
            }
            track.values.push_back(value);
        }
    }
    return {};
}

} // namespace

AnimationFileResult ParseAnimationFile(std::string_view text) {
    AnimationFileResult result;
    JsonValue root;
    if (!ParseJson(text, root, result.error)) {
        return result;
    }
    if (!root.IsObject()) {
        result.error = "the file is not a JSON object";
        return result;
    }
    const JsonValue* format = root.Find("format");
    if (format == nullptr || format->AsString() != kAnimationFormat) {
        result.error = Format("not an animation file (\"format\" must be \"{}\")", kAnimationFormat);
        return result;
    }
    const JsonValue* version = root.Find("version");
    const f64 number = version != nullptr ? version->AsNumber() : 0.0;
    if (number < 1.0 || number > static_cast<f64>(kAnimationFormatVersion) || number != std::floor(number)) {
        result.error = Format("unsupported format version (this engine reads version {})", kAnimationFormatVersion);
        return result;
    }
    for (const auto& [key, value] : root.AsObject()) {
        if (key != "format" && key != "version" && key != "duration" && key != "tracks") {
            result.warnings.push_back(Format("unknown field \"{}\" ignored", key));
        }
    }
    AnimationClip& clip = result.clip;
    const JsonValue* duration = root.Find("duration");
    if (duration == nullptr || !Number(*duration, clip.duration)) {
        result.error = "\"duration\" must be a number of seconds";
        return result;
    }
    if (const JsonValue* tracks = root.Find("tracks"); tracks != nullptr) {
        if (!tracks->IsArray() || tracks->AsArray().size() > kMaxAnimationTracks) {
            result.error = Format("\"tracks\" must be an array of at most {} tracks", kMaxAnimationTracks);
            return result;
        }
        for (usize i = 0; i < tracks->AsArray().size(); ++i) {
            AnimationTrack track;
            result.error = ReadTrack(tracks->AsArray()[i], i, track, result.warnings);
            if (!result.error.empty()) {
                return result;
            }
            clip.tracks.push_back(std::move(track));
        }
    }
    result.error = ValidateClip(clip);
    result.ok = result.error.empty();
    return result;
}

std::string WriteAnimationFile(const AnimationClip& clip) {
    JsonValue root = JsonValue::MakeObject();
    root.Set("format", kAnimationFormat);
    root.Set("version", kAnimationFormatVersion);
    root.Set("duration", Shortest(clip.duration));
    JsonValue tracks = JsonValue::MakeArray();
    for (const AnimationTrack& track : clip.tracks) {
        JsonValue item = JsonValue::MakeObject();
        item.Set("target", track.target);
        item.Set("component", track.component);
        item.Set("field", track.field);
        item.Set("interpolation", KeyInterpolationName(track.interpolation));
        JsonValue keys = JsonValue::MakeArray();
        for (usize k = 0; k < track.times.size(); ++k) {
            JsonValue key = JsonValue::MakeArray();
            key.Append(Shortest(track.times[k]));
            for (u32 c = 0; c < track.width && k * track.width + c < track.values.size(); ++c) {
                key.Append(Shortest(track.values[k * track.width + c]));
            }
            keys.Append(std::move(key));
        }
        item.Set("keys", std::move(keys));
        tracks.Append(std::move(item));
    }
    root.Set("tracks", std::move(tracks));
    return WriteJson(root) + "\n";
}

} // namespace vt
