#include "app/EditorApp.h"

#include <algorithm>
#include <type_traits>
#include <variant>

#include <imgui.h>
#include <imgui_impl_wgpu.h>

#include "asset/FileReader.h"
#include "asset/ImageDecoder.h"
#include "core/EditorSelfTest.h"
#include "core/EditorTheme.h"
#include "core/Log.h"
#include "panels/BuiltinPanels.h"
#include "platform/PlatformServices.h"
#include "scene/Animation.h"
#include "scene/SceneComponents.h"

#if VT_PLATFORM_WEB
#include <emscripten/emscripten.h>
#endif

namespace vt::editor {

namespace {

#if VT_PLATFORM_WEB
EM_JS(void, vt_editor_show_error, (const char* message), {
    if (window.verteronShowError) {
        window.verteronShowError(UTF8ToString(message));
    }
});
EM_JS(void, vt_editor_ready, (), {
    if (window.verteronEditorReady) {
        window.verteronEditorReady();
    }
});
void ShowPageError(const std::string& message) {
    vt_editor_show_error(message.c_str());
}
#else
void ShowPageError(const std::string&) {}
void vt_editor_ready() {}
#endif

} // namespace

EditorApp::EditorApp() = default;
EditorApp::~EditorApp() = default;

bool EditorApp::Init(u32 width, u32 height) {
    m_log = std::make_shared<LogBuffer>();
    InstallLogCapture(m_log);
    m_width = std::max(width, 1u);
    m_height = std::max(height, 1u);
    // Every component the editor can show, add or serialize (the Details panel lists the registry).
    m_registry.Register<LocalTransform>();
    m_registry.Register<Parent>();
    m_registry.Register<MeshRenderer>();
    m_registry.Register<Light>();
    m_registry.Register<Name>();
    m_registry.Register<Spin>();
    m_world = std::make_unique<World>(m_registry);
    m_sync = std::make_unique<SceneSync>(*m_world);
    m_lights = std::make_unique<LightSync>(*m_world);
    m_gpu.Initialize("#canvas", m_width, m_height);
    return m_gpu.State() != GpuState::Failed;
}

bool EditorApp::CreateEditor() {
    const wgpu::Device& device = m_gpu.Device();
    m_resources = std::make_unique<GpuResources>(device, m_gpu.Queue());
    m_shaders = std::make_unique<ShaderCompiler>(device, m_shaderSource);
    m_renderer = std::make_unique<SceneRenderer>(*m_resources, *m_shaders, m_shadingModel, m_gpu.SurfaceFormat());
    if (!m_renderer->IsValid()) {
        return false;
    }
    m_uploader = std::make_unique<ModelUploader>(m_renderer->Meshes(), m_materials, m_renderer->Conemaps());
    DemoSceneOptions options;
    options.verifyConemap = false; // the runtime CI check covers it; keeps the editor start fast
    if (!m_demo.CreateAssets(*m_renderer, *m_resources, device, m_materials, *m_uploader, m_catalog, options)) {
        return false;
    }
    m_viewport = std::make_unique<ViewportRenderer>(*m_resources, *m_shaders, *m_renderer, *m_sync, *m_lights,
                                                    m_materials, m_gpu.SurfaceFormat());
    if (!m_viewport->IsValid()) {
        return false;
    }

    m_context = std::make_unique<EditorContext>(*m_world, m_catalog);
    m_context->SetViewport(m_viewport.get());
    m_context->AddSystem([](World& world, f32 delta) { UpdateSpin(world, delta); });
    LoadDemoScene();

    // ImGui: context, theme, fonts, platform glue, WebGPU renderer.
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable | ImGuiConfigFlags_NavEnableKeyboard;
    io.ConfigWindowsMoveFromTitleBarOnly = true;
    io.ConfigDragClickToInputText = true;
    const f32 dpi = std::clamp(platform::DevicePixelRatio(), 1.0f, 3.0f);
    EditorTheme::Apply(dpi);
    EditorTheme::LoadFonts("/editor/fonts", dpi);
    m_platform.Init(m_width, m_height);
    ImGui_ImplWGPU_InitInfo init;
    init.Device = device.Get();
    init.NumFramesInFlight = 3;
    init.RenderTargetFormat = static_cast<WGPUTextureFormat>(m_gpu.SurfaceFormat());
    if (!ImGui_ImplWGPU_Init(&init)) {
        return false;
    }
    m_imguiReady = true;

    RegisterBuiltinPanels(m_panels, m_log);
    m_shell = std::make_unique<EditorShell>(*m_context, m_panels);
    m_shell->SetActions({[this] { NewScene(); }, [this] { LoadDemoScene(); }});
    m_shell->LoadLayout();
    CreateBrandTexture();
    if (platform::QueryParameter("selftest") == "1") {
        m_selfTest = std::make_unique<EditorSelfTest>();
        VT_LOG_INFO("editor selftest: starting");
    }
    return true;
}

void EditorApp::CreateBrandTexture() {
    NativeFileReader reader;
    const std::optional<std::string> bytes = reader.ReadText("/editor/brand/verteron-mark-64.png");
    if (!bytes) {
        VT_LOG_WARN("editor: brand mark not found");
        return;
    }
    const ImageDecodeResult decoded = DecodeImage(*bytes, 4);
    if (!decoded.ok) {
        VT_LOG_WARN("editor: brand mark: {}", decoded.error);
        return;
    }
    const Image& image = decoded.image;
    wgpu::TextureDescriptor descriptor;
    descriptor.label = "editor brand mark";
    descriptor.size = {image.width, image.height, 1};
    descriptor.format = wgpu::TextureFormat::RGBA8Unorm;
    descriptor.usage = wgpu::TextureUsage::TextureBinding | wgpu::TextureUsage::CopyDst;
    m_brandTexture = m_gpu.Device().CreateTexture(&descriptor);
    wgpu::TexelCopyTextureInfo destination;
    destination.texture = m_brandTexture;
    wgpu::TexelCopyBufferLayout layout;
    layout.bytesPerRow = image.width * 4;
    layout.rowsPerImage = image.height;
    m_gpu.Queue().WriteTexture(&destination, image.pixels.data(), image.pixels.size(), &layout, &descriptor.size);
    m_brandView = m_brandTexture.CreateView();
    m_shell->SetBrandTexture(static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(m_brandView.Get())));
}

