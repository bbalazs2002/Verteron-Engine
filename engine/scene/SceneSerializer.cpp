#include "scene/SceneSerializer.h"

#include <algorithm>
#include <cstring>
#include <unordered_map>

#include "core/Format.h"
#include "serialization/FieldSerializer.h"

namespace vt {

namespace {

u64 EntityKey(Entity e) {
    return (static_cast<u64>(e.index) << 32) | e.generation;
}

bool IsAssetField(const FieldInfo& field) {
    return field.attributes.asset != AssetKind::None && field.type == FieldType::U32;
}

} // namespace

JsonValue SaveScene(const World& world, const AssetNameResolver& assets) {
    World& mutableWorld = const_cast<World&>(world); // GetRaw(markChanged = false) does not modify
    const ComponentRegistry& registry = mutableWorld.Registry();

    std::vector<Entity> entities;
    entities.reserve(world.EntityCount());
    world.ForEachEntity([&](Entity e) { entities.push_back(e); });
    // Ids by creation index, so saving the same scene twice gives the same file.
    std::sort(entities.begin(), entities.end(), [](Entity a, Entity b) { return a.index < b.index; });
    std::unordered_map<u64, u32> localIds;
    localIds.reserve(entities.size());
    for (u32 i = 0; i < entities.size(); ++i) {
        localIds.emplace(EntityKey(entities[i]), i);
    }

    JsonValue list = JsonValue::MakeArray();
    for (u32 i = 0; i < entities.size(); ++i) {
        const Entity entity = entities[i];
        JsonValue components = JsonValue::MakeArray();
        const ComponentMask& mask = world.ComponentsOf(entity);
        for (u32 id = 0; id < kMaxComponents; ++id) {
            if (!mask.test(id)) {
                continue;
            }
            const ComponentInfo& info = registry.Info(static_cast<ComponentId>(id));
            const void* data = mutableWorld.GetRaw(entity, static_cast<ComponentId>(id), false);
            JsonValue component = SerializeComponent(info, data);
            JsonValue& fields = component.MutableObject().back().second; // "fields" is written last
            for (const FieldInfo& field : info.fields) {
                if (field.type == FieldType::Entity) {
                    Entity target;
                    std::memcpy(&target, static_cast<const u8*>(data) + field.offset, sizeof(Entity));
                    const auto it = localIds.find(EntityKey(target));
                    fields.Set(field.name, it != localIds.end() ? JsonValue(it->second) : JsonValue(nullptr));
                } else if (IsAssetField(field)) {
                    u32 assetId = 0;
                    std::memcpy(&assetId, static_cast<const u8*>(data) + field.offset, sizeof(u32));
                    const std::string_view name = assets.AssetName(field.attributes.asset, assetId);
                    fields.Set(field.name, name.empty() ? JsonValue(nullptr) : JsonValue(name));
                }
            }
            components.Append(std::move(component));
        }
        JsonValue item = JsonValue::MakeObject();
        item.Set("id", i);
        item.Set("components", std::move(components));
        list.Append(std::move(item));
    }

    JsonValue scene = JsonValue::MakeObject();
    scene.Set("format", kSceneFormat);
    scene.Set("version", kSceneFormatVersion);
    scene.Set("entities", std::move(list));
    return scene;
}

SceneLoadResult LoadScene(World& world, const JsonValue& scene, const AssetNameResolver& assets) {
    SceneLoadResult result;
    const JsonValue* format = scene.Find("format");
    if (format == nullptr || format->AsString() != kSceneFormat) {
        result.error = "not a Verteron scene file";
        return result;
    }
    const u32 version = static_cast<u32>(scene.Find("version") ? scene.Find("version")->AsNumber() : 0.0);
    if (version == 0 || version > kSceneFormatVersion) {
        result.error = Format("unsupported scene format version {}", version);
        return result;
    }
    const JsonValue* list = scene.Find("entities");
    if (list == nullptr || !list->IsArray()) {
        result.error = "the scene has no entity list";
        return result;
    }

    // File ids -> new entities (ids are validated before anything is created).
    std::unordered_map<u64, Entity> byLocalId;
    std::vector<u64> order;
    order.reserve(list->AsArray().size());
    for (const JsonValue& item : list->AsArray()) {
        const JsonValue* id = item.Find("id");
        if (id == nullptr || !id->IsNumber() || id->AsNumber() < 0.0) {
            result.error = "an entity has no valid id";
            return result;
        }
        const u64 key = static_cast<u64>(id->AsNumber());
        if (byLocalId.contains(key)) {
            result.error = Format("entity id {} appears twice", key);
            return result;
        }
        byLocalId.emplace(key, kNullEntity);
        order.push_back(key);
    }
    for (const u64 key : order) {
        const Entity e = world.Create();
        byLocalId[key] = e;
        result.entities.push_back(e);
    }

    ComponentRegistry& registry = world.Registry();
    std::vector<u8> scratch;
    for (usize i = 0; i < order.size(); ++i) {
        const Entity entity = result.entities[i];
        const JsonValue* components = list->AsArray()[i].Find("components");
        if (components == nullptr) {
            continue;
        }
        for (const JsonValue& source : components->AsArray()) {
            const std::string& type = source.Find("type") ? source.Find("type")->AsString() : std::string();
            const std::optional<ComponentId> id = registry.FindByName(type);
            if (!id) {
                result.warnings.push_back(Format("unknown component type '{}' skipped", type));
                continue;
            }
            const ComponentInfo& info = registry.Info(*id);
            // Turn references back into this session's values before the generic field reader runs.
            JsonValue component = source;
            if (JsonValue* fields = const_cast<JsonValue*>(component.Find("fields")); fields != nullptr) {
                for (const FieldInfo& field : info.fields) {
                    const JsonValue* value = fields->Find(field.name);
                    if (value == nullptr) {
                        continue;
                    }
                    if (field.type == FieldType::Entity) {
                        Entity target = kNullEntity;
                        if (value->IsNumber()) {
                            const auto it = byLocalId.find(static_cast<u64>(value->AsNumber()));
                            if (it != byLocalId.end()) {
                                target = it->second;
                            } else {
                                result.warnings.push_back(Format("{}.{}: entity {} is not in the scene", info.name,
                                                                 field.name, value->AsNumber()));
                            }
                        }
                        JsonValue pair = JsonValue::MakeArray();
                        if (target.IsNull()) {
                            fields->Set(field.name, JsonValue(nullptr));
                        } else {
                            pair.Append(target.index);
                            pair.Append(target.generation);
                            fields->Set(field.name, std::move(pair));
                        }
                    } else if (IsAssetField(field)) {
                        u32 assetId = 0;
                        if (value->IsString()) {
                            if (const std::optional<u32> found = assets.FindAsset(field.attributes.asset, value->AsString())) {
                                assetId = *found;
                            } else {
                                result.warnings.push_back(Format("{}.{}: asset '{}' is not loaded", info.name,
                                                                 field.name, value->AsString()));
                            }
                        }
                        fields->Set(field.name, assetId);
                    }
                }
            }
            scratch.assign(info.size + info.alignment, 0);
            void* aligned = scratch.data() + (info.alignment - reinterpret_cast<uintptr_t>(scratch.data()) % info.alignment) % info.alignment;
            if (!DeserializeComponent(info, component, aligned, &result.warnings)) {
                result.warnings.push_back(Format("component '{}' could not be read", type));
                continue;
            }
            std::memcpy(world.AddRaw(entity, *id), aligned, info.size);
        }
    }
    result.ok = true;
    return result;
}

} // namespace vt
