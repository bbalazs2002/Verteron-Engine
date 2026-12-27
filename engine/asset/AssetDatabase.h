#pragma once

// Maps asset GUIDs to source paths and keeps each asset's .meta file (Architecture 5.6).
//
// Every source file "x.obj" gets a sidecar "x.obj.meta" holding its GUID, the importer and the import
// settings. References between assets and from scenes use GUIDs, so moving or renaming a file (together
// with its .meta) never breaks them. Changes to a source file are announced to listeners (hot reload),
// e.g. an AssetStore that calls Reload().
//
// Main-thread only.

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "asset/FileReader.h"
#include "core/Guid.h"
#include "core/serialization/Json.h"

namespace vt {

struct AssetMeta {
    static constexpr u32 kFormatVersion = 1;

    Guid guid;
    std::string importer;   // e.g. "obj", "texture", "wgsl"
    u32 importerVersion = 1; // bump to force re-import after importer changes
    JsonValue settings = JsonValue::MakeObject();

    JsonValue ToJson() const;
    static bool FromJson(const JsonValue& json, AssetMeta& out, std::string& error);
};

std::string MetaPathFor(std::string_view assetPath);

struct AssetRecord {
    std::string path;
    AssetMeta meta;
};

class AssetDatabase {
public:
    using ChangeListener = std::function<void(const AssetRecord&)>;
    using ListenerId = u32;

    AssetDatabase(IFileReader& reader, IFileWriter& writer) : m_reader(reader), m_writer(writer) {}

    // Registers the asset at `path`: reads its .meta file, or creates one with a new GUID.
    // A .meta with a GUID already used by another path (a copied file) gets a fresh GUID.
    // Returns nullopt only if a .meta exists but is unreadable or cannot be written.
    std::optional<Guid> Import(std::string_view path, std::string_view importer, std::string& error);

    // Updates the path of an asset after the file and its .meta were moved; the GUID is kept.
    bool Move(std::string_view from, std::string_view to);
    // Forgets the asset and deletes its .meta file.
    bool Remove(std::string_view path);
    // Replaces the import settings and rewrites the .meta file.
    bool UpdateSettings(const Guid& guid, JsonValue settings);

    const AssetRecord* Find(const Guid& guid) const;
    const AssetRecord* FindByPath(std::string_view path) const;
    usize Count() const { return m_records.size(); }

    // Hot reload: the source file of `path` changed.
    void NotifyChanged(std::string_view path);
    ListenerId AddChangeListener(ChangeListener listener);
    void RemoveChangeListener(ListenerId id);

private:
    bool WriteMeta(const AssetRecord& record);

    IFileReader& m_reader;
    IFileWriter& m_writer;
    std::unordered_map<Guid, AssetRecord> m_records;
    std::unordered_map<std::string, Guid> m_byPath;
    std::vector<std::pair<ListenerId, ChangeListener>> m_listeners;
    ListenerId m_nextListener = 1;
};

} // namespace vt
