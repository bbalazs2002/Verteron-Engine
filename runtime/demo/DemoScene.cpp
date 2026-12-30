#include "demo/DemoScene.h"

#include <algorithm>
#include <cmath>

#include <glm/gtc/quaternion.hpp>

#include "asset/FileReader.h"
#include "asset/ObjImporter.h"
#include "core/Log.h"
#include "geometry/PrimitiveShapes.h"
#include "geometry/curves/Interpolation.h"
#include "render/Conemap.h"
#include "scene/Particles.h"
#include "scene/SceneComponents.h"

namespace vt {

namespace {

// Material from an sRGB hex color (design tokens are sRGB).
MaterialDesc MakeMaterial(const char* name, u32 rgb, f32 specular, f32 shininess, f32 emission = 0.0f) {
    const glm::vec3 color(SrgbToLinear(static_cast<f32>((rgb >> 16) & 0xFF) / 255.0f),
                          SrgbToLinear(static_cast<f32>((rgb >> 8) & 0xFF) / 255.0f),
                          SrgbToLinear(static_cast<f32>(rgb & 0xFF) / 255.0f));
    MaterialDesc desc;
    desc.name = name;
    desc.diffuse = color;
    desc.specular = glm::vec3(specular);
    desc.shininess = shininess;
    desc.emission = color * emission;
    return desc;
}

// Brick wall heights: bevelled bricks in staggered rows with mortar grooves and a little surface noise.
std::vector<f32> BrickHeights(u32 size) {
    std::vector<f32> heights(static_cast<usize>(size) * size);
    const f32 rows = 4.0f;
    const f32 columns = 2.0f;
    for (u32 y = 0; y < size; ++y) {
        for (u32 x = 0; x < size; ++x) {
            const f32 v = (static_cast<f32>(y) + 0.5f) / static_cast<f32>(size) * rows;
            const f32 row = std::floor(v);
            const f32 u = (static_cast<f32>(x) + 0.5f) / static_cast<f32>(size) * columns +
                          (static_cast<i32>(row) % 2 == 0 ? 0.0f : 0.5f);
            const f32 fu = u - std::floor(u);
            const f32 fv = v - row;
            const f32 edge = std::min(std::min(fu, 1.0f - fu) * 2.0f, std::min(fv, 1.0f - fv)); // to the mortar
            const f32 bevel = std::clamp((edge - 0.03f) / 0.08f, 0.0f, 1.0f);
            // Gentle, low-frequency unevenness of the brick faces (periods of 1/2 and 1/3 tile).
            const f32 tau = 6.2831853f;
            const f32 noise = 0.04f * std::sin((static_cast<f32>(x) / static_cast<f32>(size) * 2.0f + row * 0.37f) * tau) *
                              std::sin((static_cast<f32>(y) / static_cast<f32>(size) * 3.0f) * tau);
            heights[static_cast<usize>(y) * size + x] = std::clamp(0.1f + 0.8f * bevel + noise * bevel, 0.0f, 1.0f);
        }
    }
    return heights;
}

} // namespace

bool DemoScene::CreateAssets(SceneRenderer& renderer, GpuResources& resources, const wgpu::Device& device,
                             MaterialTable& materials, ModelUploader& uploader, AssetCatalog& catalog,
                             GeometryLibrary& geometry, const DemoSceneOptions& options) {
    const MeshUploadResult sphere = renderer.Meshes().AddMesh(CreateUvSphere(0.5f, 40, 20));
    const MeshUploadResult box = renderer.Meshes().AddMesh(CreateBox());
    if (!sphere.ok || !box.ok) {
        VT_LOG_ERROR("demo meshes: {}{}", sphere.error, box.error);
        return false;
    }
    m_sphere = sphere.primitives[0];
    m_box = box.primitives[0];
    catalog.SetMeshName(m_sphere, "Sphere");
    catalog.SetMeshName(m_box, "Cube");

    auto add = [&](const MaterialDesc& desc) {
        const u32 id = materials.Add(desc);
        catalog.SetMaterialName(id, desc.name);
        return id;
    };
    m_default = add(MakeMaterial("Default", 0xb4bcc8, 0.3f, 32.0f));
    m_sun = add(MakeMaterial("Sun", 0xf59e0b, 0.0f, 1.0f, 1.0f)); // beam, emissive
    m_planets[0] = add(MakeMaterial("Particle", 0x7c6cf0, 0.5f, 48.0f));
    m_planets[1] = add(MakeMaterial("Sky", 0x38bdf8, 0.6f, 64.0f));
    m_planets[2] = add(MakeMaterial("Green", 0x4ade80, 0.3f, 24.0f));
    m_planets[3] = add(MakeMaterial("Pink", 0xf472b6, 0.4f, 32.0f));
    m_planets[4] = add(MakeMaterial("Pearl", 0xe2e8f0, 0.2f, 16.0f));
    m_moon = add(MakeMaterial("Moon", 0x8b95a7, 0.1f, 8.0f));

    const u32 brickRelief = CreateBrickRelief(renderer, resources, device, options.verifyConemap);
    MaterialDesc brick = MakeMaterial("Brick (cone step)", 0x8a5a44, 0.25f, 24.0f);
    brick.reliefScale = 0.06f;
    brick.uvScale = 7.0f;
    m_ground = add(brick);
    materials.SetReliefLayer(m_ground, brickRelief);
    // The same height map with linear search instead of cone stepping (Architecture 7.6 relief modes).
    MaterialDesc pedestal = MakeMaterial("Brick (linear search)", 0x9aa6bd, 0.3f, 32.0f); // text-muted token
    pedestal.reliefMode = ReliefMode::LinearSearch;
    pedestal.reliefScale = 0.08f;
    pedestal.uvScale = 1.0f;
    m_pedestal = add(pedestal);
    materials.SetReliefLayer(m_pedestal, brickRelief, 32);

    CreateGeometry(renderer, resources, device, catalog, geometry, options.verifyGeometry);

    catalog.AddPrototype({"Cube", m_box, m_default});
    catalog.AddPrototype({"Sphere", m_sphere, m_default});
    return LoadColumn(renderer, resources, device, uploader, catalog);
}

u32 DemoScene::CreateBrickRelief(SceneRenderer& renderer, GpuResources& resources, const wgpu::Device& device,
                                 bool verify) {
    const u32 size = renderer.Conemaps().LayerSize();
    std::vector<f32> heights = BrickHeights(size);
    const wgpu::CommandEncoder encoder = device.CreateCommandEncoder();
    const ConemapOptions options{.conservative = true, .wrap = true}; // the brick pattern tiles
    const u32 layer = renderer.Conemaps().Add(encoder, heights, options);
    if (verify) {
        // Verify the WGSL generator against the CPU reference on this very map.
        renderer.Conemaps().Readback(encoder, layer, [heights, size, options](std::vector<f32> gpu) {
            const std::vector<f32> reference = GenerateConemap(heights, size, size, options);
            f32 maxHeightError = 0.0f;
            f32 maxTangentError = 0.0f;
            u32 unsafe = 0;
            for (usize i = 0; i < reference.size(); ++i) {
                maxHeightError = std::max(maxHeightError, std::abs(gpu[i * 2] - heights[i]));
                const f32 tangent = gpu[i * 2 + 1];
                maxTangentError =
                    std::max(maxTangentError, std::abs(tangent - reference[i]) / std::max(reference[i], 1e-3f));
                unsafe += tangent > reference[i] ? 1u : 0u; // a wider cone than the reference would be unsafe
            }
            if (unsafe == 0 && maxHeightError < 2e-3f && maxTangentError < 4e-3f) {
                VT_LOG_INFO("conemap: GPU matches CPU reference ({}x{}, max height error {}, max tangent error {})",
                            size, size, maxHeightError, maxTangentError);
            } else {
                VT_LOG_ERROR("conemap: GPU differs from CPU reference ({} unsafe texels, max height error {}, max "
                             "tangent error {})",
                             unsafe, maxHeightError, maxTangentError);
            }
        });
    }
    const wgpu::CommandBuffer commands = encoder.Finish();
    resources.Submit(&commands, 1);
    if (verify) {
        renderer.Conemaps().BeginReadbacks();
    }
    return layer;
}

void DemoScene::CreateGeometry(SceneRenderer& renderer, GpuResources& resources, const wgpu::Device& device,
                               AssetCatalog& catalog, GeometryLibrary& geometry, bool verify) {
    // A dune: a B-spline surface through a 6x6 grid of heights (local space, 7 x 7 units).
    std::vector<glm::dvec3> grid;
    for (int j = 0; j < 6; ++j) {
        for (int i = 0; i < 6; ++i) {
            const f64 x = -3.5 + 1.4 * i;
            const f64 z = -3.5 + 1.4 * j;
            grid.push_back({x, 1.6 * std::exp(-(x * x + z * z) / 5.0) + 0.25 * std::sin(1.3 * x) * std::cos(0.9 * z), z});
        }
    }
    SurfaceData dune;
    dune.resolution = {48, 48};
    std::string error;
    u32 duneId = 0;
    if (InterpolateSurface(grid, {6, 6}, SurfaceKind::BSpline, {3, 3}, {false, false}, Parametrization::ChordLength,
                           dune, error)) {
        duneId = geometry.AddSurface("Dune", dune);
    } else {
        VT_LOG_ERROR("demo: dune surface: {}", error);
    }
    // A closed track around the scene: a periodic cubic B-spline through 10 points just above the ground.
    std::vector<glm::dvec3> loop;
    for (int i = 0; i < 10; ++i) {
        const f64 angle = 6.283185307179586 * i / 10.0;
        const f64 wobble = 1.0 + 0.12 * std::sin(3.0 * angle);
        loop.push_back({11.5 * wobble * std::cos(angle), 0.35 + 0.25 * std::sin(2.0 * angle), 9.0 * wobble * std::sin(angle)});
    }
    CurveData track;
    track.samples = 256;
    if (InterpolateCurve(loop, 3, Parametrization::Centripetal, true, track, error)) {
        m_track = geometry.AddCurve("Orbit Track", track);
        if (m_track != 0) {
            catalog.SetCurveName(m_track, "Orbit Track");
        }
    } else {
        VT_LOG_ERROR("demo: track curve: {}", error);
    }
    renderer.Geometry().Sync(geometry);
    m_duneMesh = duneId != 0 ? renderer.Geometry().SurfacePrimitive(duneId) : std::nullopt;
    if (m_duneMesh) {
        catalog.SetMeshName(*m_duneMesh, "Dune");
    }
    if (!verify || !m_duneMesh) {
        return;
    }
    // Evaluate now and compare the GPU vertices with the CPU reference (the WGSL port of Nurbs.cpp).
    const wgpu::CommandEncoder encoder = device.CreateCommandEncoder();
    {
        const wgpu::ComputePassEncoder pass = encoder.BeginComputePass();
        renderer.Geometry().Evaluate(pass);
        pass.End();
    }
    const SurfaceAsset& asset = *geometry.Surface(duneId);
    const NurbsSurface nurbs = asset.nurbs;
    const glm::uvec2 resolution = asset.data.resolution;
    renderer.Geometry().ReadbackSurface(encoder, duneId, [nurbs, resolution](std::vector<PackedVertex> gpu) {
        if (gpu.size() != static_cast<usize>(resolution.x) * resolution.y) {
            VT_LOG_ERROR("geometry: GPU surface readback has {} vertices, expected {}", gpu.size(), resolution.x * resolution.y);
            return;
        }
        f64 maxPosition = 0.0;
        f64 minNormalDot = 1.0;
        for (u32 j = 0; j < resolution.y; ++j) {
            for (u32 i = 0; i < resolution.x; ++i) {
                const f64 fu = static_cast<f64>(i) / (resolution.x - 1);
                const f64 fv = static_cast<f64>(j) / (resolution.y - 1);
                const SurfaceSample reference = EvaluateSurface(nurbs, nurbs.start.x + fu * (nurbs.end.x - nurbs.start.x),
                                                                nurbs.start.y + fv * (nurbs.end.y - nurbs.start.y));
                const PackedVertex& v = gpu[static_cast<usize>(j) * resolution.x + i];
                const glm::dvec3 position(v.position[0], v.position[1], v.position[2]);
                const glm::dvec3 normal(v.normal[0], v.normal[1], v.normal[2]);
                maxPosition = std::max(maxPosition, glm::distance(position, reference.position));
                minNormalDot = std::min(minNormalDot, glm::dot(normal, reference.normal));
            }
        }
        if (maxPosition < 1e-3 && minNormalDot > 0.999) {
            VT_LOG_INFO("geometry: GPU surface matches CPU reference ({}x{}, max position error {}, min normal dot {})",
                        resolution.x, resolution.y, maxPosition, minNormalDot);
        } else {
            VT_LOG_ERROR("geometry: GPU surface differs from CPU reference (max position error {}, min normal dot {})",
                         maxPosition, minNormalDot);
        }
    });
    const wgpu::CommandBuffer commands = encoder.Finish();
    resources.Submit(&commands, 1);
    renderer.Geometry().BeginReadbacks();
}

bool DemoScene::LoadColumn(SceneRenderer& renderer, GpuResources& resources, const wgpu::Device& device,
                           ModelUploader& uploader, AssetCatalog& catalog) {
    // The OBJ asset path: import (OBJ + MTL), upload meshes, materials and the MTL `disp` height map
    // (decoded, resampled and turned into a cone map). The files are embedded under /assets (runtime/assets,
    // generated by tools/generate_demo_assets.py).
    (void)renderer;
    NativeFileReader files;
    const std::optional<std::string> obj = files.ReadText("/assets/column.obj");
    if (!obj) {
        VT_LOG_ERROR("demo: /assets/column.obj is missing");
        return false;
    }
    const ObjImportResult imported = ObjImporter::Import(*obj, "/assets", &files);
    if (!imported.success) {
        VT_LOG_ERROR("demo: column.obj: {}", imported.error);
        return false;
    }
    const wgpu::CommandEncoder encoder = device.CreateCommandEncoder();
    ModelUploadResult uploaded = uploader.Upload(imported.model, "/assets", &files, encoder);
    const wgpu::CommandBuffer commands = encoder.Finish();
    resources.Submit(&commands, 1);
    for (const std::string& warning : imported.model.warnings) {
        VT_LOG_WARN("demo: column.obj: {}", warning);
    }
    for (const std::string& warning : uploaded.warnings) {
        VT_LOG_WARN("demo: column upload: {}", warning);
    }
    if (!uploaded.ok) {
        VT_LOG_ERROR("demo: column upload: {}", uploaded.error);
        return false;
    }
    for (usize i = 0; i < uploaded.model.parts.size(); ++i) {
        const GpuModel::Part& part = uploaded.model.parts[i];
        catalog.SetMeshName(part.primitive, "column/" + part.name + "." + std::to_string(i));
    }
    for (usize i = 0; i < imported.model.materials.size() && i < uploaded.model.materials.size(); ++i) {
        catalog.SetMaterialName(uploaded.model.materials[i], "column/" + imported.model.materials[i].name);
    }
    VT_LOG_INFO("model: column.obj, {} parts, {} materials, {} relief maps", uploaded.model.parts.size(),
                uploaded.model.materials.size(), uploaded.model.reliefLayers.size());
    catalog.AddModel({"Column", "/assets/column.obj", std::move(uploaded.model)});
    return true;
}

void DemoScene::BuildEntities(World& world, const AssetCatalog& catalog) const {
    auto node = [&](const char* name, glm::vec3 position, f32 scale, Entity parent) {
        const Entity e = world.Create();
        world.Add(e, LocalTransform{position, glm::quat(1, 0, 0, 0), glm::vec3(scale)});
        world.Add(e, Name{name});
        if (!parent.IsNull()) {
            world.Add(e, Parent{parent});
        }
        return e;
    };
    auto renderable = [&](Entity e, u32 mesh, u32 material) {
        world.Add(e, MeshRenderer{mesh, material});
        return e;
    };
    auto spin = [&](Entity e, glm::vec3 axis, f32 speed) { world.Add(e, Spin{glm::normalize(axis), speed}); };

    // The sun: an emissive sphere with a point light (cube shadows) inside; the sphere itself casts no shadow,
    // otherwise it would block its own light. It hovers above the orbital plane so that the planets' shadows
    // fall onto the ground.
    const Entity sun = renderable(node("Sun", {0, 4.0f, 0}, 1.6f, kNullEntity), m_sphere, m_sun);
    world.Get<MeshRenderer>(sun)->castShadows = false;
    Light sunLight{static_cast<u32>(LightType::Point), {1.0f, 0.86f, 0.62f}, 100.0f, 40.0f, 0.0f, 0.0f};
    sunLight.castShadows = true;
    world.Add(sun, sunLight);
    spin(sun, {0, 1, 0}, 0.3f);
    // Solar flares: glowing GPU particles rising from the sun's surface (additive, HDR colours above 1).
    const Entity flares = node("Sun Flares", {0, 0, 0}, 1.0f, sun);
    ParticleEmitter flare;
    flare.rate = 90.0f;
    flare.maxParticles = 400;
    flare.lifetimeMin = 0.8f;
    flare.lifetimeMax = 2.2f;
    flare.speedMin = 0.2f;
    flare.speedMax = 0.7f;
    flare.spreadDegrees = 180.0f;
    flare.shapeRadius = 0.55f;
    flare.acceleration = {0.0f, 0.35f, 0.0f};
    flare.drag = 0.4f;
    flare.startSize = 0.4f;
    flare.endSize = 0.05f;
    flare.startColor = {4.0f, 2.0f, 0.5f, 1.0f};
    flare.endColor = {1.6f, 0.3f, 0.05f, 0.0f};
    world.Add(flares, flare);
    // Key light from above with cascaded shadows onto the ground plane.
    const Entity key = node("Key Light", {0, 0, 0}, 1.0f, kNullEntity);
    world.Get<LocalTransform>(key)->rotation =
        glm::quatLookAt(glm::normalize(glm::vec3(0.35f, -1.0f, -0.3f)), glm::vec3(0, 0, -1));
    Light keyLight{static_cast<u32>(LightType::Directional), {0.85f, 0.9f, 1.0f}, 0.9f, 0.0f, 0.0f, 0.0f};
    keyLight.castShadows = true;
    world.Add(key, keyLight);
    // Spot light (sky blue) with a shadow tile.
    const Entity spot = node("Spot Light", {-6.0f, 5.0f, 3.0f}, 1.0f, kNullEntity);
    world.Get<LocalTransform>(spot)->rotation =
        glm::quatLookAt(glm::normalize(glm::vec3(-3.0f, -3.2f, 0.0f) - glm::vec3(-6.0f, 5.0f, 3.0f)),
                        glm::vec3(0, 1, 0));
    Light spotLight{static_cast<u32>(LightType::Spot), {0.22f, 0.74f, 0.97f}, 40.0f, 30.0f, 22.0f, 32.0f};
    spotLight.castShadows = true;
    world.Add(spot, spotLight);
    // Ground plane that receives the shadows.
    const Entity ground = renderable(node("Ground", {0, -3.4f, -1.0f}, 1.0f, kNullEntity), m_box, m_ground);
    world.Get<LocalTransform>(ground)->scale = glm::vec3(34.0f, 0.2f, 26.0f);
    // A pedestal with linear-search relief.
    const Entity plinth = renderable(node("Pedestal", {-6.0f, -1.3f, 3.0f}, 1.0f, kNullEntity), m_box, m_pedestal);
    world.Get<LocalTransform>(plinth)->scale = glm::vec3(4.0f, 4.0f, 3.0f);
    // Hidden behind the pedestal as seen from the camera: occlusion culling must drop it (CI checks the
    // visible count).
    renderable(node("Hidden Probe", {-6.3f, -2.9f, 0.8f}, 0.6f, kNullEntity), m_sphere, m_planets[3]);
    // Small point lights around the ground: each touches only a few clusters (forward+).
    const glm::vec3 accents[] = {{0.49f, 0.42f, 0.94f}, {0.22f, 0.74f, 0.97f}, {0.29f, 0.87f, 0.5f},
                                 {0.96f, 0.45f, 0.71f}};
    for (int i = 0; i < 8; ++i) {
        const f32 angle = 6.2831853f * (static_cast<f32>(i) + 0.5f) / 8.0f;
        const std::string name = "Lamp " + std::to_string(i + 1);
        const Entity lamp =
            node(name.c_str(), {10.0f * std::cos(angle), -2.8f, -1.0f + 8.0f * std::sin(angle)}, 1.0f, kNullEntity);
        world.Add(lamp, Light{static_cast<u32>(LightType::Point), accents[i % 4], 6.0f, 5.0f, 0.0f, 0.0f});
    }
    // Behind the camera: the culling pass must drop it (checked through the visible-count readback).
    renderable(node("Behind Camera", {0, 9.0f, 30.0f}, 1.0f, kNullEntity), m_sphere, m_planets[1]);

    for (int i = 0; i < 7; ++i) {
        // A pivot at the sun's position rotates; the planet sits at a distance on it.
        const std::string index = std::to_string(i + 1);
        const Entity pivot = node(("Orbit " + index).c_str(), {0, 0, 0}, 1.0f, kNullEntity);
        spin(pivot, glm::vec3(0.08f * static_cast<f32>(i % 3), 1, 0), 0.9f / (1.0f + 0.45f * static_cast<f32>(i)));
        const f32 distance = 2.4f + 1.15f * static_cast<f32>(i);
        const Entity planet = renderable(node(("Planet " + index).c_str(), {distance, 0, 0},
                                              0.45f + 0.07f * static_cast<f32>(i % 3), pivot),
                                         m_sphere, m_planets[i % 5]);
        spin(planet, {0.3f, 1, 0.2f}, 1.5f);
        for (int m = 0; m < i % 3 + 1; ++m) {
            const f32 angle = 6.2831853f * static_cast<f32>(m) / static_cast<f32>(i % 3 + 1);
            const std::string moon = "Moon " + index + "." + std::to_string(m + 1);
            const Entity moonPivot = node((moon + " Orbit").c_str(), {0, 0, 0}, 1.0f, planet);
            spin(moonPivot, {0, 1, 0}, 2.0f + 0.5f * static_cast<f32>(m));
            renderable(node(moon.c_str(), {1.4f * std::cos(angle), 0.2f, 1.4f * std::sin(angle)}, 0.35f, moonPivot),
                       m_box, m_moon);
        }
    }

    // The column, through the OBJ asset path (catalog model).
    for (const AssetCatalog::Model& model : catalog.Models()) {
        if (model.name == "Column") {
            ModelInstanceOptions options;
            options.transform.position = {5.5f, -3.3f, 4.0f};
            const Entity root = InstantiateModel(world, model.model, options);
            world.Add(root, Name{"Column"});
        }
    }

    // The dune (a GPU-evaluated B-spline surface) and the track (a curve drawn as a line, also in the game).
    if (m_duneMesh) {
        renderable(node("Dune", {9.0f, -3.3f, -8.5f}, 1.0f, kNullEntity), *m_duneMesh, m_planets[2]);
    }
    if (m_track != 0) {
        const Entity track = node("Orbit Track", {0, -3.3f, -1.0f}, 1.0f, kNullEntity);
        CurveRenderer line;
        line.curve = m_track;
        line.color = {1.0f, 0.62f, 0.1f};
        line.widthPixels = 3.0f;
        line.visibleInGame = true;
        world.Add(track, line);
        // A rail swept along the track (rotation-minimizing frames) and a cube riding it at constant speed.
        const Entity rail = node("Track Rail", {0, -0.25f, 0}, 1.0f, track);
        CurveSweep sweep;
        sweep.curve = m_track;
        sweep.profile = 1; // rectangle
        sweep.width = 0.5f;
        sweep.height = 0.12f;
        sweep.material = m_planets[4];
        world.Add(rail, sweep);
        const Entity rider = renderable(node("Rider", {0, 0, 0}, 0.4f, track), m_box, m_planets[3]);
        PathFollower follower;
        follower.curve = m_track;
        follower.speed = 3.0f;
        world.Add(rider, follower);
    }

    // The game camera: the same view the runtime used before scenes had cameras.
    const Entity camera = world.Create();
    world.Add(camera, Name{"Camera"});
    const glm::vec3 eye(0.0f, 9.0f, 14.0f);
    world.Add(camera, LocalTransform{eye, glm::quatLookAt(glm::normalize(glm::vec3(0.0f, 0.0f, -1.5f) - eye),
                                                          glm::vec3(0, 1, 0)), glm::vec3(1.0f)});
    world.Add(camera, Camera{50.0f, 0.1f, 200.0f, true});
}

} // namespace vt
