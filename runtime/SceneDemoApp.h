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
    void BuildScene();
    void Animate(f32 time);
    void EnsureDepthTarget();
    void RebuildDrawBindings();

    GpuContext m_gpu;
    ComponentRegistry m_registry;
    std::unique_ptr<World> m_world;
    std::unique_ptr<SceneSync> m_sync;
    std::vector<Spinner> m_spinners;

    EngineShaderSource m_shaderSource;
    std::unique_ptr<GpuResources> m_resources;
    std::unique_ptr<ShaderCompiler> m_shaders;
    std::unique_ptr<GpuScene> m_scene;
    wgpu::RenderPipeline m_drawPipeline;
    wgpu::Buffer m_frameUniforms;
    wgpu::BindGroup m_drawGroup;
    u32 m_drawGroupGeneration = 0xFFFFFFFFu;
    wgpu::Texture m_depth;
    u32 m_depthWidth = 0;
    u32 m_depthHeight = 0;
    bool m_failureReported = false;
    bool m_loggedScene = false;
};

} // namespace vt
