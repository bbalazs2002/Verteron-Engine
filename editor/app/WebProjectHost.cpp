#include "app/WebProjectHost.h"

#include <cstdlib>

#include "core/Log.h"

#if VT_PLATFORM_WEB
#include <emscripten/emscripten.h>
#endif

namespace vt::editor {

namespace {

#if VT_PLATFORM_WEB
EM_JS_DEPS(vt_project_bridge, "$stringToNewUTF8,$UTF8ToString");

EM_JS(char*, vt_bridge_info, (), {
    const bridge = window.verteronBridge;
    if (!bridge || !bridge.ready) {
        return 0;
    }
    return stringToNewUTF8(JSON.stringify(bridge.info()));
});

EM_JS(void, vt_bridge_send, (const char* json), {
    const bridge = window.verteronBridge;
    if (bridge) {
        bridge.request(JSON.parse(UTF8ToString(json)));
    }
});

EM_JS(char*, vt_bridge_take_events, (), {
    const bridge = window.verteronBridge;
    if (!bridge || bridge.events.length === 0) {
        return 0;
    }
    const text = JSON.stringify(bridge.events);
    bridge.events.length = 0;
    return stringToNewUTF8(text);
});

std::string TakeString(char* text) {
    if (text == nullptr) {
        return {};
    }
    std::string result(text);
    std::free(text);
    return result;
}
#endif

} // namespace

std::optional<BridgeInfo> WebProjectHost::Query() {
#if VT_PLATFORM_WEB
    const std::string text = TakeString(vt_bridge_info());
    if (text.empty()) {
        return std::nullopt;
    }
    JsonValue json;
    std::string error;
    if (!ParseJson(text, json, error)) {
        VT_LOG_ERROR("project: bridge info: {}", error);
        return std::nullopt;
    }
    BridgeInfo info;
    if (const JsonValue* name = json.Find("name")) {
        info.projectName = name->AsString();
    }
    if (const JsonValue* limit = json.Find("manualSaveLimit")) {
        info.manualLimit = static_cast<u32>(limit->AsNumber(5.0));
    }
    if (const JsonValue* seconds = json.Find("autosaveSeconds")) {
        info.autosaveSeconds = static_cast<u32>(seconds->AsNumber(120.0));
    }
    if (const JsonValue* engine = json.Find("engineVersion")) {
        info.engineVersion = engine->AsString();
    }
    return info;
#else
    return std::nullopt;
#endif
}

void WebProjectHost::Send(const JsonValue& request) {
#if VT_PLATFORM_WEB
    vt_bridge_send(WriteJson(request).c_str());
#else
    (void)request;
#endif
}

std::vector<JsonValue> WebProjectHost::TakeEvents() {
    std::vector<JsonValue> events;
#if VT_PLATFORM_WEB
    const std::string text = TakeString(vt_bridge_take_events());
    if (text.empty()) {
        return events;
    }
    JsonValue list;
    std::string error;
    if (!ParseJson(text, list, error)) {
        VT_LOG_ERROR("project: bridge events: {}", error);
        return events;
    }
    for (const JsonValue& event : list.AsArray()) {
        events.push_back(event);
    }
#endif
    return events;
}

} // namespace vt::editor