void EditorApp::LoadDemoScene() {
    m_context->ReplaceScene([this](World& world) { m_demo.BuildEntities(world, m_catalog); });
    m_context->SetStatus("Demo scene loaded");
    RequestRedraw();
}

void EditorApp::NewScene() {
    m_context->ReplaceScene([this](World& world) {
        // A minimal lit scene: a sun-like directional light and a ground plate.
        const Entity light = world.Create();
        world.Add(light, Name{"Directional Light"});
        LocalTransform transform;
        transform.position = glm::vec3(0, 6, 0);
        transform.rotation = glm::quatLookAt(glm::normalize(glm::vec3(0.3f, -1.0f, -0.4f)), glm::vec3(0, 0, -1));
        world.Add(light, transform);
        Light directional;
        directional.type = static_cast<u32>(LightType::Directional);
        directional.intensity = 2.0f;
        directional.castShadows = true;
        world.Add(light, directional);
        const Entity ground = world.Create();
        world.Add(ground, Name{"Ground"});
        LocalTransform plate;
        plate.position = glm::vec3(0, -0.25f, 0);
        plate.scale = glm::vec3(20.0f, 0.5f, 20.0f);
        world.Add(ground, plate);
        world.Add(ground, MeshRenderer{m_demo.BoxMesh(), m_demo.DefaultMaterial(), true});
    });
    m_context->SetStatus("New scene");
    RequestRedraw();
}

