#pragma once

// What the editor UI needs from the GPU side of the viewport. The web editor implements it with the
// SceneRenderer (editor/app/ViewportRenderer); tests use a fake. Keeps the panels GPU-independent.

#include <optional>
#include <string_view>
#include <vector>

#include <imgui.h>

#include "ecs/Entity.h"
#include "render/RenderPassInfo.h"

namespace vt::editor {

class IViewportRenderer {
public:
    virtual ~IViewportRenderer() = default;

    // Size of the viewport image in pixels; the target is recreated lazily.
    virtual void SetSize(u32 width, u32 height) = 0;
    virtual u32 Width() const = 0;
    virtual u32 Height() const = 0;
    // True once an image of the current size was rendered.
    virtual bool HasImage() const = 0;
    // The last rendered image (0 before the first one).
    virtual ImTextureID Texture() const = 0;
    // Requests the entity under a pixel of the viewport image; the answer arrives through TakePickResult.
    virtual void RequestPick(u32 x, u32 y) = 0;
    // A finished pick: the entity (null for the background). Consumes it.
    virtual std::optional<Entity> TakePickResult() = 0;
    // Forces a re-render of the scene (the renderer also tracks scene, camera and selection changes).
    virtual void Invalidate() = 0;

    virtual std::string_view BackendName() const = 0;
    // GPU frame description for the Compute Passes panel.
    virtual std::vector<RenderPassInfo> Passes() const = 0;
    // Statistics of the last render.
    virtual u32 RenderableCount() const = 0;
    virtual std::optional<u32> VisibleCount() const = 0;
};

// The Camera Preview panel's image: the scene through a camera entity, rendered by the GPU side after the
// frame in which the panel asked for it (at the viewport's size, so the scene targets are shared).
class ICameraPreview {
public:
    virtual ~ICameraPreview() = default;
    // Asks for `camera`'s image in this frame (call every frame the panel shows it; no request, no rendering).
    virtual void Request(Entity camera) = 0;
    // True once an image of `camera` was rendered.
    virtual bool HasImage(Entity camera) const = 0;
    virtual ImTextureID Texture() const = 0;
    virtual u32 Width() const = 0;
    virtual u32 Height() const = 0;
};

} // namespace vt::editor
