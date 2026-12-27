#include "gpu/GpuResources.h"

#include <algorithm>

#include "core/Assert.h"
#include "core/Log.h"
#include "core/memory/RangeAllocator.h"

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

u64 GpuResources::Submit(const wgpu::CommandBuffer* commands, usize count) {
    m_queue.Submit(count, commands);
    const u64 serial = ++m_submitted;
    std::shared_ptr<u64> completed = m_completed;
    m_queue.OnSubmittedWorkDone(wgpu::CallbackMode::AllowSpontaneous,
                                [completed, serial](wgpu::QueueWorkDoneStatus status, wgpu::StringView) {
                                    // Cancelled on shutdown/device loss: nothing will use the objects again.
                                    if (status == wgpu::QueueWorkDoneStatus::Success ||
                                        status == wgpu::QueueWorkDoneStatus::CallbackCancelled) {
                                        *completed = std::max(*completed, serial);
                                    }
                                });
    return serial;
}

u64 GpuResources::CompletedSerial() const {
    return *m_completed;
}

void GpuResources::CollectGarbage() {
    m_releases.Collect(*m_completed);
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
