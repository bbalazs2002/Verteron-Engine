#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <map>

#include "ecs/ComponentRegistry.h"
#include "geometry/curves/CurveFile.h"
#include "geometry/curves/GeometryLibrary.h"
#include "geometry/curves/Nurbs.h"
#include "project/ProjectGeometry.h"
#include "scene/CurveDraws.h"
#include "scene/SceneComponents.h"

namespace vt {
namespace {

CurveData Line(f64 length) {
    CurveData curve;
    curve.kind = CurveKind::Polyline;
    curve.points = {{0, 0, 0, 1}, {length, 0, 0, 1}};
    return curve;
}

SurfaceData Plate() {
    SurfaceData surface;
    surface.kind = SurfaceKind::Bezier;
    surface.size = {2, 2};
    surface.points = {{0, 0, 0, 1}, {1, 0, 0, 1}, {0, 0, 1, 1}, {1, 0, 1, 1}};
    return surface;
}

// Stands in for GpuGeometry: hands out mesh ids for the surfaces it has seen.
class FakeMeshes final : public ISurfaceMeshes {
public:
    void SyncGeometry(const GeometryLibrary& library) override {
        ++syncs;
        std::erase_if(meshes, [&](const auto& entry) { return library.Surface(entry.first) == nullptr; });
        for (const u32 id : library.SurfaceIds()) {
            if (!meshes.contains(id)) {
                meshes[id] = next++;
            }
        }
    }
    std::optional<u32> SurfaceMesh(u32 surface) const override {
        const auto it = meshes.find(surface);
        return it == meshes.end() ? std::nullopt : std::optional<u32>(it->second);
    }
    std::map<u32, u32> meshes;
    u32 next = 100;
    int syncs = 0;
};

TEST(GeometryLibrary, AddUpdateRemove) {
    GeometryLibrary library;
    const u64 start = library.Revision();
    const u32 a = library.AddCurve("a", Line(2.0));
    const u32 b = library.AddCurve("b", Line(5.0));
    ASSERT_EQ(a, 1u);
    ASSERT_EQ(b, 2u);
    EXPECT_GT(library.Revision(), start);
    EXPECT_NEAR(library.Curve(b)->arcLength.Length(), 5.0, 1e-12);
    const u32 version = library.Curve(a)->version;
    EXPECT_TRUE(library.UpdateCurve(a, Line(3.0)));
    EXPECT_NE(library.Curve(a)->version, version);
    EXPECT_NEAR(library.Curve(a)->arcLength.Length(), 3.0, 1e-12);
    EXPECT_EQ(library.FindCurve("b"), b);

    CurveData broken = Line(1.0);
    broken.points.pop_back();
    EXPECT_FALSE(library.UpdateCurve(a, broken)); // refused, the old data stays
    EXPECT_NEAR(library.Curve(a)->arcLength.Length(), 3.0, 1e-12);
    EXPECT_EQ(library.AddCurve("c", broken), 0u);

    library.RemoveCurve(a);
    EXPECT_EQ(library.Curve(a), nullptr);
    EXPECT_EQ(library.CurveIds(), std::vector<u32>{b});
    EXPECT_EQ(library.AddCurve("d", Line(1.0)), 3u); // ids are not reused

    const u32 plate = library.AddSurface("plate", Plate());
    EXPECT_EQ(plate, 1u);
    EXPECT_EQ(library.SurfaceIds(), std::vector<u32>{plate});
}

class ProjectGeometryTest : public ::testing::Test {
protected:
    void SetUp() override {
        root = std::filesystem::temp_directory_path() / "vt_project_geometry_test";
        std::filesystem::remove_all(root);
        std::filesystem::create_directories(root / "assets" / "track");
    }
    void TearDown() override { std::filesystem::remove_all(root); }
    void Write(const std::string& path, const std::string& text) {
        std::ofstream(root / path, std::ios::binary) << text;
    }

