#pragma once

// Frame/submission bookkeeping and safe destruction of GPU objects.
//
// Every queue submission gets a serial. When the GPU reports (OnSubmittedWorkDone) that a submission
// finished, objects retired before it are destroyed explicitly (Destroy() frees GPU memory now; the
// JavaScript garbage collector is never relied upon). Destroying a buffer that a pending submission still
// reads would be a validation error, hence the delay.
// It also times submissions (made -> reported finished) under a label (the pass they hold), for the GPU load
// protection (render/GpuLoadGovernor.h) and for the device-lost report (which submission never finished).

#include <deque>
#include <memory>
#include <string>
#include <vector>

#include <webgpu/webgpu_cpp.h>

#include "core/memory/DeferredReleaseQueue.h"

namespace vt {

class GpuLoadGovernor;

class GpuResources {
public:
    GpuResources(wgpu::Device device, wgpu::Queue queue);
    ~GpuResources(); // destroys everything still retired (call before the device is destroyed)
    VT_NON_MOVABLE(GpuResources);

    const wgpu::Device& Device() const { return m_device; }
    const wgpu::Queue& Queue() const { return m_queue; }

    // Submits command buffers and starts tracking their completion. Returns the submission serial. `label` (a
    // string literal) names what it holds; `frameEnd` marks a frame's last submission (frames in flight).
    u64 Submit(const wgpu::CommandBuffer* commands, usize count, const char* label = "other", bool frameEnd = false);
    // Destroys retired objects whose submissions completed. Call once per frame.
    void CollectGarbage();

    // Destroys the object once every submission made so far has completed.
    void Retire(wgpu::Buffer buffer);
    void Retire(wgpu::Texture texture);
    // Runs `release` once every submission made so far has completed. `release` must not refer to an
    // object that can be destroyed before this GpuResources (it may run from the destructor).
    void Defer(DeferredReleaseQueue::Release release) { m_releases.Enqueue(m_submitted, std::move(release)); }

    u64 SubmittedSerial() const { return m_submitted; }
    u64 CompletedSerial() const;
    usize PendingReleases() const { return m_releases.PendingCount(); }

    // Submission timing (seconds of Now()).
    struct Completion {
        f64 submitted;
        f64 finished;
    };
    static f64 Now(); // a monotonic clock
    u64 InFlight() const { return m_submitted - CompletedSerial(); }
    u64 InFlightFrames() const; // unfinished frame-end submissions
    f64 OldestPendingSubmitted() const; // when the oldest unfinished submission was made (Now() if none)
    std::vector<Completion> TakeCompletions(); // finished since the last call, oldest first
    // The last `count` submissions, oldest first, with their labels and times ("'shadow maps' 3.1 ms, 'forward
    // early' unfinished after 2150 ms"): after a device loss, the unfinished or very slow one is the suspect.
    std::string DescribeRecentSubmissions(usize count = 16) const;

private:
    struct Submission {
        u64 serial;
        const char* label;
        f64 submitted;
        f64 finished; // < 0: not finished
        bool frameEnd;
        bool cancelled;
    };
    // Shared with completion callbacks, which may run after this object is gone (device loss/shutdown).
    struct Tracking {
        u64 completed = 0;
        std::deque<Submission> pending;
        std::deque<Submission> recent; // finished, newest last (at most kRecent)
        std::vector<Completion> finished;
    };
    static constexpr usize kRecent = 32;

    wgpu::Device m_device;
    wgpu::Queue m_queue;
    u64 m_submitted = 0;
    std::shared_ptr<Tracking> m_tracking = std::make_shared<Tracking>();
    DeferredReleaseQueue m_releases;
};

// The GPU load protection's step before a frame renders: hands the finished submissions to `governor`, logs
// its level changes and returns whether this frame may submit GPU work (false: skip it and try next frame).
bool UpdateGpuLoad(GpuLoadGovernor& governor, GpuResources& resources);

// A large GPU buffer whose ranges are handed out by a RangeAllocator (mesh pool, object data). When it
// runs out of space it grows: a bigger buffer is created, the content is copied on the GPU and the old
// buffer is retired. Generation() changes on growth so dependants can rebuild their bind groups.
class GpuBufferArena {
public:
    GpuBufferArena(GpuResources& resources, const char* label, wgpu::BufferUsage usage, u64 initialCapacity);
    ~GpuBufferArena();
    VT_NON_MOVABLE(GpuBufferArena);

    // Returns the byte offset of the new range (growing the buffer if needed).
    u64 Allocate(u64 size, u64 alignment);
    void Free(u64 offset, u64 size);
    void Write(u64 offset, const void* data, u64 size);

    const wgpu::Buffer& Buffer() const { return m_buffer; }
    u64 Capacity() const;
    u64 UsedBytes() const;
    u32 Generation() const { return m_generation; }
    double Fragmentation() const;

private:
    void GrowTo(u64 capacity);

    struct State;
    GpuResources& m_resources;
    const char* m_label;
    wgpu::BufferUsage m_usage;
    wgpu::Buffer m_buffer;
    std::unique_ptr<State> m_state;
    u32 m_generation = 0;
};

} // namespace vt
