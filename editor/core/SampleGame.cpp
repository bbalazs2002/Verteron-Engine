#include "core/SampleGame.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <sstream>
#include <system_error>

#include "core/serialization/Json.h"

namespace vt::editor {

namespace fs = std::filesystem;

namespace {
std::string Relative(const fs::path& path, const fs::path& root) {
    return path.lexically_relative(root).generic_string();
}
} // namespace

DemoCopyResult CopyDemoProject(const std::string& demoDir, const std::string& projectRoot) {
    DemoCopyResult result;
    std::error_code error;
    const fs::path demo(demoDir);
    const fs::path project(projectRoot);
    if (!fs::is_directory(demo, error)) {
        result.error = "the sample game is not in this editor (" + demoDir + ")";
        return result;
    }
    std::set<std::string> files;
    for (fs::recursive_directory_iterator it(demo, error), end; !error && it != end; it.increment(error)) {
        if (it->is_regular_file(error)) {
            files.insert(Relative(it->path(), demo));
        }
    }
    if (error || files.empty()) {
        result.error = "the sample game's files could not be listed";
        return result;
    }
    // The project's own game code goes: it would be compiled with the sample's.
    const fs::path sources = project / "src";
    if (fs::is_directory(sources, error)) {
        std::vector<fs::path> stale;
        for (fs::recursive_directory_iterator it(sources, error), end; !error && it != end; it.increment(error)) {
            if (it->is_regular_file(error) && !files.contains(Relative(it->path(), project))) {
                stale.push_back(it->path());
            }
        }
        for (const fs::path& path : stale) {
            if (fs::remove(path, error)) {
                result.removed.push_back(Relative(path, project));
            }
        }
    }
    for (const std::string& file : files) {
        const fs::path target = project / file;
        fs::create_directories(target.parent_path(), error);
        if (!fs::copy_file(demo / file, target, fs::copy_options::overwrite_existing, error)) {
            result.error = "could not write " + file + ": " + error.message();
            return result;
        }
        result.written.push_back(file);
    }
    std::sort(result.removed.begin(), result.removed.end());
    return result;
}

// ---- Spire GPU test variants ------------------------------------------------------------------------------

namespace {

constexpr SpireVariantInfo kSpireVariants[] = {
    {SpireVariant::NoParticles, "No particles", "No particle emitter anywhere: no muzzle flash, explosion or beacon sparks"},
    {SpireVariant::NoGameLights, "No game lights",
     "The game creates no light: shots and explosions copy templates without one (the level's lights stay)"},
    {SpireVariant::NoRelief, "No relief", "Flat materials: no cone step mapping (the ray march in the fragment shader)"},
    {SpireVariant::NoEffects, "No shot effects",
     "A shot spawns nothing: no muzzle flash, tracer, explosion or debris (hit targets still vanish)"},
    {SpireVariant::Minimal, "Minimal", "All of the above, and no shadows"},
};

struct SpireStrip {
    bool particles = false;  // remove every vt::ParticleEmitter
    bool gameLights = false; // remove the vt::Light of the templates the game copies
    bool relief = false;     // remove the disp (height map) lines of the materials
    bool effects = false;    // remove spire::Template: the game finds no template to copy
    bool shadows = false;    // no light casts shadows
};

SpireStrip StripFor(SpireVariant variant) {
    SpireStrip strip;
    strip.particles = variant == SpireVariant::NoParticles || variant == SpireVariant::Minimal;
    strip.gameLights = variant == SpireVariant::NoGameLights || variant == SpireVariant::Minimal;
    strip.relief = variant == SpireVariant::NoRelief || variant == SpireVariant::Minimal;
    strip.effects = variant == SpireVariant::NoEffects || variant == SpireVariant::Minimal;
    strip.shadows = variant == SpireVariant::Minimal;
    return strip;
}

bool ReadText(const fs::path& path, std::string& text) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return false;
    }
    text.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return true;
}

bool WriteText(const fs::path& path, const std::string& text) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << text;
    return static_cast<bool>(out);
}

JsonValue* Member(JsonValue& object, std::string_view key) {
    for (auto& [name, value] : object.MutableObject()) {
        if (name == key) {
            return &value;
        }
    }
    return nullptr;
}

std::string_view TypeOf(const JsonValue& component) {
    const JsonValue* type = component.Find("type");
    return type != nullptr ? std::string_view(type->AsString()) : std::string_view();
}

JsonValue* FieldsOf(JsonValue& entity, std::string_view type) {
    JsonValue* components = Member(entity, "components");
    if (components == nullptr) {
        return nullptr;
    }
    for (JsonValue& component : components->MutableArray()) {
        if (TypeOf(component) == type) {
            return Member(component, "fields");
        }
    }
    return nullptr;
}

