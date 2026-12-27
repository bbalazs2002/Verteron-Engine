#pragma once

// Reflection-driven JSON serialization of components (Architecture 5.5).
//
// Fields are written by name, so the format survives field reordering, and reading is tolerant: a
// missing field keeps its default value, an unknown or mistyped field produces a warning and is
// skipped. This is what hot reload (state transfer between module versions) and project-data migration
// build on.

#include <span>
#include <string>
#include <vector>

#include "core/reflection/Reflection.h"
#include "core/serialization/Json.h"

namespace vt {

struct ComponentInfo;

// {"field": value, ...} for the reflected fields of the object at `object`.
JsonValue SerializeFields(std::span<const FieldInfo> fields, const void* object);

// Reads every reflected field present in `json` into the object at `object`.
// Returns the number of fields read; problems are appended to `warnings` (if given).
usize DeserializeFields(std::span<const FieldInfo> fields, const JsonValue& json, void* object,
                        std::vector<std::string>* warnings = nullptr);

// {"type": name, "version": n, "fields": {...}}
JsonValue SerializeComponent(const ComponentInfo& info, const void* component);

// Default-constructs the component at `component`, then reads the fields. A missing or different type
// name fails; a different version is accepted (fields are matched by name) and reported as a warning.
bool DeserializeComponent(const ComponentInfo& info, const JsonValue& json, void* component,
                          std::vector<std::string>* warnings = nullptr);

} // namespace vt
