#include "ecs/ComponentRegistry.h"

#include <cstring>
#include <iterator>

#include "core/Format.h"

namespace vt {

void ComponentInfo::Construct(void* destination) const {
    if (construct != nullptr) {
        construct(destination);
    } else if (defaults != nullptr && defaults->size() == size) {
        std::memcpy(destination, defaults->data(), size);
    } else {
        std::memset(destination, 0, size);
    }
}

namespace {

u32 ExpectedFieldSize(FieldType type) {
    switch (type) {
    case FieldType::Bool: return 1;
    case FieldType::I32:
    case FieldType::U32:
    case FieldType::F32: return 4;
    case FieldType::F64:
    case FieldType::Vec2:
    case FieldType::Entity: return 8;
    case FieldType::Vec3: return 12;
    case FieldType::Vec4:
    case FieldType::Quat: return 16;
    case FieldType::Mat4: return 64;
    default: return 0; // String: any size >= 2
    }
}

usize EnumListLength(const char* names) {
    usize length = 0;
    while (names[length] != '\0' || names[length + 1] != '\0') {
        ++length;
        if (length > 4096) {
            return 0;
        }
    }
    return length + 2;
}

} // namespace

std::optional<ComponentId> ComponentRegistry::RegisterRuntime(const RuntimeComponentDesc& desc, std::string& error) {
    if (desc.name.empty() || desc.name.size() > 128) {
        error = "component name must be 1-128 characters";
        return std::nullopt;
    }
    if (FindByName(desc.name).has_value()) {
        error = Format("a component named '{}' is already registered", desc.name);
        return std::nullopt;
    }
    if (desc.size == 0 || desc.size > 4096 || desc.alignment == 0 || desc.alignment > 64 ||
        (desc.alignment & (desc.alignment - 1)) != 0 || desc.size % desc.alignment != 0) {
        error = Format("component '{}': invalid size {} / alignment {}", desc.name, desc.size, desc.alignment);
        return std::nullopt;
    }
    if (!desc.defaults.empty() && desc.defaults.size() != desc.size) {
        error = Format("component '{}': default value has the wrong size", desc.name);
        return std::nullopt;
    }
    if (m_count >= kMaxComponents) {
        error = "too many component types";
        return std::nullopt;
    }
    auto strings = std::make_shared<std::vector<std::string>>();
    strings->reserve(desc.fields.size() * 2); // never reallocated after this: the views below stay valid
    ComponentInfo info;
    info.name = desc.name;
    info.version = desc.version;
    info.size = desc.size;
    info.alignment = desc.alignment;
    info.runtime = true;
    for (const RuntimeFieldDesc& field : desc.fields) {
        const u32 expected = ExpectedFieldSize(field.type);
        const bool sizeOk = field.type == FieldType::String ? field.size >= 2 : expected != 0 && field.size == expected;
        if (field.name.empty() || !sizeOk || field.offset > desc.size || field.size > desc.size - field.offset) {
            error = Format("component '{}': field '{}' has an invalid type, size or offset", desc.name, field.name);
            return std::nullopt;
        }
        FieldInfo out;
        out.name = strings->emplace_back(field.name);
        out.type = field.type;
        out.offset = field.offset;
        out.size = field.size;
        out.attributes = field.attributes;
        out.attributes.enumNames = nullptr;
        if (field.attributes.enumNames != nullptr) {
            const usize length = EnumListLength(field.attributes.enumNames);
            if (length > 0) {
                out.attributes.enumNames = strings->emplace_back(field.attributes.enumNames, length).c_str();
            }
        }
        info.fields.push_back(out);
    }
    info.strings = std::move(strings);
    if (!desc.defaults.empty()) {
        info.defaults = std::make_shared<const std::vector<u8>>(desc.defaults);
    }
    return Add(std::move(info));
}

ComponentId ComponentRegistry::Add(ComponentInfo&& info) {
    VT_VERIFY(!FindByName(info.name).has_value(), "a component with this name is already registered");
    for (usize i = 0; i < m_infos.size(); ++i) {
        if (!m_infos[i].has_value()) {
            m_infos[i] = std::move(info);
            ++m_count;
            return static_cast<ComponentId>(i);
        }
    }
    VT_VERIFY(m_infos.size() < kMaxComponents, "too many component types");
    m_infos.emplace_back(std::move(info));
    ++m_count;
    return static_cast<ComponentId>(m_infos.size() - 1);
}

const ComponentInfo& ComponentRegistry::Info(ComponentId id) const {
    VT_ASSERT(IsRegistered(id), "unknown component id");
    return *m_infos[id];
}

bool ComponentRegistry::IsRegistered(ComponentId id) const {
    return id < m_infos.size() && m_infos[id].has_value();
}

std::optional<ComponentId> ComponentRegistry::FindByName(std::string_view name) const {
    for (usize i = 0; i < m_infos.size(); ++i) {
        if (m_infos[i].has_value() && m_infos[i]->name == name) {
            return static_cast<ComponentId>(i);
        }
    }
    return std::nullopt;
}

void ComponentRegistry::Unregister(ComponentId id) {
    VT_VERIFY(IsRegistered(id), "unregistering an unknown component");
    for (auto it = m_byTypeKey.begin(); it != m_byTypeKey.end();) {
        it = it->second == id ? m_byTypeKey.erase(it) : std::next(it);
    }
    m_infos[id].reset();
    --m_count;
}

} // namespace vt
