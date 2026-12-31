#pragma once

// Owns the WebGPU instance, adapter, device, queue and the canvas surface.
// Device acquisition is asynchronous in the browser: the context becomes ready a few frames after
// Initialize(); callers check IsReady() (or State()) every frame.

#include <string>

#include <webgpu/webgpu_cpp.h>

#include "core/Base.h"

namespace vt {

enum class GpuState : u8 { Uninitialized, RequestingAdapter, RequestingDevice, Ready, Failed, Lost };

class GpuContext {
public:
    GpuContext() = default;
    ~GpuContext();
    VT_NON_MOVABLE(GpuContext);

    // Starts asynchronous initialization for the canvas matching `canvasSelector`.
    void Initialize(const std::string& canvasSelector, u32 width, u32 height);

    // Reconfigures the surface for a new drawing-buffer size.
    void Resize(u32 width, u32 height);

    // Acquires the texture to render this frame into; returns a null texture if the surface is not
    // usable this frame (the caller skips rendering).
    wgpu::Texture AcquireSurfaceTexture();

    // Native only: presents the acquired texture (the browser presents automatically).
    void Present();

    // Releases every GPU object in reverse order of creation.
    void Shutdown();

    GpuState State() const { return m_state; }
    bool IsReady() const { return m_state == GpuState::Ready; }
    const std::string& FailureReason() const { return m_failureReason; }
    // The first uncaptured WebGPU error (validation, out of memory), empty if none. Applications stop
    // rendering and show it: after a validation error every later frame would fail the same way.
    const std::string& FirstError() const { return m_firstError; }
    // The browser's reason after a device loss ("" before), e.g. the GPU process crashed or was reset.
    const std::string& LostReason() const { return m_lostReason; }

    const wgpu::Device& Device() const { return m_device; }
    const wgpu::Queue& Queue() const { return m_queue; }
    wgpu::TextureFormat SurfaceFormat() const { return m_surfaceFormat; }
    u32 Width() const { return m_width; }
    u32 Height() const { return m_height; }

private:
    void OnAdapter(wgpu::RequestAdapterStatus status, wgpu::Adapter adapter, wgpu::StringView message);
    void OnDevice(wgpu::RequestDeviceStatus status, wgpu::Device device, wgpu::StringView message);
    void ConfigureSurface();
    void Fail(std::string reason);

    GpuState m_state = GpuState::Uninitialized;
    std::string m_failureReason;
    std::string m_firstError;
    std::string m_lostReason;
    wgpu::Instance m_instance;
    wgpu::Surface m_surface;
    wgpu::Adapter m_adapter;
    wgpu::Device m_device;
    wgpu::Queue m_queue;
    wgpu::TextureFormat m_surfaceFormat = wgpu::TextureFormat::Undefined;
    u32 m_width = 0;
    u32 m_height = 0;
};

// The page error after a device loss: a title line, then the browser's reason and what usually helps.
std::string GpuLostMessage(const std::string& reason);

} // namespace vt