    std::filesystem::path root;
    GeometryLibrary library;
    FakeMeshes meshes;
    AssetCatalog catalog;
};

TEST_F(ProjectGeometryTest, LoadsUpdatesAndRemovesFiles) {
    Write("assets/track/Main.vtcurve", WriteCurveFile(Line(4.0)));
    Write("assets/Hill.vtsurface", WriteSurfaceFile(Plate()));
    Write("assets/track/Broken.vtcurve", "{\"format\": \"verteron.curve\"}");
    Write("assets/notes.txt", "not geometry");
    ProjectGeometry project(library, meshes, catalog, root.string());
    const ProjectGeometryResult loaded = project.LoadAll();
    EXPECT_EQ(loaded.loaded.size(), 2u);
    EXPECT_EQ(loaded.failed, std::vector<std::string>{"assets/track/Broken.vtcurve"});

    const std::optional<u32> curve = catalog.FindCurve("assets/track/Main.vtcurve");
    ASSERT_TRUE(curve.has_value());
    EXPECT_NEAR(library.Curve(*curve)->arcLength.Length(), 4.0, 1e-12);
    const std::optional<u32> hill = catalog.FindMesh("assets/Hill.vtsurface");
    ASSERT_TRUE(hill.has_value());
    EXPECT_EQ(*hill, 100u);
    EXPECT_EQ(catalog.FindAsset(AssetKind::Curve, "assets/track/Main.vtcurve"), curve);

    // A changed file keeps its id (scene references stay valid).
    Write("assets/track/Main.vtcurve", WriteCurveFile(Line(7.0)));
    const ProjectGeometryResult changed = project.Update({"assets/track/Main.vtcurve", "assets/other.obj"});
    EXPECT_EQ(changed.loaded, std::vector<std::string>{"assets/track/Main.vtcurve"});
    EXPECT_EQ(catalog.FindCurve("assets/track/Main.vtcurve"), curve);
    EXPECT_NEAR(library.Curve(*curve)->arcLength.Length(), 7.0, 1e-12);

    // A deleted file is removed with its names.
    std::filesystem::remove(root / "assets" / "Hill.vtsurface");
    const ProjectGeometryResult removed = project.Update({"assets/Hill.vtsurface"});
    EXPECT_EQ(removed.removed, std::vector<std::string>{"assets/Hill.vtsurface"});
    EXPECT_FALSE(catalog.FindMesh("assets/Hill.vtsurface").has_value());
    EXPECT_TRUE(library.SurfaceIds().empty());
    EXPECT_TRUE(meshes.meshes.empty());

    project.ReleaseAll();
    EXPECT_TRUE(library.CurveIds().empty());
    EXPECT_TRUE(catalog.Curves().empty());
}

TEST(CurveDraws, CollectsRenderersWithWorldMatrices) {
    ComponentRegistry registry;
    RegisterSceneComponents(registry);
    World world(registry);
    const Entity parent = world.Create();
    world.Add(parent, LocalTransform{glm::vec3(10, 0, 0), glm::quat(1, 0, 0, 0), glm::vec3(1.0f)});
    const Entity child = world.Create();
    world.Add(child, LocalTransform{glm::vec3(0, 2, 0), glm::quat(1, 0, 0, 0), glm::vec3(1.0f)});
    world.Add(child, Parent{parent});
    CurveRenderer visible;
    visible.curve = 3;
    visible.visibleInGame = true;
    world.Add(child, visible);
    const Entity editorOnly = world.Create();
    world.Add(editorOnly, LocalTransform{});
    CurveRenderer hidden;
    hidden.curve = 4;
    world.Add(editorOnly, hidden);
    const Entity none = world.Create();
    world.Add(none, LocalTransform{});
    world.Add(none, CurveRenderer{});

    std::vector<CurveDraw> draws;
    CollectCurveDraws(world, false, draws);
    EXPECT_EQ(draws.size(), 2u); // curve 0 is skipped
    CollectCurveDraws(world, true, draws);
    ASSERT_EQ(draws.size(), 1u);
    EXPECT_EQ(draws[0].curve, 3u);
    EXPECT_FLOAT_EQ(draws[0].world[3][0], 10.0f);
    EXPECT_FLOAT_EQ(draws[0].world[3][1], 2.0f);

    // Hidden: the editor view skips curves hidden in the editor, the game view those hidden in the game.
    world.Add(child, Visibility{false, true});
    world.Add(editorOnly, Visibility{true, false});
    CollectCurveDraws(world, true, draws, VisibilityView::Game);
    EXPECT_TRUE(draws.empty());
    CollectCurveDraws(world, false, draws, VisibilityView::Editor);
    ASSERT_EQ(draws.size(), 1u);
    EXPECT_EQ(draws[0].curve, 3u);
}

// The GPU evaluators (engine/shaders/geometry/nurbs.wgsl) compute first derivatives from the basis of one
// degree lower; this checks that formula against The NURBS Book A2.3.
TEST(Curves, LowerDegreeDerivativeFormulaMatches) {
    const u32 degree = 4;
    const std::vector<f64> knots{0, 0, 0, 0, 0, 0.2, 0.2, 0.45, 0.7, 1, 1, 1, 1, 1};
    const u32 count = static_cast<u32>(knots.size()) - degree - 1;
    for (const f64 t : {0.0, 0.1, 0.2, 0.3, 0.5, 0.69, 0.95, 1.0}) {
        const u32 span = FindKnotSpan(count, degree, t, knots);
        std::vector<f64> reference(2 * (degree + 1));
        BasisFunctionDerivatives(span, t, degree, 1, knots, reference);
        std::vector<f64> lower(degree);
        BasisFunctions(span, t, degree - 1, knots, lower);
        for (u32 j = 0; j <= degree; ++j) {
            const u32 k = span - degree + j;
            const f64 a = j >= 1 && knots[k + degree] != knots[k] ? lower[j - 1] / (knots[k + degree] - knots[k]) : 0.0;
            const f64 b = j < degree && knots[k + degree + 1] != knots[k + 1] ? lower[j] / (knots[k + degree + 1] - knots[k + 1]) : 0.0;
            EXPECT_NEAR(degree * (a - b), reference[(degree + 1) + j], 1e-9) << "t=" << t << " j=" << j;
        }
    }
}

} // namespace
} // namespace vt
