#include "core/EditorSelfTest.h"

#include "core/Log.h"
#include "scene/SceneComponents.h"

namespace vt::editor {

namespace {
bool Near(glm::vec3 a, glm::vec3 b) {
    return glm::length(a - b) < 1e-3f;
}
} // namespace

Entity EditorSelfTest::Find(const World& world, std::string_view name) {
    Entity found;
    world.ForEachEntity([&](Entity e) {
        const Name* n = world.GetConst<Name>(e);
        if (found.IsNull() && n != nullptr && n->value.View() == name) {
            found = e;
        }
    });
    return found;
}

void EditorSelfTest::Check(bool condition, const std::string& what) {
    ++m_checks;
    if (!condition) {
        m_failures.push_back(what);
        VT_LOG_ERROR("editor selftest: check failed: {}", what);
    }
}

void EditorSelfTest::Finish() {
    m_finished = true;
    if (m_failures.empty()) {
        VT_LOG_INFO("editor selftest: passed ({} checks)", m_checks);
    } else {
        VT_LOG_ERROR("editor selftest: FAILED: {} of {} checks, first: {}", m_failures.size(), m_checks, m_failures.front());
    }
}

bool EditorSelfTest::Step(EditorContext& context) {
    if (m_finished) {
        return false;
    }
    World& world = context.GetWorld();
    switch (m_step) {
    case 0: { // selection
        const Entity planet = Find(world, "Planet 3");
        Check(!planet.IsNull(), "the demo scene has 'Planet 3'");
        if (planet.IsNull()) {
            Finish();
            return false;
        }
        context.GetSelection().Set(planet);
        Check(context.GetSelection().Primary() == planet, "selection holds the planet");
        break;
    }
    case 1: { // undoable edit
        const Entity planet = context.GetSelection().Primary();
        const LocalTransform before = *world.GetConst<LocalTransform>(planet);
        LocalTransform moved = before;
        moved.position += glm::vec3(0, 1.5f, 0);
        context.EditComponent(planet, moved, false, "Move");
        Check(Near(world.GetConst<LocalTransform>(planet)->position, moved.position), "edit applies");
        context.UndoLast();
        Check(Near(world.GetConst<LocalTransform>(planet)->position, before.position), "undo restores the edit");
        context.RedoLast();
        Check(Near(world.GetConst<LocalTransform>(planet)->position, moved.position), "redo reapplies the edit");
        context.UndoLast();
        break;
    }
    case 2: { // continuous edits merge into one undo step
        const Entity planet = context.GetSelection().Primary();
        const LocalTransform before = *world.GetConst<LocalTransform>(planet);
        usize size = 0;
        for (int i = 1; i <= 5; ++i) {
            LocalTransform dragged = before;
            dragged.position.x += 0.2f * static_cast<f32>(i);
            context.EditComponent(planet, dragged, true, "Move");
            if (i == 1) {
                size = context.Undo().Size(); // after the first step (a new command drops the redo entries)
            }
        }
        context.EndContinuousEdit();
        Check(context.Undo().Size() == size, "a drag is one undo step");
        context.UndoLast();
        Check(Near(world.GetConst<LocalTransform>(planet)->position, before.position), "undoing a drag restores the start");
        break;
    }
    case 3: { // duplicate
        m_entityCount = world.EntityCount();
        const Entity orbit = Find(world, "Orbit 3");
        context.GetSelection().Set(orbit);
        const usize subtree = context.Hierarchy().Subtree(orbit).size();
        context.DuplicateSelection();
        Check(world.EntityCount() == m_entityCount + subtree, "duplicate copies the subtree");
        const Entity copy = context.GetSelection().Primary();
        Check(copy != orbit && world.IsAlive(copy), "the copy is selected");
        context.UndoLast();
        Check(world.EntityCount() == m_entityCount && !world.IsAlive(copy), "undo removes the copy");
        break;
    }
    case 4: { // delete with restore
        const Entity orbit = Find(world, "Orbit 3");
        const Entity planet = Find(world, "Planet 3");
        context.GetSelection().Set(orbit);
        context.DeleteSelection();
        Check(!world.IsAlive(orbit) && !world.IsAlive(planet), "delete removes the subtree");
        context.UndoLast();
        Check(world.IsAlive(orbit) && world.IsAlive(planet), "undo restores the same entities");
        const Parent* parent = world.GetConst<Parent>(planet);
        Check(parent != nullptr && parent->entity == orbit, "restored hierarchy");
        Check(world.EntityCount() == m_entityCount, "entity count restored");
        break;
    }
    case 5: { // reparent keeps the world transform
        const Entity planet = Find(world, "Planet 3");
        const glm::vec3 before(WorldMatrix(world, planet)[3]);
        context.Reparent(planet, kNullEntity);
        Check(ParentOf(world, planet).IsNull(), "reparent to the root");
        Check(Near(glm::vec3(WorldMatrix(world, planet)[3]), before), "reparent keeps the world position");
        context.UndoLast();
        Check(!ParentOf(world, planet).IsNull(), "undo reparent");
        break;
    }
    case 6: { // Play
        m_orbit = Find(world, "Orbit 1");
        m_orbitRotation = world.GetConst<LocalTransform>(m_orbit)->rotation;
        m_undoSize = context.Undo().Size();
        m_entityCount = world.EntityCount();
        context.Play();
        Check(context.Mode() == EditorMode::Play, "play mode");
        m_wait = 0;
        break;
    }
    case 7: { // let the systems run, then Stop
        if (++m_wait < 10) {
            return true; // the application ticks the systems every frame
        }
        const glm::quat now = world.GetConst<LocalTransform>(m_orbit)->rotation;
        Check(std::abs(glm::dot(now, m_orbitRotation)) < 0.99999f, "systems animate in play mode");
        // An edit during play is not recorded.
        context.CreateEmpty("Play-time entity", kNullEntity);
        context.Stop();
        const glm::quat restored = world.GetConst<LocalTransform>(m_orbit)->rotation;
        Check(std::abs(glm::dot(restored, m_orbitRotation)) > 0.999999f, "stop restores the scene");
        Check(world.EntityCount() == m_entityCount, "play-time entities are removed");
        Check(context.Undo().Size() == m_undoSize, "play-time edits are not recorded");
        Check(context.Mode() == EditorMode::Edit, "edit mode after stop");
        m_wait = 0;
        break;
    }
    case 8: { // GPU picking (only with a viewport): frame the sun, pick the centre pixel
        IViewportRenderer* viewport = context.Viewport();
        if (viewport == nullptr) {
            break;
        }
        const Entity sun = Find(world, "Sun");
        if (m_wait == 0) {
            context.GetSelection().Set(sun);
            context.FocusSelection();
            context.GetSelection().Clear();
            viewport->TakePickResult(); // drop stale answers
        }
        ++m_wait;
        if (m_wait == 4) {
            Check(viewport->HasImage(), "the viewport rendered an image");
            viewport->RequestPick(viewport->Width() / 2, viewport->Height() / 2);
        }
        if (m_wait > 4) {
            if (const std::optional<Entity> picked = viewport->TakePickResult()) {
                Check(*picked == sun, "picking the centre after focusing returns the sun");
                break;
            }
            if (m_wait > 240) {
                Check(false, "pick answer arrives");
                break;
            }
        }
        return true;
    }
    case 9: { // curve editing (with a geometry editor): move a control point, undo; ends with it selected
        GeometryEditor* geometry = context.Geometry();
        const Entity track = Find(world, "Orbit Track");
        if (geometry == nullptr || track.IsNull()) {
            break;
        }
        const std::optional<GeometryTarget> target = geometry->TargetOf(world, track);
        Check(target && target->kind == GeometryKind::Curve, "the track shows a curve");
        if (!target) {
            break;
        }
        context.GetSelection().Set(track);
        geometry->SelectPoint(track, *target, 0, false);
        const CurveData before = geometry->Library().Curve(target->id)->data;
        CurveData moved = before;
        std::string error;
        const u32 indices[] = {0};
        Check(MovePoints(moved, indices, {0.0, 1.5, 0.0}, error), "moving a data point reinterpolates");
        context.Execute(geometry->MakeCurveEdit(target->id, moved, "Move points", false));
        const CurveData& now = geometry->Library().Curve(target->id)->data;
        Check(now.interpolated && now.interpolated->points[0].y > before.interpolated->points[0].y + 1.0,
              "the edit reaches the library");
        context.UndoLast();
        Check(geometry->Library().Curve(target->id)->data.points == before.points, "undo restores the curve");
        context.FocusSelection();
        break;
    }
    default:
        Finish();
        return false;
    }
    ++m_step;
    return true;
}

} // namespace vt::editor
