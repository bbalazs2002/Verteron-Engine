#pragma once

// GPU side of the Camera Preview panel (implements ICameraPreview): renders the scene through the requested
// camera entity with the shared SceneRenderer into its own texture. It runs after the frame's main submit, so
// the scene renderer's per-frame state (frame uniforms, targets, Hi-Z) is reused in order; the image is
// rendered at the viewport's size, so those targets are not resized back and forth. Lazy like the viewport:
// a new image only when the camera, the scene, the size or the view mode changed, or in Play mode, and only
// in frames in which the panel asked for one.

#include <webgpu/webgpu_cpp.h>

#include "core/ViewportServices.h"
#include "ecs/World.h"
#include "gpu/GpuResources.h"
#include "gpu/SceneRenderer.h"

namespace vt::editor {

class CameraPreviewRenderer final : public ICameraPreview {
public:
    CameraPreviewRenderer(GpuResources& resources, SceneRenderer& scene, wgpu::TextureFormat format);
    VT_NON_MOVABLE(CameraPreviewRenderer);

    // ICameraPreview
    void Request(Entity camera) override { m_requested = camera; }
    bool HasImage(Entity camera) const override { return m_color && m_rendered == camera; }
    ImTextureID Texture() const override;
    u32 Width() const override { return m_width; }
    u32 Height() const override { return m_height; }

    // After the frame's main submit: whether the requested camera needs a new image (consumes the request).
    // `width` x `height` is the viewport's size (the scene renderer's current target size).
    bool Prepare(const World& world, u32 width, u32 height, bool sceneChanged, bool playing, RenderDebugMode mode);
    // Records the image prepared above. The caller hands the scene renderer the game's curves and UI first.
    void Render(const wgpu::CommandEncoder& encoder, f32 seconds, f32 delta);

private:
    GpuResources& m_resources;
    SceneRenderer& m_scene;
    wgpu::TextureFormat m_format;
    wgpu::Texture m_color;
    wgpu::TextureView m_colorView;
    u32 m_width = 0;
    u32 m_height = 0;
    Entity m_requested;
    Entity m_rendered; // the camera of the current image
    RenderView m_view; // of the current (or prepared) image
    u32 m_frameIndex = 0;
};

} // namespace vt::editor
