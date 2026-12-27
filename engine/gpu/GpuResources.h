#pragma once

// Frame/submission bookkeeping and safe destruction of GPU objects.
//
// Every queue submission gets a serial. When the GPU reports (OnSubmittedWorkDone) that a submission
// finished, objects retired before it are destroyed explicitly (Destroy() frees GPU memory now; the
// JavaScript garbage collector is never relied upon). Destroying a buffer that a pending submission still
// reads would be a validation error, hence the delay.

#include <memory>

#include <webgpu/webgpu_cpp.h>

#include "core/memory/DeferredReleaseQueue.h"

namespace vt {

class GpuResources {
public:
    GpuResources(wgpu::Device device, wgpu::Queue queue);
    ~GpuResources(); // destroys everything still retired (call before the device is destroyed)
    VT_NON_MOVABLE(GpuResources);

    const wgpu::Device& Device() const { return m_device; }
    const wgpu::Queue& Queue() const { return m_queue; }

    // Submits command buffers and starts tracking their completion. Returns the submission serial.
    u64 Submit(const wgpu::CommandBuffer* commands, usize count);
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

private:
    wgpu::Device m_device;
    wgpu::Queue m_queue;
    u64 m_submitted = 0;
    // Shared with completion callbacks, which may run after this object is gone (device loss/shutdown).
    std::shared_ptr<u64> m_completed = std::make_shared<u64>(0);
    DeferredReleaseQueue m_releases;
};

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
