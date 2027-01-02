#include "core/ProjectSession.h"

#include <algorithm>

#include "core/Log.h"

namespace vt::editor {

namespace {

const std::string& Str(const JsonValue& object, std::string_view key) {
    static const std::string empty;
    const JsonValue* value = object.Find(key);
    return value != nullptr ? value->AsString() : empty;
}

f64 Num(const JsonValue& object, std::string_view key) {
    const JsonValue* value = object.Find(key);
    return value != nullptr ? value->AsNumber() : 0.0;
}

JsonValue Request(std::string_view type) {
    JsonValue request = JsonValue::MakeObject();
    request.Set("type", type);
    return request;
}

} // namespace

ProjectSession::ProjectSession(IProjectHost& host, std::string projectName, u32 manualLimit)
    : m_host(host), m_name(std::move(projectName)), m_manualLimit(manualLimit) {}

void ProjectSession::Send(JsonValue request) {
    m_host.Send(request);
}

void ProjectSession::Save(SaveKind kind, std::string label, std::string replaceId) {
    if (m_saving) {
        return; // one save at a time; the next autosave or Ctrl+S picks up later changes
    }
    m_saving = kind;
    m_lastError.clear();
    m_pendingLabel = label;
    JsonValue request = Request("save");
    request.Set("kind", kind == SaveKind::Manual ? "manual" : "autosave");
    request.Set("label", std::move(label));
    if (!replaceId.empty()) {
        request.Set("replace", std::move(replaceId));
    }
    Send(std::move(request));
}

void ProjectSession::RefreshSaves() {
    Send(Request("list_saves"));
}

void ProjectSession::Restore(const std::string& saveId) {
    JsonValue request = Request("restore");
    request.Set("id", saveId);
    Send(std::move(request));
}

void ProjectSession::DeleteSave(const std::string& saveId) {
    JsonValue request = Request("delete_save");
    request.Set("id", saveId);
    Send(std::move(request));
}

void ProjectSession::ExportZip() {
    Send(Request("export_zip"));
}

void ProjectSession::ExportGame() {
    Send(Request("export_game"));
}

void ProjectSession::ImportFiles() {
    Send(Request("import_files"));
}

void ProjectSession::ImportProject() {
    Send(Request("import_project"));
}

void ProjectSession::OpenWorkspace() {
    Send(Request("workspace_open"));
}

void ProjectSession::ReconnectWorkspace() {
    Send(Request("workspace_reconnect"));
}

void ProjectSession::DisconnectWorkspace() {
    Send(Request("workspace_disconnect"));
}

void ProjectSession::ResolveWorkspace(bool useFolder) {
    JsonValue request = Request("workspace_resolve");
    request.Set("use", useFolder ? "folder" : "project");
    Send(std::move(request));
}

void ProjectSession::OpenCode(const std::string& path) {
    JsonValue request = Request("open_code");
    request.Set("path", path);
    Send(std::move(request));
}

void ProjectSession::FilesWritten(const std::vector<std::string>& paths) {
    SendPaths("files_written", paths);
}

void ProjectSession::FilesRemoved(const std::vector<std::string>& paths) {
    SendPaths("files_removed", paths);
}

void ProjectSession::SendPaths(const char* type, const std::vector<std::string>& paths) {
    if (paths.empty()) {
        return;
    }
    JsonValue request = Request(type);
    JsonValue list = JsonValue::MakeArray();
    for (const std::string& path : paths) {
        list.Append(path);
    }
    request.Set("paths", std::move(list));
    Send(std::move(request));
}

void ProjectSession::SetDirty(bool dirty) {
    if (dirty == m_dirty) {
        return;
    }
    m_dirty = dirty;
    JsonValue request = Request("dirty");
    request.Set("value", dirty);
    Send(std::move(request));
}

void ProjectSession::LeaveToProjects() {
    Send(Request("leave"));
}

void ProjectSession::Build(bool force) {
    m_buildState = BuildState::Queued;
    m_buildMessage = force ? "Full rebuild requested" : "Build requested";
    JsonValue request = Request("build");
    if (force) {
        request.Set("force", JsonValue(true));
    }
    Send(request);
}

SaveEntry ProjectSession::ParseSave(const JsonValue& json) {
    SaveEntry entry;
    entry.id = Str(json, "id");
    entry.kind = Str(json, "kind");
    entry.label = Str(json, "label");
    entry.createdAt = Str(json, "createdAt");
    entry.createdText = Str(json, "createdText").empty() ? entry.createdAt : Str(json, "createdText");
    entry.sizeBytes = static_cast<u64>(std::max(0.0, Num(json, "sizeBytes")));
    return entry;
}

u32 ProjectSession::ManualCount() const {
    return static_cast<u32>(std::count_if(m_saves.begin(), m_saves.end(), [](const SaveEntry& s) { return s.kind == "manual"; }));
}

const SaveEntry* ProjectSession::OldestManual() const {
    const SaveEntry* oldest = nullptr;
    for (const SaveEntry& save : m_saves) {
        if (save.kind == "manual" && (oldest == nullptr || save.createdAt < oldest->createdAt)) {
            oldest = &save; // ISO 8601 UTC strings sort chronologically
        }
    }
    return oldest;
}

void ProjectSession::ClearFinishedUploads() {
    std::erase_if(m_uploads, [](const UploadEntry& u) { return u.state != UploadEntry::State::Running; });
}

ProjectEffects ProjectSession::Apply(const JsonValue& event) {
    ProjectEffects effects;
    const std::string& type = Str(event, "type");
    if (type == "saved") {
        const JsonValue* saveJson = event.Find("save");
        const SaveEntry save = saveJson != nullptr ? ParseSave(*saveJson) : SaveEntry{};
        m_lastSavedKind = Str(event, "kind") == "manual" ? SaveKind::Manual : SaveKind::Autosave;
        m_lastSavedAt = save.createdText;
        m_saving.reset();
        m_lastError.clear();
        // Keep the list current without another round trip: one autosave slot, manual saves accumulate.
        if (save.kind == "autosave") {
            std::erase_if(m_saves, [](const SaveEntry& s) { return s.kind == "autosave"; });
        }
        std::erase_if(m_saves, [&](const SaveEntry& s) { return s.id == save.id; });
        if (!Str(event, "replaced").empty()) {
            const std::string& replaced = Str(event, "replaced");
            std::erase_if(m_saves, [&](const SaveEntry& s) { return s.id == replaced; });
        }
        m_saves.insert(m_saves.begin(), save);
        effects.saved = true;
    } else if (type == "save_failed") {
        m_saving.reset();
        m_lastError = Str(event, "message");
        if (Str(event, "code") == "save_limit") {
            m_saveLimitHit = true; // the UI offers: overwrite the oldest, delete one, export
        } else {
            VT_LOG_ERROR("project: save failed: {}", m_lastError);
        }
    } else if (type == "saves") {
        m_saves.clear();
        if (const JsonValue* list = event.Find("saves")) {
            for (const JsonValue& item : list->AsArray()) {
                m_saves.push_back(ParseSave(item));
            }
        }
        if (const JsonValue* limit = event.Find("manualLimit"); limit != nullptr && limit->IsNumber()) {
            m_manualLimit = static_cast<u32>(limit->AsNumber());
        }
        m_savesLoaded = true;
    } else if (type == "restored") {
        effects.reloadProject = true;
        const JsonValue* save = event.Find("save");
        VT_LOG_INFO("project: restored the save from {}", save != nullptr ? Str(*save, "createdAt") : std::string("?"));
    } else if (type == "import") {
        const std::string& state = Str(event, "state");
        m_importing = state == "running";
        m_importText = Str(event, "text");
        if (state == "failed") {
            VT_LOG_ERROR("import project: {}", m_importText);
        }
    } else if (type == "upload") {
        const std::string& name = Str(event, "name");
        auto it = std::find_if(m_uploads.begin(), m_uploads.end(), [&](const UploadEntry& u) { return u.name == name; });
        if (it == m_uploads.end()) {
            m_uploads.push_back({});
            it = m_uploads.end() - 1;
            it->name = name;
        }
        it->loaded = static_cast<u64>(std::max(0.0, Num(event, "loaded")));
        it->total = static_cast<u64>(std::max(0.0, Num(event, "total")));
        const std::string& state = Str(event, "state");
        it->state = state == "done" ? UploadEntry::State::Done : state == "failed" ? UploadEntry::State::Failed : UploadEntry::State::Running;
        it->error = Str(event, "error");
        if (const std::string& path = Str(event, "path"); !path.empty()) {
            it->path = path;
        }
        if (it->state == UploadEntry::State::Failed) {
            VT_LOG_ERROR("upload: {}: {}", name, it->error);
        } else if (it->state == UploadEntry::State::Done) {
            const usize slash = it->path.rfind('/');
            VT_LOG_INFO("upload: {} ({} bytes) is in the project's {} folder", name, it->total,
                        slash == std::string::npos ? std::string("top") : it->path.substr(0, slash + 1));
        }
    } else if (type == "files_changed") {
        if (const JsonValue* paths = event.Find("paths")) {
            for (const JsonValue& path : paths->AsArray()) {
                if (path.IsString()) {
                    effects.changedFiles.push_back(path.AsString());
                }
            }
        }
    } else if (type == "workspace") {
        const std::string& state = Str(event, "state");
        m_workspaceName = Str(event, "name");
        m_conflicts.clear();
        if (state == "connected") {
            m_workspace = WorkspaceState::Connected;
            VT_LOG_INFO("workspace: mirroring the project to the folder '{}'", m_workspaceName);
        } else if (state == "needs_permission") {
            m_workspace = WorkspaceState::NeedsPermission;
        } else if (state == "conflict") {
            m_workspace = WorkspaceState::Conflict;
            if (const JsonValue* files = event.Find("files")) {
                for (const JsonValue& file : files->AsArray()) {
                    m_conflicts.push_back(file.AsString());
                }
            }
        } else if (state == "unsupported") {
            m_workspace = WorkspaceState::Unsupported;
        } else {
            m_workspace = WorkspaceState::None;
        }
        if (!Str(event, "message").empty()) {
            VT_LOG_WARN("workspace: {}", Str(event, "message"));
        }
    } else if (type == "build") {
        const std::string& state = Str(event, "state");
        m_buildState = state == "queued"      ? BuildState::Queued
                       : state == "running"   ? BuildState::Running
                       : state == "succeeded" ? BuildState::Succeeded
                       : state == "failed"    ? BuildState::Failed
                                              : BuildState::Unavailable;
        m_buildMessage = Str(event, "message");
        if (m_buildState == BuildState::Succeeded || m_buildState == BuildState::Failed ||
            m_buildState == BuildState::Unavailable) {
            m_buildLog = Str(event, "log");
            m_buildDiagnostics.clear();
            if (const JsonValue* list = event.Find("diagnostics"); list != nullptr && list->IsArray()) {
                for (const JsonValue& item : list->AsArray()) {
                    BuildDiagnostic diagnostic;
                    diagnostic.file = Str(item, "file");
                    diagnostic.line = static_cast<u32>(std::max(0.0, Num(item, "line")));
                    diagnostic.column = static_cast<u32>(std::max(0.0, Num(item, "column")));
                    diagnostic.severity = Str(item, "severity");
                    diagnostic.message = Str(item, "message");
                    m_buildDiagnostics.push_back(std::move(diagnostic));
                }
            }
            effects.buildFinished = true;
        }
    } else if (type == "autosave_now") {
        effects.autosaveNow = true;
    } else if (type == "message") {
        const std::string& level = Str(event, "level");
        const std::string& text = Str(event, "text");
        if (level == "error") {
            VT_LOG_ERROR("project: {}", text);
        } else if (level == "warning") {
            VT_LOG_WARN("project: {}", text);
        } else {
            VT_LOG_INFO("project: {}", text);
        }
    } else {
        VT_LOG_WARN("project: unknown bridge event '{}'", type);
    }
    return effects;
}

} // namespace vt::editor
