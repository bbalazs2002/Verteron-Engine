#include "gpu/GpuResources.h"

#include <algorithm>
#include <chrono>
#include <cstdio>

#include "core/Assert.h"
#include "core/Log.h"
#include "core/memory/RangeAllocator.h"
#include "render/GpuLoadGovernor.h"

namespace vt {

namespace {
constexpr u64 AlignUp64(u64 value, u64 alignment) {
    return (value + alignment - 1) & ~(alignment - 1);
}
} // namespace

GpuResources::GpuResources(wgpu::Device device, wgpu::Queue queue)
    : m_device(std::move(device)), m_queue(std::move(queue)) {}

GpuResources::~GpuResources() {
    m_releases.ReleaseAll();
}

u64 GpuResources::Submit(const wgpu::CommandBuffer* commands, usize count, const char* label, bool frameEnd) {
    m_queue.Submit(count, commands);
    const u64 serial = ++m_submitted;
    std::shared_ptr<Tracking> tracking = m_tracking;
    tracking->pending.push_back({serial, label, Now(), -1.0, frameEnd, false});
    m_queue.OnSubmittedWorkDone(wgpu::CallbackMode::AllowSpontaneous,
                                [tracking, serial](wgpu::QueueWorkDoneStatus status, wgpu::StringView) {
                                    // Cancelled on shutdown/device loss: nothing will use the objects again.
                                    if (status != wgpu::QueueWorkDoneStatus::Success &&
                                        status != wgpu::QueueWorkDoneStatus::CallbackCancelled) {
                                        return;
                                    }
                                    tracking->completed = std::max(tracking->completed, serial);
                                    const f64 now = Now();
                                    const bool success = status == wgpu::QueueWorkDoneStatus::Success;
                                    // Submissions finish in order: every earlier one is done too.
                                    while (!tracking->pending.empty() && tracking->pending.front().serial <= serial) {
                                        Submission done = tracking->pending.front();
                                        tracking->pending.pop_front();
                                        done.finished = now;
                                        done.cancelled = !success;
                                        if (success && tracking->finished.size() < 256) {
                                            tracking->finished.push_back({done.submitted, now});
                                        }
                                        tracking->recent.push_back(done);
                                        if (tracking->recent.size() > kRecent) {
                                            tracking->recent.pop_front();
                                        }
                                    }
                                });
    return serial;
}

u64 GpuResources::InFlightFrames() const {
    return static_cast<u64>(std::count_if(m_tracking->pending.begin(), m_tracking->pending.end(),
                                          [](const Submission& s) { return s.frameEnd; }));
}

std::string GpuResources::DescribeRecentSubmissions(usize count) const {
    std::vector<const Submission*> list;
    for (const Submission& s : m_tracking->recent) {
        list.push_back(&s);
    }
    for (const Submission& s : m_tracking->pending) {
        list.push_back(&s);
    }
    const usize first = list.size() > count ? list.size() - count : 0;
    const f64 now = Now();
    std::string text;
    for (usize i = first; i < list.size(); ++i) {
        const Submission& s = *list[i];
        char item[160];
        if (s.finished < 0.0) {
            std::snprintf(item, sizeof(item), "'%s' unfinished after %.0f ms", s.label, (now - s.submitted) * 1000.0);
        } else if (s.cancelled) {
            std::snprintf(item, sizeof(item), "'%s' cancelled after %.0f ms", s.label, (s.finished - s.submitted) * 1000.0);
        } else {
            std::snprintf(item, sizeof(item), "'%s' %.1f ms", s.label, (s.finished - s.submitted) * 1000.0);
        }
        if (!text.empty()) {
            text += ", ";
        }
        text += item;
        if (s.frameEnd && i + 1 < list.size()) {
            text += " |"; // frame boundary
        }
    }
    return text.empty() ? "none" : text;
}

u64 GpuResources::CompletedSerial() const {
    return m_tracking->completed;
}

void GpuResources::CollectGarbage() {
    m_releases.Collect(m_tracking->completed);
}

f64 GpuResources::Now() {
    using Clock = std::chrono::steady_clock;
    return std::chrono::duration<f64>(Clock::now().time_since_epoch()).count();
}

f64 GpuResources::OldestPendingSubmitted() const {
    return m_tracking->pending.empty() ? Now() : m_tracking->pending.front().submitted;
}

std::vector<GpuResources::Completion> GpuResources::TakeCompletions() {
    std::vector<Completion> finished;
    finished.swap(m_tracking->finished);
    return finished;
}

bool UpdateGpuLoad(GpuLoadGovernor& governor, GpuResources& resources) {
    for (const GpuResources::Completion& completion : resources.TakeCompletions()) {
        governor.OnCompleted(completion.finished, completion.submitted);
    }
    const bool maySubmit =
        governor.BeginFrame(GpuResources::Now(), resources.InFlightFrames(), resources.OldestPendingSubmitted());
    if (const std::optional<std::string> change = governor.TakeChange()) {
        VT_LOG_WARN("GPU load protection: {}", *change);
    }
    return maySubmit;
}

void GpuResources::Retire(wgpu::Buffer buffer) {
    if (buffer) {
        m_releases.Enqueue(m_submitted, [buffer = std::move(buffer)]() mutable {
            buffer.Destroy();
            buffer = nullptr;
        });
    }
}

void GpuResources::Retire(wgpu::Texture texture) {
    if (texture) {
        m_releases.Enqueue(m_submitted, [texture = std::move(texture)]() mutable {
            texture.Destroy();
            texture = nullptr;
        });
    }
}

// ------------------------------------------------------------------------------------- GpuBufferArena

struct GpuBufferArena::State {
    RangeAllocator ranges;
};

GpuBufferArena::GpuBufferArena(GpuResources& resources, const char* label, wgpu::BufferUsage usage,
                               u64 initialCapacity)
    : m_resources(resources), m_label(label), m_usage(usage | wgpu::BufferUsage::CopyDst | wgpu::BufferUsage::CopySrc),
      m_state(std::make_unique<State>()) {
    GrowTo(std::max<u64>(AlignUp64(initialCapacity, 256), 256));
}

GpuBufferArena::~GpuBufferArena() {
    m_resources.Retire(std::move(m_buffer));
}

void GpuBufferArena::GrowTo(u64 capacity) {
    wgpu::BufferDescriptor descriptor;
    descriptor.label = m_label;
    descriptor.size = capacity;
    descriptor.usage = m_usage;
    wgpu::Buffer buffer = m_resources.Device().CreateBuffer(&descriptor);
    const u64 oldCapacity = m_state->ranges.Capacity();
    if (m_buffer) {
        const wgpu::CommandEncoder encoder = m_resources.Device().CreateCommandEncoder();
        encoder.CopyBufferToBuffer(m_buffer, 0, buffer, 0, oldCapacity);
        const wgpu::CommandBuffer commands = encoder.Finish();
        m_resources.Submit(&commands, 1);
        m_resources.Retire(std::move(m_buffer));
        VT_LOG_DEBUG("GPU arena '{}' grew {} -> {} bytes", m_label, oldCapacity, capacity);
    }
    m_buffer = std::move(buffer);
    m_state->ranges.Grow(capacity - oldCapacity);
    ++m_generation;
}

u64 GpuBufferArena::Allocate(u64 size, u64 alignment) {
    std::optional<u64> offset = m_state->ranges.Allocate(size, alignment);
    if (!offset) {
        const u64 capacity = m_state->ranges.Capacity();
        GrowTo(AlignUp64(std::max(capacity * 2, capacity + size + alignment), 256));
        offset = m_state->ranges.Allocate(size, alignment);
        VT_VERIFY(offset.has_value(), "GPU arena allocation failed after growing");
    }
    return *offset;
}

void GpuBufferArena::Free(u64 offset, u64 size) {
    m_state->ranges.Free(offset, size);
}

void GpuBufferArena::Write(u64 offset, const void* data, u64 size) {
    m_resources.Queue().WriteBuffer(m_buffer, offset, data, size);
}

u64 GpuBufferArena::Capacity() const {
    return m_state->ranges.Capacity();
}

u64 GpuBufferArena::UsedBytes() const {
    return m_state->ranges.UsedBytes();
}

double GpuBufferArena::Fragmentation() const {
    return m_state->ranges.Fragmentation();
}

} // namespace vt
