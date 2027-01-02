#pragma once

// Keeps the GPU's work short enough that the operating system never resets the device (Windows resets a GPU that
// has not finished a piece of work in about 2 seconds, TDR; the browser then loses the WebGPU device). WebGPU
// cannot cancel submitted work, so this acts before: it
//   - lets at most `maxInFlight` submissions wait on the GPU (a slow GPU never gets a growing queue);
//   - measures how long each submission took until the GPU reported it finished (queue OnSubmittedWorkDone);
//   - when a submission took, or still takes, longer than `slowSeconds`, turns the renderer's heaviest optional
//     parts off one level at a time (fewer particles, no particles, no shadows, only directional lights), and
//     brings them back one level at a time after a calm period.
// It cannot help with one single submission that goes from normal to over 2 seconds at once.
//
// The adaptive particle budget (the editor's GPU Monitor diagnostic) additionally scales the particles drawn so
// that submissions stay near a target time.
//
// Pure logic, no WebGPU: the caller passes times (seconds, any monotonic clock) and applies the result.

#include <array>
#include <optional>
#include <string>

#include "core/Base.h"

namespace vt {

enum class GpuLoadLevel : u32 {
    Full = 0,
    FewerParticles,
    NoParticles,
    NoShadows,
    NoLocalLights, // only directional (and ambient) lights
};
inline constexpr u32 kGpuLoadLevelCount = 5;
const char* GpuLoadLevelName(GpuLoadLevel level);

struct GpuLoadSettings {
    f64 slowSeconds = 0.25;     // a submission slower than this lowers the level
    f64 fastSeconds = 0.05;     // submissions faster than this count as calm
    f64 recoverSeconds = 10.0;  // calm this long raises the level by one (longer after repeated lowering)
    u32 maxInFlight = 3;        // unfinished submissions allowed before a frame waits (about two frames)
    f32 fewerParticles = 0.25f; // share of particles drawn at FewerParticles
};

class GpuLoadGovernor {
public:
    explicit GpuLoadGovernor(const GpuLoadSettings& settings = {}) : m_settings(settings) {}

    // Off: the level stays Full (the in-flight limit still applies).
    void SetEnabled(bool enabled);
    bool Enabled() const { return m_enabled; }

    // Before a frame renders. `inFlight`: submissions not finished yet; `oldestPendingSubmitted`: when the oldest
    // of them was made (ignored when none). Returns false when this frame must not submit GPU work.
    bool BeginFrame(f64 now, u64 inFlight, f64 oldestPendingSubmitted);
    // A submission made at `submitted` finished at `now`.
    void OnCompleted(f64 now, f64 submitted);

    GpuLoadLevel Level() const { return m_level; }
    f32 ParticleFraction() const; // of each emitter's particles, to draw (level and adaptive budget)
    bool ShadowsAllowed() const { return m_level < GpuLoadLevel::NoShadows; }
    bool LocalLightsAllowed() const { return m_level < GpuLoadLevel::NoLocalLights; }

    // The adaptive particle budget: keeps submissions near `targetSeconds` by scaling the particles drawn.
    void SetAdaptiveParticles(bool on, f64 targetSeconds = 1.0 / 30.0);
    bool AdaptiveParticles() const { return m_adaptive; }
    f32 AdaptiveScale() const { return m_adaptiveScale; }

    // The last level change as a sentence for the log (once).
    std::optional<std::string> TakeChange();

    // Statistics.
    f64 LastSeconds() const { return m_lastSeconds; }
    f64 MaxSeconds() const { return m_maxSeconds; }
    u64 SlowCount() const { return m_slowCount; }
    u64 WaitedFrames() const { return m_waitedFrames; }
    u64 InFlight() const { return m_inFlight; } // as of the last BeginFrame
    // The last kHistory submission times in milliseconds, oldest first from HistoryStart().
    static constexpr usize kHistory = 120;
    const std::array<f32, kHistory>& History() const { return m_history; }
    usize HistoryStart() const { return m_historyNext; }
    const GpuLoadSettings& Settings() const { return m_settings; }

private:
    void Lower(f64 now, const std::string& reason);
    void Raise(f64 now);

    GpuLoadSettings m_settings;
    bool m_enabled = true;
    GpuLoadLevel m_level = GpuLoadLevel::Full;
    f64 m_changedAt = -1e30;   // submissions made before this used the previous level
    f64 m_calmSince = 0.0;
    u32 m_lowerings = 0;       // how often the level went down (longer recovery)
    bool m_adaptive = false;
    f64 m_adaptiveTarget = 1.0 / 30.0;
    f32 m_adaptiveScale = 1.0f;
    std::optional<std::string> m_change;
    f64 m_lastSeconds = 0.0;
    f64 m_maxSeconds = 0.0;
    u64 m_slowCount = 0;
    u64 m_waitedFrames = 0;
    u64 m_inFlight = 0;
    std::array<f32, kHistory> m_history{};
    usize m_historyNext = 0;
};

} // namespace vt