bool EditorApp::Frame(const FrameInfo& frame) {
    switch (m_gpu.State()) {
    case GpuState::Ready:
        break;
    case GpuState::Failed:
    case GpuState::Lost:
        if (!m_failureReported) {
            m_failureReported = true;
            ShowPageError(m_gpu.State() == GpuState::Lost ? "The GPU device was lost." : m_gpu.FailureReason());
        }
        return true;
    default:
        return true;
    }
    if (!m_gpu.FirstError().empty()) {
        if (!m_failureReported) {
            m_failureReported = true;
            ShowPageError("WebGPU error: " + m_gpu.FirstError());
        }
        return true;
    }
    if (!m_resources && !CreateEditor()) {
        ShowPageError("Failed to create the editor (see the browser console for shader errors).");
        return false;
    }

    // Lazy redraw: build a frame only when something may have changed.
    const bool continuous = m_shell->WantsContinuousRedraw() || m_viewport->Busy() || m_selfTest != nullptr;
    m_now = frame.timeSeconds;
    if (!continuous && m_redrawFrames == 0 && m_now >= m_redrawUntil) {
        m_resources->CollectGarbage();
        return true;
    }
    if (m_redrawFrames > 0) {
        --m_redrawFrames;
    }

    // Gameplay (Play mode), then the scene upload.
    m_context->Tick(frame.deltaSeconds);
    const SceneSyncStats stats = m_sync->Sync();
    const bool lightsChanged = m_lights->Sync(*m_sync);
    const bool sceneChanged = stats.changedSlots > 0 || stats.hierarchyChanged;
    if (sceneChanged) {
        m_context->MarkSceneChanged();
    }

    // UI.
    m_platform.NewFrame(frame.deltaSeconds);
    ImGui_ImplWGPU_NewFrame();
    ImGui::NewFrame();
    m_shell->SetDeviceStatus("WebGPU · " + std::to_string(m_gpu.Width()) + "×" + std::to_string(m_gpu.Height()), true);
    m_shell->Draw();
    if (m_selfTest && !m_selfTest->Step(*m_context)) {
        m_selfTest.reset();
    }
    ImGui::Render();
    m_platform.UpdateCursor();
    m_shell->SaveLayoutIfNeeded();

    // GPU: the viewport image (if anything changed), then the UI into the surface.
    const wgpu::Texture target = m_gpu.AcquireSurfaceTexture();
    if (!target) {
        RequestRedraw(1);
        return true;
    }
    const wgpu::CommandEncoder encoder = m_gpu.Device().CreateCommandEncoder();
    ViewportFrame viewportFrame;
    viewportFrame.seconds = static_cast<f32>(frame.timeSeconds);
    viewportFrame.delta = frame.deltaSeconds;
    viewportFrame.sceneChanged = sceneChanged;
    viewportFrame.lightsChanged = lightsChanged;
    if (m_viewport->Render(encoder, *m_context, viewportFrame)) {
        RequestRedraw(2); // the UI shows the new image next frame; statistics follow
    }
    wgpu::RenderPassColorAttachment color;
    color.view = target.CreateView();
    color.loadOp = wgpu::LoadOp::Clear;
    color.storeOp = wgpu::StoreOp::Store;
    color.clearValue = {0.043, 0.051, 0.071, 1.0};
    wgpu::RenderPassDescriptor pass;
    pass.label = "editor ui";
    pass.colorAttachmentCount = 1;
    pass.colorAttachments = &color;
    const wgpu::RenderPassEncoder ui = encoder.BeginRenderPass(&pass);
    ImGui_ImplWGPU_RenderDrawData(ImGui::GetDrawData(), ui.Get());
    ui.End();
    const wgpu::CommandBuffer commands = encoder.Finish();
    m_resources->Submit(&commands, 1);
    m_viewport->AfterSubmit();
    m_viewport->EndFrame();
    m_gpu.Present();
    m_resources->CollectGarbage();
    ++m_drawnFrames;

    if (!m_loggedReady && m_drawnFrames >= 3 && m_viewport->HasImage()) {
        m_loggedReady = true;
        VT_LOG_INFO("editor: ready ({} entities, {} panels, {} renderables)", m_world->EntityCount(),
                    m_panels.Entries().size(), m_renderer->RenderableCount());
        vt_editor_ready();
    }
    return true;
}

void EditorApp::OnEvent(const Event& event) {
    std::visit(
        [this](const auto& e) {
            if constexpr (std::is_same_v<std::decay_t<decltype(e)>, ResizeEvent>) {
                m_width = std::max(e.width, 1u);
                m_height = std::max(e.height, 1u);
                m_gpu.Resize(m_width, m_height);
            }
        },
        event);
    if (m_imguiReady) {
        m_platform.OnEvent(event);
    }
    RequestRedraw();
    KeepRedrawing();
}

void EditorApp::Shutdown() {
    if (m_imguiReady) {
        m_shell.reset();
        m_panels.Clear();
        ImGui_ImplWGPU_Shutdown();
        m_platform.Shutdown();
        ImGui::DestroyContext();
        m_imguiReady = false;
    }
    m_selfTest.reset();
    m_context.reset();
    m_viewport.reset();
    m_brandView = nullptr;
    if (m_brandTexture) {
        m_resources->Retire(std::move(m_brandTexture));
    }
    if (m_uploader) {
        for (AssetCatalog::Model& model : m_catalog.Models()) {
            m_uploader->Release(model.model);
        }
        m_catalog.Clear();
        m_uploader.reset();
    }
    m_renderer.reset();
    m_shaders.reset();
    m_resources.reset();
    m_lights.reset();
    m_sync.reset();
    m_world.reset();
    m_gpu.Shutdown();
}

} // namespace vt::editor
