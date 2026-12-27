#include "asset/AssetDatabase.h"

#include "core/Log.h"

namespace vt {

JsonValue AssetMeta::ToJson() const {
    JsonValue json = JsonValue::MakeObject();
    json.Set("formatVersion", kFormatVersion);
    json.Set("guid", guid.ToString());
    json.Set("importer", importer);
    json.Set("importerVersion", importerVersion);
    json.Set("settings", settings.IsObject() ? settings : JsonValue::MakeObject());
    return json;
}

bool AssetMeta::FromJson(const JsonValue& json, AssetMeta& out, std::string& error) {
    const JsonValue* version = json.Find("formatVersion");
    if (version == nullptr || !version->IsNumber() || version->AsNumber() > kFormatVersion) {
        error = "unsupported .meta format version";
        return false;
    }
    const JsonValue* guid = json.Find("guid");
    if (guid == nullptr || !Guid::Parse(guid->AsString(), out.guid) || out.guid.IsNull()) {
        error = "missing or invalid guid";
        return false;
    }
    const JsonValue* importer = json.Find("importer");
    out.importer = importer != nullptr ? importer->AsString() : std::string();
    const JsonValue* importerVersion = json.Find("importerVersion");
    out.importerVersion = importerVersion != nullptr ? static_cast<u32>(importerVersion->AsNumber(1)) : 1;
    const JsonValue* settings = json.Find("settings");
    out.settings = settings != nullptr && settings->IsObject() ? *settings : JsonValue::MakeObject();
    return true;
}

std::string MetaPathFor(std::string_view assetPath) {
    return std::string(assetPath) + ".meta";
}

bool AssetDatabase::WriteMeta(const AssetRecord& record) {
    return m_writer.WriteText(MetaPathFor(record.path), WriteJson(record.meta.ToJson()));
}

std::optional<Guid> AssetDatabase::Import(std::string_view path, std::string_view importer, std::string& error) {
    if (const AssetRecord* existing = FindByPath(path)) {
        return existing->meta.guid;
    }
    AssetRecord record;
    record.path = path;
    bool write = false;
    if (const std::optional<std::string> text = m_reader.ReadText(MetaPathFor(path))) {
        JsonValue json;
        if (!ParseJson(*text, json, error) || !AssetMeta::FromJson(json, record.meta, error)) {
            error = MetaPathFor(path) + ": " + error;
            return std::nullopt;
        }
        if (m_records.contains(record.meta.guid)) {
            VT_LOG_WARN("{}: GUID already used by {}; assigning a new one (copied file?)", MetaPathFor(path),
                        m_records.at(record.meta.guid).path);
            record.meta.guid = Guid::Generate();
            write = true;
        }
    } else {
        record.meta.guid = Guid::Generate();
        record.meta.importer = importer;
        write = true;
    }
    if (write && !WriteMeta(record)) {
        error = "cannot write " + MetaPathFor(path);
        return std::nullopt;
    }
    const Guid guid = record.meta.guid;
    m_byPath.emplace(record.path, guid);
    m_records.emplace(guid, std::move(record));
    return guid;
}

bool AssetDatabase::Move(std::string_view from, std::string_view to) {
    const auto it = m_byPath.find(std::string(from));
    if (it == m_byPath.end() || m_byPath.contains(std::string(to))) {
        return false;
    }
    const Guid guid = it->second;
    m_byPath.erase(it);
    m_byPath.emplace(std::string(to), guid);
    m_records.at(guid).path = to;
    return true;
}

bool AssetDatabase::Remove(std::string_view path) {
    const auto it = m_byPath.find(std::string(path));
    if (it == m_byPath.end()) {
        return false;
    }
    m_writer.Remove(MetaPathFor(path));
    m_records.erase(it->second);
    m_byPath.erase(it);
    return true;
}

bool AssetDatabase::UpdateSettings(const Guid& guid, JsonValue settings) {
    const auto it = m_records.find(guid);
    if (it == m_records.end()) {
        return false;
    }
    it->second.meta.settings = std::move(settings);
    return WriteMeta(it->second);
}

const AssetRecord* AssetDatabase::Find(const Guid& guid) const {
    const auto it = m_records.find(guid);
    return it != m_records.end() ? &it->second : nullptr;
}

const AssetRecord* AssetDatabase::FindByPath(std::string_view path) const {
    const auto it = m_byPath.find(std::string(path));
    return it != m_byPath.end() ? Find(it->second) : nullptr;
}

void AssetDatabase::NotifyChanged(std::string_view path) {
    const AssetRecord* record = FindByPath(path);
    if (record == nullptr) {
        return;
    }
    // Copy: a listener may add or remove listeners.
    const auto listeners = m_listeners;
    for (const auto& [id, listener] : listeners) {
        listener(*record);
    }
}

AssetDatabase::ListenerId AssetDatabase::AddChangeListener(ChangeListener listener) {
    const ListenerId id = m_nextListener++;
    m_listeners.emplace_back(id, std::move(listener));
    return id;
}

void AssetDatabase::RemoveChangeListener(ListenerId id) {
    std::erase_if(m_listeners, [id](const auto& entry) { return entry.first == id; });
}

} // namespace vt
