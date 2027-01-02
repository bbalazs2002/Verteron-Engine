#pragma once

// The editor's side of a server project (Architecture 12.2–12.5). The project's files live in the working
// copy (/project in the Emscripten file system), which the page's bridge (server/client/editor) fills from
// the latest save and uploads on save. This class speaks the bridge protocol: requests go out as JSON
// through IProjectHost, events come back through Apply(). It holds only state (saves, uploads, workspace);
// the application does the scene work the events ask for (ProjectEffects).
//
// Requests: save {kind, label, replace?}, list_saves, restore {id}, delete_save {id}, export_zip, export_game,
// import_files, workspace_open, workspace_reconnect, workspace_disconnect, workspace_resolve {use},
// open_code {path}, files_written {paths}, dirty {value}, leave, build.
// Events: saved, save_failed, saves, restored, upload, import {state: running|done|failed, text}, files_changed,
// workspace, autosave_now, message,
// build {state, message, log, diagnostics: [{file, line, column, severity, message}]}.

#include <optional>
#include <string>
#include <vector>

#include "core/Base.h"
#include "core/serialization/Json.h"

namespace vt::editor {

class IProjectHost {
public:
    virtual ~IProjectHost() = default;
    virtual void Send(const JsonValue& request) = 0;
};

enum class SaveKind : u8 { Autosave, Manual };

struct SaveEntry {
    std::string id;
    std::string kind; // "autosave", "manual", "system"
    std::string label;
    std::string createdAt;   // ISO 8601 UTC (sorts chronologically)
    std::string createdText; // local time for display (formatted by the page)
    u64 sizeBytes = 0;
};

struct UploadEntry {
    enum class State : u8 { Running, Done, Failed };
    std::string name;
    std::string path; // where it went in the project, e.g. "assets/rock.obj"
    u64 loaded = 0;
    u64 total = 0;
    State state = State::Running;
    std::string error;
};

enum class WorkspaceState : u8 {
    None,            // no local folder
    Connected,       // files are mirrored both ways
    NeedsPermission, // a folder was used before; the browser needs a click to grant access again
    Conflict,        // the folder and the project differ: the user picks a side
    Unsupported,     // no File System Access API (non-Chromium browser)
};

enum class BuildState : u8 {
    Idle,        // no build requested in this session
    Queued,      // waiting for the compiler service
    Running,     // being compiled
    Succeeded,   // the new module arrives as a files_changed event (build/game.wasm)
    Failed,      // compile errors (see BuildDiagnostics) or a rejected module
    Unavailable, // no compiler service on this server
};

struct BuildDiagnostic {
    std::string file; // project path, e.g. "src/game.cpp"
    u32 line = 0;
    u32 column = 0;
    std::string severity; // "error", "warning", "note"
    std::string message;
};

// What the application has to do after an event.
struct ProjectEffects {
    bool reloadProject = false;            // the working copy was replaced (restore): reload assets and scene
    std::vector<std::string> changedFiles; // project paths changed outside the scene file
    bool autosaveNow = false;              // the page is being hidden or closed
    bool saved = false;                    // a save finished (see LastSavedKind)
    bool buildFinished = false;            // a build succeeded or failed (log in BuildLog)
};

class ProjectSession {
public:
    ProjectSession(IProjectHost& host, std::string projectName, u32 manualLimit);
    VT_NON_COPYABLE(ProjectSession);

    const std::string& Name() const { return m_name; }

