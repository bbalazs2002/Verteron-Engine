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
#include "gpu/ConemapLibrary.h"
#include "gpu/ForwardRenderer.h"
#include "gpu/GpuContext.h"
#include "gpu/GpuDrawQueue.h"
#include "gpu/GpuMeshPool.h"
#include "gpu/GpuResources.h"
#include "gpu/GpuScene.h"
#include "gpu/ShaderCompiler.h"
#include "gpu/ShadowRenderer.h"
#include "platform/Application.h"
#include "render/MaterialTable.h"
#include "render/ShadingModel.h"
#include "render/ShadowAtlas.h"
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
    void Animate(f32 time);
    void EnsureDepthTarget();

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
    std::unique_ptr<GpuScene> m_scene;
    std::unique_ptr<GpuMeshPool> m_meshes;
    std::unique_ptr<GpuDrawQueue> m_drawQueue;
    std::unique_ptr<ShadowRenderer> m_shadows;
    std::unique_ptr<ConemapLibrary> m_conemaps;
    std::unique_ptr<ForwardRenderer> m_forward;
    ShadowPlanner m_shadowPlanner;
    wgpu::Buffer m_frameUniforms;
    wgpu::Texture m_depth;
    u32 m_depthWidth = 0;
    u32 m_depthHeight = 0;
    f64 m_lastTime = 0.0;
    u32 m_frameIndex = 0;
    bool m_failureReported = false;
    bool m_loggedScene = false;
    bool m_loggedVisible = false;
};

} // namespace vt
