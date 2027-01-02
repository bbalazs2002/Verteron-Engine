#pragma once

// The page side of a server project: the bridge script (server/client/editor) that the app service injects
// into the editor page as window.verteronBridge. Requests are posted to it; its events are polled once per
// frame (a cheap call while nothing is queued), so no C function has to be exported to JavaScript.

#include <optional>
#include <string>
#include <vector>

#include "core/ProjectSession.h"

namespace vt::editor {

struct BridgeInfo {
    std::string projectName;
    u32 manualLimit = 5;
    u32 autosaveSeconds = 120;
    std::string engineVersion; // the engine the editor page runs (a module built for another is rebuilt)
};

class WebProjectHost final : public IProjectHost {
public:
    // The bridge's description of the project, if the editor runs inside a project page.
    static std::optional<BridgeInfo> Query();

    void Send(const JsonValue& request) override;
    // Events queued by the page since the last call (parsed; malformed ones are logged and dropped).
    std::vector<JsonValue> TakeEvents();
};

} // namespace vt::editor