    // ---- Requests ----
    // Uploads the working copy as a save (the application writes the scene file first). `replaceId` deletes
    // that manual save first (the "overwrite oldest" answer to the save limit).
    void Save(SaveKind kind, std::string label = {}, std::string replaceId = {});
    void RefreshSaves();
    void Restore(const std::string& saveId);
    void DeleteSave(const std::string& saveId);
    void ExportZip();
    // The playable game as a ZIP (the bridge packs the working copy with the player; Architecture 18).
    void ExportGame();
    void ImportFiles();
    // Replaces the project's files with an exported -project.zip (after the save queued before it succeeded);
    // the bridge answers with "restored" like a restore.
    void ImportProject();
    void OpenWorkspace();
    void ReconnectWorkspace();
    void DisconnectWorkspace();
    void ResolveWorkspace(bool useFolder);
    void OpenCode(const std::string& path);
    void FilesWritten(const std::vector<std::string>& paths);
    // Files or folders removed from the working copy (file manager): removed from the local folder too.
    void FilesRemoved(const std::vector<std::string>& paths);
    void SetDirty(bool dirty); // sent only when it changes (the page warns before closing with changes)
    void LeaveToProjects();
    // Compiles the project's game code (src/) on the server; the result arrives as build events. `force`
    // compiles every file again instead of taking objects from the server's cache (Force rebuild).
    void Build(bool force = false);

    // ---- Events ----
    ProjectEffects Apply(const JsonValue& event);

    // ---- State ----
    bool Saving() const { return m_saving.has_value(); }
    std::optional<SaveKind> SavingKind() const { return m_saving; }
    SaveKind LastSavedKind() const { return m_lastSavedKind; }
    const std::string& LastSavedAt() const { return m_lastSavedAt; } // display time of the last save, empty if none
    const std::string& LastError() const { return m_lastError; }
    // Set when a manual save hit the limit; the UI shows the choice dialog and clears it.
    bool SaveLimitHit() const { return m_saveLimitHit; }
    void ClearSaveLimitHit() { m_saveLimitHit = false; }
    const std::string& PendingLabel() const { return m_pendingLabel; }
    const std::vector<SaveEntry>& Saves() const { return m_saves; }
    bool SavesLoaded() const { return m_savesLoaded; }
    u32 ManualLimit() const { return m_manualLimit; }
    u32 ManualCount() const;
    // The oldest manual save (the one "overwrite oldest" replaces), if any.
    const SaveEntry* OldestManual() const;
    const std::vector<UploadEntry>& Uploads() const { return m_uploads; }
    // A project import runs (from the chosen zip to the saved result); the text says which step.
    bool Importing() const { return m_importing; }
    const std::string& ImportText() const { return m_importText; }
    void ClearFinishedUploads();
    WorkspaceState Workspace() const { return m_workspace; }
    const std::string& WorkspaceName() const { return m_workspaceName; }
    const std::vector<std::string>& WorkspaceConflicts() const { return m_conflicts; }
    bool Dirty() const { return m_dirty; }

    BuildState BuildStatus() const { return m_buildState; }
    const std::string& BuildMessage() const { return m_buildMessage; }
    const std::string& BuildLog() const { return m_buildLog; }
    const std::vector<BuildDiagnostic>& BuildDiagnostics() const { return m_buildDiagnostics; }
    bool Building() const { return m_buildState == BuildState::Queued || m_buildState == BuildState::Running; }

private:
    void Send(JsonValue request);
    void SendPaths(const char* type, const std::vector<std::string>& paths);
    static SaveEntry ParseSave(const JsonValue& json);

    IProjectHost& m_host;
    std::string m_name;
    u32 m_manualLimit;
    std::optional<SaveKind> m_saving;
    SaveKind m_lastSavedKind = SaveKind::Autosave;
    std::string m_lastSavedAt;
    std::string m_lastError;
    std::string m_pendingLabel;
    bool m_saveLimitHit = false;
    std::vector<SaveEntry> m_saves;
    bool m_savesLoaded = false;
    std::vector<UploadEntry> m_uploads;
    bool m_importing = false;
    std::string m_importText;
    WorkspaceState m_workspace = WorkspaceState::None;
    std::string m_workspaceName;
    std::vector<std::string> m_conflicts;
    bool m_dirty = false;
    BuildState m_buildState = BuildState::Idle;
    std::string m_buildMessage;
    std::string m_buildLog;
    std::vector<BuildDiagnostic> m_buildDiagnostics;
};

// The working copy's root in the file system and the scene file inside it.
inline constexpr const char* kProjectRoot = "/project";
inline constexpr const char* kProjectScene = "scenes/main.vtscene";

} // namespace vt::editor
