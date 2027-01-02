#include "render/GpuLoadGovernor.h"

#include <algorithm>
#include <cstdio>

namespace vt {

const char* GpuLoadLevelName(GpuLoadLevel level) {
    switch (level) {
    case GpuLoadLevel::Full: return "full";
    case GpuLoadLevel::FewerParticles: return "fewer particles";
    case GpuLoadLevel::NoParticles: return "no particles";
    case GpuLoadLevel::NoShadows: return "no particles, no shadows";
    case GpuLoadLevel::NoLocalLights: return "no particles, no shadows, only directional lights";
    }
    return "?";
}

namespace {

std::string Milliseconds(f64 seconds) {
    char text[32];
    std::snprintf(text, sizeof(text), "%.0f ms", seconds * 1000.0);
    return text;
}

} // namespace

void GpuLoadGovernor::SetEnabled(bool enabled) {
    m_enabled = enabled;
    if (!enabled && m_level != GpuLoadLevel::Full) {
        m_level = GpuLoadLevel::Full;
        m_change = "GPU load protection off: full rendering";
    }
}

bool GpuLoadGovernor::BeginFrame(f64 now, u64 inFlight, f64 oldestPendingSubmitted) {
    m_inFlight = inFlight;
    // Work submitted under the current level that is still running after `slowSeconds`: lower now, before it
    // finishes (the next frames then ask less of the GPU).
    if (inFlight > 0 && oldestPendingSubmitted >= m_changedAt && now - oldestPendingSubmitted > m_settings.slowSeconds) {
        Lower(now, "the GPU has been busy for " + Milliseconds(now - oldestPendingSubmitted));
    }
    if (m_enabled && m_level != GpuLoadLevel::Full) {
        const f64 recover = m_settings.recoverSeconds * static_cast<f64>(std::min(1u + m_lowerings / 2u, 12u));
        if (now - std::max(m_calmSince, m_changedAt) >= recover) {
            Raise(now);
        }
    }
    if (inFlight >= m_settings.maxInFlight) {
        ++m_waitedFrames;
        return false;
    }
    return true;
}

void GpuLoadGovernor::OnCompleted(f64 now, f64 submitted) {
    const f64 seconds = std::max(now - submitted, 0.0);
    m_lastSeconds = seconds;
    m_maxSeconds = std::max(m_maxSeconds, seconds);
    m_history[m_historyNext] = static_cast<f32>(seconds * 1000.0);
    m_historyNext = (m_historyNext + 1) % kHistory;
    if (seconds >= m_settings.fastSeconds) {
        m_calmSince = now;
    }
    if (seconds > m_settings.slowSeconds) {
        ++m_slowCount;
        if (submitted >= m_changedAt) { // work of an earlier level does not count twice
            Lower(now, "a GPU submission took " + Milliseconds(seconds));
        }
    }
    if (m_adaptive) {
        if (seconds > m_adaptiveTarget * 1.2) {
            m_adaptiveScale = std::max(m_adaptiveScale * 0.8f, 0.02f);
        } else if (seconds < m_adaptiveTarget * 0.8) {
            m_adaptiveScale = std::min(m_adaptiveScale * 1.05f, 1.0f);
        }
    }
}

f32 GpuLoadGovernor::ParticleFraction() const {
    f32 fraction = m_level == GpuLoadLevel::Full            ? 1.0f
                   : m_level == GpuLoadLevel::FewerParticles ? m_settings.fewerParticles
                                                             : 0.0f;
    if (m_adaptive) {
        fraction *= m_adaptiveScale;
    }
    return fraction;
}

void GpuLoadGovernor::SetAdaptiveParticles(bool on, f64 targetSeconds) {
    m_adaptive = on;
    m_adaptiveTarget = std::max(targetSeconds, 0.001);
    m_adaptiveScale = 1.0f;
}

std::optional<std::string> GpuLoadGovernor::TakeChange() {
    std::optional<std::string> change = std::move(m_change);
    m_change.reset();
    return change;
}

void GpuLoadGovernor::Lower(f64 now, const std::string& reason) {
    m_changedAt = now;
    m_calmSince = now;
    if (!m_enabled) {
        m_change = reason + " (GPU load protection is off)";
        return;
    }
    if (m_level == GpuLoadLevel::NoLocalLights) {
        m_change = reason + "; rendering is already at its lightest";
        return;
    }
    m_level = static_cast<GpuLoadLevel>(static_cast<u32>(m_level) + 1);
    ++m_lowerings;
    m_change = reason + ": rendering lowered to '" + GpuLoadLevelName(m_level) + "'";
}

void GpuLoadGovernor::Raise(f64 now) {
    m_level = static_cast<GpuLoadLevel>(static_cast<u32>(m_level) - 1);
    m_changedAt = now;
    m_calmSince = now;
    m_change = "the GPU is calm again: rendering raised to '" + std::string(GpuLoadLevelName(m_level)) + "'";
}

} // namespace vt
