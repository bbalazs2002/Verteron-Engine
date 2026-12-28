#pragma once

// M2 demo: an animated scene hierarchy (orbiting pivots, planets, moons) kept in the ECS, synchronized
// to the GPU scene as deltas; world matrices, culling and indirect draws on the GPU; Blinn-Phong forward
// shading with a point light (the sun), a directional key light with cascaded shadows and a spot light
// with a shadow tile, over a ground plane with cone-step-mapped bricks that receives the shadows.

#include <memory>
#include <vector>

#include <webgpu/webgpu_cpp.h>

#include "ecs/ComponentRegistry.h"
#include "ecs/World.h"
#include "gpu/GpuContext.h"
#include "gpu/GpuResources.h"
#include "gpu/ModelUploader.h"
#include "gpu/SceneRenderer.h"
#include "scene/ModelInstance.h"
#include "gpu/ShaderCompiler.h"
#include "platform/Application.h"
#include "render/MaterialTable.h"
#include "render/ShadingModel.h"
#include "scene/LightSync.h"
#include "scene/SceneSync.h"
#include "shader/EmbeddedShaders.h"

namespace vt {

class SceneDemoApp final : public IApplication {
public:
    bool Init(u32 width, u32 height) override;
    bool Frame(const FrameInfo& frame) override;
    void OnEvent(const Event& event) override;
    void Shutdown() override;

private:
    struct Spinner {
        Entity entity;
        glm::vec3 axis;
        f32 speed;
    };

    bool CreateRenderer();
    void BuildScene(u32 sphere, u32 box, u32 brickRelief);
    u32 CreateBrickRelief();
    bool LoadColumnModel();
    void Animate(f32 time);

    GpuContext m_gpu;
    ComponentRegistry m_registry;
    std::unique_ptr<World> m_world;
    std::unique_ptr<SceneSync> m_sync;
    std::unique_ptr<LightSync> m_lightSync;
    std::vector<Spinner> m_spinners;
    MaterialTable m_materials;
    BlinnPhongShadingModel m_shadingModel;

    EngineShaderSource m_shaderSource;
    std::unique_ptr<GpuResources> m_resources;
    std::unique_ptr<ShaderCompiler> m_shaders;
    std::unique_ptr<SceneRenderer> m_renderer;
    std::unique_ptr<ModelUploader> m_uploader;
    GpuModel m_column;
    RenderDebugMode m_debugMode = RenderDebugMode::None;
    f64 m_lastTime = 0.0;
    u32 m_frameIndex = 0;
    bool m_failureReported = false;
    bool m_loggedScene = false;
    bool m_loggedVisible = false;
};

} // namespace vt
