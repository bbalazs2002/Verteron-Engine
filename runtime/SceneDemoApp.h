#pragma once

// M2 demo: an animated scene hierarchy (orbiting pivots, planets, moons) kept in the ECS, synchronized
// to the GPU scene as deltas, with world matrices computed on the GPU.

#include <memory>
#include <vector>

#include <webgpu/webgpu_cpp.h>

#include "ecs/ComponentRegistry.h"
#include "ecs/World.h"
#include "gpu/GpuContext.h"
#include "gpu/GpuResources.h"
#include "gpu/GpuDrawQueue.h"
#include "gpu/GpuMeshPool.h"
#include "gpu/GpuScene.h"
#include "gpu/ShaderCompiler.h"
#include "platform/Application.h"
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
    void BuildScene(u32 sphere, u32 box);
    void Animate(f32 time);
    void EnsureDepthTarget();

    GpuContext m_gpu;
    ComponentRegistry m_registry;
    std::unique_ptr<World> m_world;
    std::unique_ptr<SceneSync> m_sync;
    std::vector<Spinner> m_spinners;

    EngineShaderSource m_shaderSource;
    std::unique_ptr<GpuResources> m_resources;
    std::unique_ptr<ShaderCompiler> m_shaders;
    std::unique_ptr<GpuScene> m_scene;
    std::unique_ptr<GpuMeshPool> m_meshes;
    std::unique_ptr<GpuDrawQueue> m_drawQueue;
    wgpu::RenderPipeline m_drawPipeline;
    wgpu::Buffer m_frameUniforms;
    f64 m_lastTime = 0.0;
    u32 m_frameIndex = 0;
    wgpu::Texture m_depth;
    u32 m_depthWidth = 0;
    u32 m_depthHeight = 0;
    bool m_failureReported = false;
    bool m_loggedScene = false;
    bool m_loggedVisible = false;
};

} // namespace vt
