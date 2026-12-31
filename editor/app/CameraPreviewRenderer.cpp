#include "app/CameraPreviewRenderer.h"

#include "render/MaterialTable.h"
#include "scene/CameraView.h"
#include "scene/Hierarchy.h"
#include "scene/SceneComponents.h"

namespace vt::editor {

CameraPreviewRenderer::CameraPreviewRenderer(GpuResources& resources, SceneRenderer& scene, wgpu::TextureFormat format)
    : m_resources(resources), m_scene(scene), m_format(format) {}

ImTextureID CameraPreviewRenderer::Texture() const {
    return m_colorView ? static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(m_colorView.Get())) : ImTextureID{};
}

bool CameraPreviewRenderer::Prepare(const World& world, u32 width, u32 height, bool sceneChanged, bool playing,
                                    RenderDebugMode mode) {
    const Entity camera = m_requested;
    m_requested = kNullEntity;
    if (camera.IsNull() || !world.IsAlive(camera) || width == 0 || height == 0) {
        return false;
    }
    const Camera* settings = world.GetConst<Camera>(camera);
    if (settings == nullptr || !world.Has<LocalTransform>(camera)) {
        return false;
    }
    const CameraView pose = MakeCameraView(*settings, WorldMatrix(world, camera),
                                           static_cast<f32>(width) / static_cast<f32>(height));
    const bool resized = !m_color || width != m_width || height != m_height;
    const bool dirty = resized || camera != m_rendered || sceneChanged || playing || pose.view != m_view.view ||
                       pose.projection != m_view.projection || mode != m_view.debugMode;
    if (!dirty) {
        return false;
    }
    if (resized) {
        // The UI frames that showed the old image were submitted before this point.
        m_colorView = nullptr;
        m_resources.Retire(std::move(m_color));
        wgpu::TextureDescriptor descriptor;
        descriptor.label = "editor camera preview";
        descriptor.size = {width, height, 1};
        descriptor.format = m_format;
        descriptor.usage = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::TextureBinding;
        m_color = m_resources.Device().CreateTexture(&descriptor);
        m_colorView = m_color.CreateView();
        m_width = width;
        m_height = height;
    }
    m_view.view = pose.view;
    m_view.projection = pose.projection;
    m_view.width = width;
    m_view.height = height;
    m_view.debugMode = mode;
    m_view.ambient = SceneAmbient(world);
    m_view.exposure = 1.0f;
    // --verteron-bg #0b0d12, linear (as the viewport).
    m_view.clearColor = {SrgbToLinear(0x0b / 255.0f), SrgbToLinear(0x0d / 255.0f), SrgbToLinear(0x12 / 255.0f), 1.0f};
    m_rendered = camera;
    return true;
}

void CameraPreviewRenderer::Render(const wgpu::CommandEncoder& encoder, f32 seconds, f32 delta) {
    m_view.seconds = seconds;
    m_view.delta = delta;
    m_view.frameIndex = m_frameIndex++;
    m_scene.Render(encoder, m_view, m_colorView);
}

} // namespace vt::editor
