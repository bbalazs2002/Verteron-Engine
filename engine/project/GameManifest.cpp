#include "project/GameManifest.h"

#include "asset/GamePackage.h"
#include "core/Format.h"
#include "core/serialization/Json.h"

namespace vt {

GameManifestResult ParseGameManifest(std::string_view text) {
    GameManifestResult result;
    JsonValue json;
    std::string error;
    if (!ParseJson(text, json, error)) {
        result.error = "project.json: " + error;
        return result;
    }
    const JsonValue* format = json.Find("format");
    if (format == nullptr || format->AsString() != kGameManifestFormat) {
        result.error = "project.json is not a Verteron game manifest";
        return result;
    }
    const JsonValue* version = json.Find("version");
    const u32 number = version != nullptr ? static_cast<u32>(version->AsNumber()) : 0u;
    if (number == 0 || number > kGameManifestVersion) {
        result.error = Format("project.json: unsupported format version {} (this player reads {})", number,
                              kGameManifestVersion);
        return result;
    }
    auto text_of = [&](std::string_view key) -> std::string {
        const JsonValue* value = json.Find(key);
        return value != nullptr ? value->AsString() : std::string();
    };
    GameManifest& manifest = result.manifest;
    manifest.name = text_of("name");
    manifest.scene = text_of("scene");
    manifest.module = text_of("module");
    manifest.engine = text_of("engine");
    if (!IsSafePackagePath(manifest.scene)) {
        result.error = "project.json: the scene path is missing or invalid";
        return result;
    }
    if (!manifest.module.empty() && !IsSafePackagePath(manifest.module)) {
        result.error = "project.json: the module path is invalid";
        return result;
    }
    result.ok = true;
    return result;
}

} // namespace vt
