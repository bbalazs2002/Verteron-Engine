#include "gpu/GpuContext.h"

#include <string_view>

#include "core/Log.h"

#if VT_PLATFORM_WEB
#include <emscripten/emscripten.h>
#endif

namespace {
#if VT_PLATFORM_WEB
// Chrome on Windows ignores powerPreference and warns about it on every start (crbug.com/369219127).
// Documented in Architecture 5.1 (browser workarounds) with the steps to undo it once Windows supports it.
EM_JS(int, vt_gpu_is_windows, (), {
    const platform = (navigator.userAgentData && navigator.userAgentData.platform) || navigator.userAgent;
    return /Win/.test(platform) ? 1 : 0;
});
bool PowerPreferenceIgnored() {
    return vt_gpu_is_windows() != 0;
}
#else
bool PowerPreferenceIgnored() {
    return false;
}
#endif
} // namespace

namespace vt {

namespace {

std::string_view ToStringView(wgpu::StringView view) {
    if (view.data == nullptr) {
        return {};
    }
    return view.length == wgpu::kStrlen ? std::string_view(view.data) : std::string_view(view.data, view.length);
}

} // namespace

GpuContext::~GpuContext() {
    Shutdown();
}

void GpuContext::Fail(std::string reason) {
    VT_LOG_ERROR("WebGPU: {}", reason);
    m_failureReason = std::move(reason);
    m_state = GpuState::Failed;
}

void GpuContext::Initialize(const std::string& canvasSelector, u32 width, u32 height) {
    m_width = width;
    m_height = height;
    m_instance = wgpu::CreateInstance();
    if (!m_instance) {
        Fail("WebGPU is not available in this browser");
        return;
    }

#if VT_PLATFORM_WEB
    wgpu::EmscriptenSurfaceSourceCanvasHTMLSelector canvas;
    canvas.selector = wgpu::StringView(canvasSelector.data(), canvasSelector.size());
    wgpu::SurfaceDescriptor surfaceDescriptor;
    surfaceDescriptor.nextInChain = &canvas;
    m_surface = m_instance.CreateSurface(&surfaceDescriptor);
#else
    (void)canvasSelector; // native surfaces are created by the SDL3 platform (with the Dawn backend)
#endif

    wgpu::RequestAdapterOptions options;
    // The discrete GPU where the choice matters (laptops, Macs with two GPUs); left out where it is ignored.
    if (!PowerPreferenceIgnored()) {
        options.powerPreference = wgpu::PowerPreference::HighPerformance;
    }
    options.compatibleSurface = m_surface;
    m_state = GpuState::RequestingAdapter;
    m_instance.RequestAdapter(&options, wgpu::CallbackMode::AllowSpontaneous,
                              [this](wgpu::RequestAdapterStatus status, wgpu::Adapter adapter,
                                     wgpu::StringView message) {
                                  if (status == wgpu::RequestAdapterStatus::CallbackCancelled) {
                                      return; // the context is shutting down: do not touch it
                                  }
                                  OnAdapter(status, std::move(adapter), message);
                              });
}

void GpuContext::OnAdapter(wgpu::RequestAdapterStatus status, wgpu::Adapter adapter, wgpu::StringView message) {
    if (status != wgpu::RequestAdapterStatus::Success || !adapter) {
        Fail(std::string("no suitable GPU adapter: ") + std::string(ToStringView(message)));
        return;
    }
    m_adapter = std::move(adapter);

    wgpu::DeviceDescriptor descriptor;
    descriptor.label = "Verteron device";
    descriptor.SetUncapturedErrorCallback(
        [](const wgpu::Device&, wgpu::ErrorType type, wgpu::StringView text, GpuContext* context) {
            VT_LOG_ERROR("WebGPU error ({}): {}", static_cast<u32>(type), ToStringView(text));
            if (context->m_firstError.empty()) {
                context->m_firstError = std::string(ToStringView(text));
            }
        },
        this);
    descriptor.SetDeviceLostCallback(
        wgpu::CallbackMode::AllowSpontaneous,
        [this](const wgpu::Device&, wgpu::DeviceLostReason reason, wgpu::StringView text) {
            if (reason == wgpu::DeviceLostReason::Destroyed || reason == wgpu::DeviceLostReason::CallbackCancelled) {
                return; // orderly shutdown
            }
            VT_LOG_ERROR("WebGPU device lost ({}): {}", static_cast<u32>(reason), ToStringView(text));
            m_lostReason = std::string(ToStringView(text));
            m_state = GpuState::Lost;
        });

    m_state = GpuState::RequestingDevice;
    m_adapter.RequestDevice(
        &descriptor, wgpu::CallbackMode::AllowSpontaneous,
        [this](wgpu::RequestDeviceStatus status, wgpu::Device device, wgpu::StringView text) {
            if (status == wgpu::RequestDeviceStatus::CallbackCancelled) {
                return;
            }
            OnDevice(status, std::move(device), text);
        });
}

void GpuContext::OnDevice(wgpu::RequestDeviceStatus status, wgpu::Device device, wgpu::StringView message) {
    if (status != wgpu::RequestDeviceStatus::Success || !device) {
        Fail(std::string("device creation failed: ") + std::string(ToStringView(message)));
        return;
    }
    m_device = std::move(device);
    m_queue = m_device.GetQueue();

    if (m_surface) {
        wgpu::SurfaceCapabilities capabilities;
        m_surface.GetCapabilities(m_adapter, &capabilities);
        if (capabilities.formatCount == 0) {
            Fail("the surface reports no supported format");
            return;
        }
        m_surfaceFormat = capabilities.formats[0]; // the preferred format comes first
        ConfigureSurface();
    }
    m_state = GpuState::Ready;
    VT_LOG_INFO("WebGPU ready ({}x{})", m_width, m_height);
}

void GpuContext::ConfigureSurface() {
    wgpu::SurfaceConfiguration configuration;
    configuration.device = m_device;
    configuration.format = m_surfaceFormat;
    configuration.usage = wgpu::TextureUsage::RenderAttachment;
    configuration.width = m_width;
    configuration.height = m_height;
    configuration.alphaMode = wgpu::CompositeAlphaMode::Opaque;
    configuration.presentMode = wgpu::PresentMode::Fifo;
    m_surface.Configure(&configuration);
}

void GpuContext::Resize(u32 width, u32 height) {
    if (width == 0 || height == 0 || (width == m_width && height == m_height)) {
        return;
    }
    m_width = width;
    m_height = height;
    if (IsReady() && m_surface) {
        ConfigureSurface();
    }
}

wgpu::Texture GpuContext::AcquireSurfaceTexture() {
    if (!IsReady() || !m_surface) {
        return nullptr;
    }
    wgpu::SurfaceTexture surfaceTexture;
    m_surface.GetCurrentTexture(&surfaceTexture);
    switch (surfaceTexture.status) {
    case wgpu::SurfaceGetCurrentTextureStatus::SuccessOptimal:
    case wgpu::SurfaceGetCurrentTextureStatus::SuccessSuboptimal:
        return surfaceTexture.texture;
    case wgpu::SurfaceGetCurrentTextureStatus::Outdated:
    case wgpu::SurfaceGetCurrentTextureStatus::Lost:
        ConfigureSurface();
        return nullptr;
    default:
        return nullptr;
    }
}

void GpuContext::Present() {
#if !VT_PLATFORM_WEB
    if (m_surface) {
        m_surface.Present();
    }
#endif
}

void GpuContext::Shutdown() {
    if (m_surface && m_device) {
        m_surface.Unconfigure();
    }
    m_queue = nullptr;
    if (m_device) {
        m_device.Destroy(); // frees GPU memory now instead of waiting for garbage collection
    }
    m_device = nullptr;
    m_adapter = nullptr;
    m_surface = nullptr;
    m_instance = nullptr;
    if (m_state != GpuState::Failed) {
        m_state = GpuState::Uninitialized;
    }
}

std::string GpuLostMessage(const std::string& reason) {
    std::string message = "The GPU device was lost\n";
    message += reason.empty() ? std::string() : "Reason: " + reason + "\n";
    message += "Reload the page. If the browser then finds no GPU adapter (see the browser check), its GPU "
               "process crashed and the browser must be restarted; chrome://gpu lists the reason under Log Messages.";
    return message;
}

} // namespace vt
