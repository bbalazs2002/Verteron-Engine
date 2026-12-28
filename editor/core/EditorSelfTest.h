#pragma once

// Scripted end-to-end check of the editor (run with ?selftest=1 in the browser, natively from the tests):
// selection, undoable edits, duplicate, delete with restore, reparenting, Play/Stop state restore and, with
// a GPU viewport, picking. One step per frame, so the UI and the GPU are exercised as in real use. The
// result is logged ("editor selftest: passed (...)" or "editor selftest: FAILED: ...").

#include <string>
#include <vector>

#include <glm/gtc/quaternion.hpp>

#include "core/EditorContext.h"

namespace vt::editor {

class EditorSelfTest {
public:
    // Advances by one step. Returns false once finished.
    bool Step(EditorContext& context);
    bool Finished() const { return m_finished; }
    bool Passed() const { return m_finished && m_failures.empty(); }
    u32 Checks() const { return m_checks; }
    const std::vector<std::string>& Failures() const { return m_failures; }

private:
    void Check(bool condition, const std::string& what);
    void Finish();
    static Entity Find(const World& world, std::string_view name);

    u32 m_step = 0;
    u32 m_wait = 0;
    u32 m_checks = 0;
    bool m_finished = false;
    std::vector<std::string> m_failures;
    // State carried between steps.
    Entity m_orbit;
    glm::quat m_orbitRotation{1, 0, 0, 0};
    usize m_undoSize = 0;
    usize m_entityCount = 0;
};

} // namespace vt::editor