std::string NameOf(JsonValue& entity) {
    const JsonValue* fields = FieldsOf(entity, "vt::Name");
    const JsonValue* value = fields != nullptr ? fields->Find("value") : nullptr;
    return value != nullptr ? value->AsString() : std::string();
}

// The label in the HUD's bottom left corner that names the variant: a copy of the menu hint (same page, style).
void AddVariantLabel(JsonValue::Array& entities, const SpireVariantInfo& info) {
    f64 nextId = 0.0;
    const JsonValue* hint = nullptr;
    for (JsonValue& entity : entities) {
        if (const JsonValue* id = entity.Find("id")) {
            nextId = std::max(nextId, id->AsNumber() + 1.0);
        }
        if (NameOf(entity) == "Menu Hint") {
            hint = &entity;
        }
    }
    if (hint == nullptr) {
        return;
    }
    JsonValue label = *hint;
    label.Set("id", nextId);
    if (JsonValue* name = FieldsOf(label, "vt::Name")) {
        name->Set("value", "GPU Test Label");
    }
    if (JsonValue* rect = FieldsOf(label, "vt::UiRect")) {
        rect->Set("anchor", JsonValue::Array{0.0, 1.0});
        rect->Set("pivot", JsonValue::Array{0.0, 1.0});
        rect->Set("offset", JsonValue::Array{28.0, -20.0});
        rect->Set("size", JsonValue::Array{560.0, 36.0});
    }
    if (JsonValue* text = FieldsOf(label, "vt::UiText")) {
        text->Set("text", std::string("GPU test: ") + info.name);
        text->Set("align", 0.0);
    }
    entities.push_back(std::move(label));
}

std::string StripScene(const fs::path& path, const SpireStrip& strip, const SpireVariantInfo& info) {
    std::string text;
    if (!ReadText(path, text)) {
        return "could not read the scene";
    }
    JsonValue root;
    std::string error;
    if (!ParseJson(text, root, error)) {
        return "the scene is not valid JSON: " + error;
    }
    JsonValue* entities = Member(root, "entities");
    if (entities == nullptr || !entities->IsArray()) {
        return "the scene has no entities";
    }
    for (JsonValue& entity : entities->MutableArray()) {
        JsonValue* components = Member(entity, "components");
        if (components == nullptr) {
            continue;
        }
        JsonValue::Array& list = components->MutableArray();
        const bool isTemplate = std::any_of(list.begin(), list.end(),
                                            [](const JsonValue& c) { return TypeOf(c) == "spire::Template"; });
        std::erase_if(list, [&](const JsonValue& c) {
            const std::string_view type = TypeOf(c);
            return (strip.particles && type == "vt::ParticleEmitter") ||
                   (strip.gameLights && isTemplate && type == "vt::Light") ||
                   (strip.effects && type == "spire::Template");
        });
        if (strip.shadows) {
            if (JsonValue* light = FieldsOf(entity, "vt::Light")) {
                light->Set("castShadows", false);
            }
        }
    }
    AddVariantLabel(entities->MutableArray(), info);
    JsonWriteOptions options;
    options.indent = 1;
    if (!WriteText(path, WriteJson(root, options) + "\n")) {
        return "could not write the scene";
    }
    return {};
}

std::string StripRelief(const fs::path& path) {
    std::string text;
    if (!ReadText(path, text)) {
        return "could not read the materials";
    }
    std::istringstream lines(text);
    std::string out;
    for (std::string line; std::getline(lines, line);) {
        const size_t start = line.find_first_not_of(" \t");
        if (start != std::string::npos && line.compare(start, 5, "disp ") == 0) {
            continue; // the height map: without it the material has no relief
        }
        out += line;
        out += '\n';
    }
    return WriteText(path, out) ? std::string() : std::string("could not write the materials");
}

} // namespace

std::span<const SpireVariantInfo> SpireTestVariants() { return kSpireVariants; }

const SpireVariantInfo* FindSpireVariant(SpireVariant variant) {
    for (const SpireVariantInfo& info : kSpireVariants) {
        if (info.variant == variant) {
            return &info;
        }
    }
    return nullptr;
}

std::string ApplySpireVariant(SpireVariant variant, const std::string& projectRoot, std::vector<std::string>& written) {
    const SpireVariantInfo* info = FindSpireVariant(variant);
    if (info == nullptr) {
        return {}; // Full: the sample as copied
    }
    const SpireStrip strip = StripFor(variant);
    const fs::path project(projectRoot);
    static constexpr const char* kScene = "scenes/main.vtscene";
    static constexpr const char* kMaterials = "assets/shapes/Spire.mtl";
    if (std::string error = StripScene(project / kScene, strip, *info); !error.empty()) {
        return error;
    }
    written.emplace_back(kScene);
    if (strip.relief) {
        if (std::string error = StripRelief(project / kMaterials); !error.empty()) {
            return error;
        }
        written.emplace_back(kMaterials);
    }
    return {};
}

} // namespace vt::editor
